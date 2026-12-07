// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Platinum: Mod Config Studio, an editor for an instance's mod config files
 */

#pragma once

#include <QDialog>
#include <QPointer>

#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

class ModConfigDialog : public QDialog {
    Q_OBJECT
   public:
    ModConfigDialog(BaseInstance* instance, const LobbyStyle& style, QWidget* parent = nullptr);

    /** Config files under root (recursive), as paths relative to root. */
    static QStringList findConfigFiles(const QString& root);
    /** Opens a file given relative to the config folder. */
    void selectFile(const QString& relative);

   protected:
    void reject() override;

   private:
    void reloadList();
    void applyFilter();
    void openFile(const QString& relative);
    bool save();
    bool confirmDiscard();
    void updateTitle();

    QString m_root;
    QString m_current;  // relative path
    QString m_loadedText;
    QLineEdit* m_search = nullptr;
    QCheckBox* m_inside = nullptr;
    QListWidget* m_list = nullptr;
    QLabel* m_fileLabel = nullptr;
    QPlainTextEdit* m_editor = nullptr;
    QPushButton* m_save = nullptr;
    QPushButton* m_revert = nullptr;
    QLabel* m_status = nullptr;
};
