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

#include "AutoUpdater.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include "Application.h"
#include "BaseInstance.h"
#include "BuildConfig.h"
#include "DesktopServices.h"
#include "InstanceList.h"
#include "settings/SettingsObject.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr int kFirstCheckMs = 8 * 1000;
constexpr int kCheckEveryMs = 4 * 60 * 60 * 1000;

QString htmlList(const QStringList& notes)
{
    if (notes.isEmpty())
        return {};
    QString html = "<ul>";
    for (const auto& note : notes)
        html += "<li>" + note.toHtmlEscaped() + "</li>";
    return html + "</ul>";
}

QString updatesDir()
{
    QDir dir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    dir.mkpath("brthrhd-updates");
    return dir.filePath("brthrhd-updates");
}
}  // namespace

AutoUpdater::AutoUpdater(QObject* parent) : QObject(parent)
{
    m_timer.setInterval(kCheckEveryMs);
    connect(&m_timer, &QTimer::timeout, this, [this] { checkNow(false); });
}

void AutoUpdater::start()
{
    if (discontinued() || BuildConfig.BRTHRHD_UPDATE_URL.isEmpty())
        return;
    QTimer::singleShot(kFirstCheckMs, this, [this] { checkNow(false); });
    m_timer.start();
}

QString AutoUpdater::discontinuedText()
{
    return tr("The macOS version of %1 no longer gets updates.").arg(BuildConfig.LAUNCHER_DISPLAYNAME);
}

QString AutoUpdater::packageKind()
{
#if defined(Q_OS_WIN)
    return APPLICATION->isPortable() ? "windows-portable" : "windows-installer";
#elif defined(Q_OS_LINUX)
    return DesktopServices::isFlatpak() ? "linux-flatpak" : QString();
#elif defined(Q_OS_MACOS)
    // only a real app bundle can replace itself
    // the disk image (GitHub doesn't take a zip of the app: it's over 100 MB); only a real app bundle replaces itself
    return QCoreApplication::applicationDirPath().endsWith(".app/Contents/MacOS") ? "macos-update" : QString();
#else
    return {};
#endif
}

bool AutoUpdater::parseFeed(const QByteArray& json, const QString& kind, UpdateInfo& out, QString* error)
{
    QJsonParseError parseError;
    const auto doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isObject()) {
        if (error)
            *error = parseError.errorString();
        return false;
    }
    const auto root = doc.object();
    out = {};
    out.build = root.value("build").toInt();
    out.version = root.value("version").toString();
    out.date = root.value("date").toString();
    out.page = root.value("page").toString();
    for (const auto& note : root.value("notes").toArray())
        out.notes << note.toString();
    if (!kind.isEmpty()) {
        const auto entry = root.value("downloads").toObject().value(kind).toObject();
        out.url = entry.value("url").toString();
        out.sha256 = entry.value("sha256").toString().toLower();
    }
    if (out.build <= 0) {
        if (error)
            *error = "no build number";
        return false;
    }
    return true;
}

void AutoUpdater::checkNow(bool manual)
{
    if (discontinued()) {
        emit statusChanged(discontinuedText());
        if (manual)
            QMessageBox::information(dialogParent(), tr("Discontinued"), discontinuedText());
        return;
    }
    if (m_busy || BuildConfig.BRTHRHD_UPDATE_URL.isEmpty())
        return;
    if (!manual && !APPLICATION->settings()->get("BrthrhdAutoUpdate").toBool())
        return;
    m_busy = true;
    emit statusChanged(tr("Checking for updates…"));
    QNetworkRequest request{ QUrl(BuildConfig.BRTHRHD_UPDATE_URL) };
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto reply = APPLICATION->network()->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, manual] { onFeed(reply, manual); });
}

void AutoUpdater::onFeed(QNetworkReply* reply, bool manual)
{
    reply->deleteLater();
    m_busy = false;
    if (reply->error() != QNetworkReply::NoError) {
        emit statusChanged(tr("Could not check for updates: %1").arg(reply->errorString()));
        if (manual)
            QMessageBox::warning(dialogParent(), tr("Updates"), tr("Could not check for updates:\n%1").arg(reply->errorString()));
        return;
    }
    UpdateInfo info;
    QString error;
    if (!parseFeed(reply->readAll(), packageKind(), info, &error)) {
        emit statusChanged(tr("The update information could not be read (%1).").arg(error));
        return;
    }
    if (!info.newerThan(BuildConfig.BRTHRHD_BUILD)) {
        emit statusChanged(tr("You have the latest version (%1).").arg(BuildConfig.BRTHRHD_VERSION));
        if (manual)
            QMessageBox::information(dialogParent(), tr("Updates"), tr("You have the latest version of %1.").arg(BuildConfig.LAUNCHER_DISPLAYNAME));
        return;
    }
    emit statusChanged(tr("%1 is available (you have %2).").arg(info.version, BuildConfig.BRTHRHD_VERSION));
    if (!manual) {
        // don't nag while someone is playing, or about a version they said to skip
        if (gameRunning() || APPLICATION->settings()->get("BrthrhdSkippedBuild").toInt() >= info.build)
            return;
    }
    offer(info, manual);
}

