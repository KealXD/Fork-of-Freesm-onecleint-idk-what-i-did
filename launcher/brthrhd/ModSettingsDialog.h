// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Mod Settings: one menu for every mod's settings, the game's video/sound options and all key binds,
 *  in the spirit of OneConfig and Mod Menu. Edits the files in place, keeping their comments and layout.
 */

#pragma once

#include <QDialog>
#include <QHash>
#include <QPointer>
#include <map>
#include <memory>

#include "ConfigDocument.h"
#include "ModScanner.h"
#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QTabBar;
class QVBoxLayout;
class QWidget;

class ModSettingsDialog : public QDialog {
    Q_OBJECT
   public:
    ModSettingsDialog(BaseInstance* instance, const LobbyStyle& style, QWidget* parent = nullptr);
    ~ModSettingsDialog() override;

   protected:
    void reject() override;

   private:
    struct Page {
        enum class Kind { Video, Controls, Sound, Mod, Files } kind = Kind::Files;
        QString title;
        int mod = -1;       // index into m_mods
        QStringList files;  // relative to the game folder
        QString haystack;   // lowercase text the search box matches against
    };

    void loadDocuments();
    void startScan();
    void scanFinished(const QList<ModInfo>& mods);
    void buildPages();
    void rebuildSidebar();
    void applyFilter();
    void showPage(int index, int fileTab = 0);
    void refreshPage();

    void buildHeader(QVBoxLayout* layout, const Page& page);
    void buildVideoPage(QVBoxLayout* layout);
    void buildSoundPage(QVBoxLayout* layout);
    void buildControlsPage(QVBoxLayout* layout);
    void buildFilePage(QVBoxLayout* layout, const QString& file, int mod);

    ConfigDocument* document(const QString& relative);
    ConfigDocument* options() { return document("options.txt"); }
    QString niceLabel(const QString& key, int mod, QString* description) const;
    QString keyName(const QString& bindKey) const;

    int unsavedCount() const;
    void changed();
    bool saveAll();
    void revertAll();
    bool confirmDiscard();

    BaseInstance* m_instance = nullptr;
    LobbyStyle m_style;
    QString m_gameRoot;
    QString m_modsRoot;
    std::map<QString, std::unique_ptr<ConfigDocument>> m_docs;  // key: path relative to the game folder
    QStringList m_configFiles;                                  // relative to the game folder
    QList<ModInfo> m_mods;
    QList<QHash<QString, QString>> m_modLabels;  // per mod: config key -> label / key+"#desc" -> description
    QList<Page> m_pages;
    int m_current = -1;
    int m_currentTab = 0;
    bool m_scanning = true;

    QLineEdit* m_search = nullptr;
    QListWidget* m_sidebar = nullptr;
    QScrollArea* m_scroll = nullptr;
    QPointer<QWidget> m_content;
    QLabel* m_status = nullptr;
    QPushButton* m_save = nullptr;
    QPushButton* m_revert = nullptr;
};
