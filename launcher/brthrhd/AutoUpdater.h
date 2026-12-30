// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Self-hosted auto updates
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>

class QNetworkReply;
class QProgressDialog;
class QWidget;

/**
 * One entry of the update feed (latest.json), already narrowed to the package this install uses.
 *
 * Feed format:
 *   { "build": 3, "version": "2.3.2", "date": "2026-12-04",
 *     "notes": ["Faster lobby", "..."],
 *     "page": "https://…",                                   // shown when this install can't update itself
 *     "downloads": { "windows-installer": { "url": "…", "sha256": "…" },
 *                    "windows-portable":  { … }, "linux-flatpak": { … } } }
 */
struct UpdateInfo {
    int build = 0;
    QString version;
    QString date;
    QStringList notes;
    QString page;
    QString url;     // empty: no self-update for this kind of install, only the page
    QString sha256;  // lowercase hex

    bool newerThan(int build_) const { return build > build_; }
};

class AutoUpdater : public QObject {
    Q_OBJECT
   public:
    explicit AutoUpdater(QObject* parent = nullptr);

    /** Starts the background checks (soon after start-up, then every few hours). */
    void start();
    /** Checks right away. A manual check always answers, even "you're up to date". */
    void checkNow(bool manual);

    /** Which download in the feed fits this install: windows-installer, windows-portable, linux-flatpak, or empty. */
    static QString packageKind();
    /** The macOS version is discontinued: build 66 is its last. It says so, and doesn't look for updates. */
    static constexpr bool discontinued()
    {
#ifdef Q_OS_MACOS
        return true;
#else
        return false;
#endif
    }
    static QString discontinuedText();
    static bool parseFeed(const QByteArray& json, const QString& kind, UpdateInfo& out, QString* error = nullptr);

   signals:
    /** For the settings page: a short status line after every check. */
    void statusChanged(const QString& status);

   private:
    void onFeed(QNetworkReply* reply, bool manual);
    void offer(const UpdateInfo& info, bool manual);
    void download(const UpdateInfo& info);
    void install(const QString& file, const UpdateInfo& info);
    bool installFlatpak(const QString& file);
    bool gameRunning() const;
    QWidget* dialogParent() const;

    QTimer m_timer;
    bool m_busy = false;
    QPointer<QProgressDialog> m_progress;
};