void AutoUpdater::offer(const UpdateInfo& info, bool manual)
{
    QMessageBox box(dialogParent());
    box.setWindowTitle(tr("Update available"));
    box.setIcon(QMessageBox::Information);
    box.setTextFormat(Qt::RichText);
    QString text = tr("<b>A new version of %1 is available.</b>").arg(BuildConfig.LAUNCHER_DISPLAYNAME.toHtmlEscaped());
    text += "<br>" + tr("%1%2 — you have %3.")
                         .arg(info.version.toHtmlEscaped())
                         .arg(info.date.isEmpty() ? QString() : " (" + info.date.toHtmlEscaped() + ")")
                         .arg(BuildConfig.BRTHRHD_VERSION.toHtmlEscaped());
    if (!info.notes.isEmpty())
        text += "<p><b>" + tr("What's new:") + "</b></p>" + htmlList(info.notes);
    const bool canInstall = !info.url.isEmpty() && !info.sha256.isEmpty();
    if (!canInstall)
        text += "<p>" + tr("This copy can't update itself. Download the new version from the download page.") + "</p>";
    box.setText(text);

    auto updateButton = box.addButton(canInstall ? tr("Update now") : tr("Open download page"), QMessageBox::AcceptRole);
    box.addButton(tr("Later"), QMessageBox::RejectRole);
    QPushButton* skipButton = manual ? nullptr : box.addButton(tr("Skip this version"), QMessageBox::DestructiveRole);
    box.setDefaultButton(updateButton);
    box.exec();

    if (box.clickedButton() == skipButton && skipButton) {
        APPLICATION->settings()->set("BrthrhdSkippedBuild", info.build);
        return;
    }
    if (box.clickedButton() != updateButton)
        return;
    if (!canInstall) {
        if (!info.page.isEmpty())
            QDesktopServices::openUrl(QUrl(info.page));
        return;
    }
    if (gameRunning()) {
        QMessageBox::information(dialogParent(), tr("Update"),
                                 tr("Please close Minecraft first: updating restarts the launcher, which would close your game."));
        return;
    }
    download(info);
}

void AutoUpdater::download(const UpdateInfo& info)
{
    const auto fileName = QFileInfo(QUrl(info.url).path()).fileName();
    const auto target = QDir(updatesDir()).filePath(fileName.isEmpty() ? "update.bin" : fileName);
    auto file = new QFile(target + ".part", this);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(dialogParent(), tr("Update"), tr("Could not save the update: %1").arg(file->errorString()));
        file->deleteLater();
        return;
    }

    m_progress = new QProgressDialog(tr("Downloading the update…"), tr("Cancel"), 0, 100, dialogParent());
    m_progress->setWindowTitle(tr("Updating %1").arg(BuildConfig.LAUNCHER_DISPLAYNAME));
    m_progress->setWindowModality(Qt::WindowModal);
    m_progress->setMinimumDuration(0);
    m_progress->setAutoClose(false);
    m_progress->setAutoReset(false);
    m_progress->setValue(0);

    QNetworkRequest request{ QUrl(info.url) };
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto reply = APPLICATION->network()->get(request);
    connect(m_progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::readyRead, file, [reply, file] { file->write(reply->readAll()); });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64 total) {
        if (m_progress && total > 0)
            m_progress->setValue(static_cast<int>(got * 100 / total));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, target, info] {
        reply->deleteLater();
        file->write(reply->readAll());
        file->close();
        file->deleteLater();
        const bool ok = reply->error() == QNetworkReply::NoError;
        if (!ok) {
            QFile::remove(file->fileName());
            if (m_progress)
                m_progress->deleteLater();
            if (reply->error() != QNetworkReply::OperationCanceledError)
                QMessageBox::warning(dialogParent(), tr("Update"), tr("The download failed:\n%1").arg(reply->errorString()));
            return;
        }
        // make sure we got exactly what was published, not a broken or tampered download
        QFile check(file->fileName());
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (check.open(QIODevice::ReadOnly))
            hash.addData(&check);
        check.close();
        if (QString::fromLatin1(hash.result().toHex()) != info.sha256) {
            QFile::remove(file->fileName());
            if (m_progress)
                m_progress->deleteLater();
            QMessageBox::warning(dialogParent(), tr("Update"), tr("The downloaded update is damaged (checksum mismatch). Please try again later."));
            return;
        }
        QFile::remove(target);
        QFile::rename(file->fileName(), target);
        install(target, info);
    });
}

