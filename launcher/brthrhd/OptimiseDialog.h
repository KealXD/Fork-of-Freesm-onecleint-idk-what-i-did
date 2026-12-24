// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Optimise: installs a performance mod bundle (in the spirit of OneClient) matched to the instance's
 *  Minecraft version and mod loader from Modrinth, and tunes the instance's memory and garbage collector.
 */

#pragma once

#include <QDialog>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <functional>

#include "ModPlan.h"
#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class QCheckBox;
class QLabel;
class QNetworkReply;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

class OptimiseDialog : public QDialog {
    Q_OBJECT
   public:
    /** Optimise: the performance set plus Java tuning. Extras: emotes and Polyfrost's open-source mods. */
    enum class Mode { Optimise, Extras };
    OptimiseDialog(BaseInstance* instance, const LobbyStyle& style, QWidget* parent = nullptr, Mode mode = Mode::Optimise);

   protected:
    void reject() override;

   private:
    struct Candidate {
        QString slug;
        QString title;
        QString category;
        QString description;
        QStringList modIds;     // mod ids it installs as
        QStringList conflicts;  // installed mod ids that make it unnecessary or incompatible
        QStringList loaders;    // loaders it's offered for
        bool defaultOn = true;

        enum class State { Checking, Available, Installed, Unavailable, Conflict, Failed } state = State::Checking;
        QJsonObject version;
        QString note;
        QCheckBox* box = nullptr;
        QLabel* status = nullptr;
    };

    void buildUi();
    void startChecks();
    void scanDone(const QStringList& sha1s, const QSet<QString>& modIds, int modCount);
    void checkCandidate(Candidate& c);
    void updateRow(const Candidate& c);
    void maybeReady();
    void startInstall();
    void nextStep();
    void lookUp(const QString& project);
    void download(const QString& project, const QJsonObject& version);
    void installPicks();
    void applyJava();
    void finishInstall();

    QNetworkReply* get(const QString& url);
    QNetworkReply* post(const QString& url, const QByteArray& json);
    QString loadersQuery() const;
    QString versionsQuery() const;
    QJsonObject pickVersion(const QJsonArray& versions);

    BaseInstance* m_instance = nullptr;
    LobbyStyle m_style;
    Mode m_mode = Mode::Optimise;
    QString m_modsRoot;
    QString m_mcVersion;
    QStringList m_loaders;  // modrinth loader names, best first
    QString m_loaderName;
    QList<Candidate> m_candidates;
    QSet<QString> m_installedProjects;
    QSet<QString> m_installedIds;
    int m_modCount = 0;
    int m_pending = 0;
    bool m_busy = false;
    bool m_done = false;
    bool m_lookupFailed = false;

    // install
    QHash<QString, ModPlan::Installed> m_enabled;    // the jars that aren't turned off, by sha1
    QHash<QString, QList<QJsonObject>> m_versions;  // of the offered mods, by project id, best first
    ModPlan m_plan;
    bool m_readJars = false;            // the loader goes by fabric.mod.json
    QHash<QString, QByteArray> m_jars;  // downloaded, by version id
    QStringList m_notes;
    QStringList m_installed;
    QStringList m_failed;

    // mod loader (Fabric / Quilt): newer performance mods need a recent loader
    QString m_loaderUid;
    QString m_loaderCurrent;
    QString m_loaderTarget;
    QCheckBox* m_loaderBox = nullptr;
    QLabel* m_loaderStatus = nullptr;
    void checkLoader();
    bool applyLoader();

    int m_recommendedMemory = 0;
    QCheckBox* m_memoryBox = nullptr;
    QCheckBox* m_gcBox = nullptr;
    QLabel* m_status = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_go = nullptr;
    QVBoxLayout* m_list = nullptr;
};