bool AutoUpdater::installFlatpak(const QString& file)
{
    // install into the same place (user or system) the running copy came from
    QSettings flatpakInfo("/.flatpak-info", QSettings::IniFormat);
    const auto appPath = flatpakInfo.value("Instance/app-path").toString();
    const auto appId = flatpakInfo.value("Application/name").toString();
    const QString scope = appPath.contains("/.local/share/flatpak/") ? "--user" : "--system";

    auto run = [](const QStringList& args, QString& output) {
        QProcess process;
        process.setProgram("flatpak-spawn");
        process.setArguments(QStringList{ "--host", "flatpak" } + args);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start();
        while (!process.waitForFinished(100)) {
            if (process.state() == QProcess::NotRunning)
                break;
            QApplication::processEvents();
        }
        output = QString::fromUtf8(process.readAll()).trimmed();
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    };

    QString output;
    QString runScope = scope;
    // a system-wide install needs the user's password: let polkit ask for it (no --noninteractive here)
    bool ok = run({ "install", scope, "-y", "--reinstall", "--bundle", file }, output);
    if (!ok && scope == "--system") {
        // no password prompt available or refused: install a per-user copy instead, which never needs one again
        // (flatpak prefers the user copy over the old system one)
        QString userOutput;
        ok = run({ "install", "--user", "-y", "--noninteractive", "--reinstall", "--bundle", file }, userOutput);
        if (ok)
            runScope = "--user";
        else
            output += "\n" + userOutput;
    }
    if (!ok) {
        QMessageBox::warning(dialogParent(), tr("Update"), tr("Installing the update failed:\n%1").arg(output.right(600)));
        return false;
    }
    // start the new version once we have exited
    QProcess::startDetached("flatpak-spawn",
                            { "--host", "sh", "-c", QString("sleep 2; flatpak run %1 %2 >/dev/null 2>&1 &").arg(runScope, appId.isEmpty() ? "io.github.KealXD.BRTHRHDClient" : appId) });
    return true;
}

void AutoUpdater::install(const QString& file, const UpdateInfo& info)
{
    Q_UNUSED(info)
    if (m_progress) {
        m_progress->setLabelText(tr("Installing the update…"));
        m_progress->setRange(0, 0);
        m_progress->setCancelButton(nullptr);
    }
    const auto kind = packageKind();
    bool started = false;

#if defined(Q_OS_WIN)
    const auto pid = QString::number(QCoreApplication::applicationPid());
    const auto appDir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
    const auto exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const auto nativeFile = QDir::toNativeSeparators(file);
    if (kind == "windows-installer") {
        // wait until we have exited, run the installer silently over this install, then start the new version
        const auto script = QDir(updatesDir()).filePath("apply-update.cmd");
        QFile f(script);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QString("@echo off\r\n"
                            ":wait\r\n"
                            "tasklist /FI \"PID eq %1\" 2>NUL | find \"%1\" >NUL && (timeout /t 1 /nobreak >NUL & goto wait)\r\n"
                            "start \"\" /wait \"%2\" /S /D=%3\r\n"
                            "start \"\" \"%4\"\r\n")
                        .arg(pid, nativeFile, appDir, exe)
                        .toLocal8Bit());
            f.close();
            QProcess p;
            p.setProgram("cmd.exe");
            p.setNativeArguments(QString("/c \"%1\"").arg(QDir::toNativeSeparators(script)));
            p.setCreateProcessArgumentsModifier(
                [](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
            started = p.startDetached();
        }
    } else if (kind == "windows-portable") {
        // unzip over this folder once we have exited (instances, accounts and settings in the folder are kept)
        auto q = [](QString s) { return "'" + s.replace("'", "''") + "'"; };
        const auto script = QDir(updatesDir()).filePath("apply-update.ps1");
        QFile f(script);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QString("Wait-Process -Id %1 -ErrorAction SilentlyContinue\r\n"
                            "$tmp = Join-Path $env:TEMP 'brthrhd-update'\r\n"
                            "Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue\r\n"
                            "Expand-Archive -LiteralPath %2 -DestinationPath $tmp -Force\r\n"
                            "$src = Get-ChildItem $tmp -Directory | Select-Object -First 1\r\n"
                            "Copy-Item -Path (Join-Path $src.FullName '*') -Destination %3 -Recurse -Force\r\n"
                            "Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue\r\n"
                            "Start-Process -FilePath %4\r\n")
                        .arg(pid, q(nativeFile), q(appDir), q(exe))
                        .toUtf8());
            f.close();
            QProcess p;
            p.setProgram("powershell.exe");
            p.setArguments({ "-NoProfile", "-ExecutionPolicy", "Bypass", "-WindowStyle", "Hidden", "-File", QDir::toNativeSeparators(script) });
            p.setCreateProcessArgumentsModifier(
                [](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
            started = p.startDetached();
        }
    }
#elif defined(Q_OS_LINUX)
    if (kind == "linux-flatpak")
        started = installFlatpak(file);
#elif defined(Q_OS_MACOS)
    if (kind == "macos-update") {
        // once we have exited: copy the new app off the disk image, swap it in, clear the download
        // quarantine (so Gatekeeper doesn't block the update again) and open the new version
        QDir bundle(QCoreApplication::applicationDirPath());
        bundle.cdUp();
        bundle.cdUp();
        const auto app = bundle.absolutePath();
        auto q = [](QString s) { return "'" + s.replace("'", "'\\''") + "'"; };
        const auto script = QDir(updatesDir()).filePath("apply-update.sh");
        QFile f(script);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QString("#!/bin/sh\n"
                            "while kill -0 %1 2>/dev/null; do sleep 1; done\n"
                            "APP=%2; DMG=%3; TMP=\"$(mktemp -d)\"; MNT=\"$TMP/mnt\"; mkdir -p \"$MNT\"\n"
                            "if hdiutil attach -nobrowse -readonly -noautoopen -mountpoint \"$MNT\" \"$DMG\" >/dev/null; then\n"
                            "  SRC=\"$(ls -d \"$MNT\"/*.app | head -1)\"\n"
                            "  [ -n \"$SRC\" ] && ditto \"$SRC\" \"$TMP/new.app\" && NEW=\"$TMP/new.app\"\n"
                            "  hdiutil detach \"$MNT\" -force >/dev/null 2>&1\n"
                            "fi\n"
                            "if [ -n \"$NEW\" ]; then\n"
                            "  xattr -dr com.apple.quarantine \"$NEW\" 2>/dev/null\n"
                            "  rm -rf \"$APP.old\"\n"
                            "  if mv \"$APP\" \"$APP.old\"; then\n"
                            "    if mv \"$NEW\" \"$APP\"; then rm -rf \"$APP.old\"; else mv \"$APP.old\" \"$APP\"; fi\n"
                            "  fi\n"
                            "fi\n"
                            "rm -rf \"$TMP\"\n"
                            "open \"$APP\"\n")
                        .arg(QString::number(QCoreApplication::applicationPid()), q(app), q(file))
                        .toUtf8());
            f.close();
            f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
            // only when we may replace the app (e.g. not on a read-only disk image); otherwise the download is shown
            if (QFileInfo(QFileInfo(app).absolutePath()).isWritable())
                started = QProcess::startDetached("/bin/sh", { script });
        }
    }
#endif

    if (m_progress)
        m_progress->deleteLater();
    if (!started) {
        if (kind != "linux-flatpak")  // the flatpak path already explained what went wrong
            QMessageBox::warning(dialogParent(), tr("Update"), tr("The update could not be started. You can install it by hand from:\n%1").arg(file));
        return;
    }
    // the helper (or the host) installs the new version and starts it again
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}

bool AutoUpdater::gameRunning() const
{
    auto instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        if (auto instance = instances->at(i); instance && instance->isRunning())
            return true;
    }
    return false;
}

QWidget* AutoUpdater::dialogParent() const
{
    if (auto active = QApplication::activeWindow())
        return active;
    for (auto widget : QApplication::topLevelWidgets()) {
        if (widget->isVisible() && widget->inherits("QMainWindow"))
            return widget;
    }
    return nullptr;
}
