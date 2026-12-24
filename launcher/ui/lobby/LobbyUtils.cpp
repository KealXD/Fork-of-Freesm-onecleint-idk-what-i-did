// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby view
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

#include "LobbyUtils.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QStyle>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "settings/SettingsObject.h"
#include "ui/lobby/LobbySettings.h"

namespace LobbyUtils {

namespace {
QString tr(const char* s)
{
    return QCoreApplication::translate("Lobby", s);
}

QJsonArray readArray(const char* key)
{
    return QJsonDocument::fromJson(APPLICATION->settings()->get(key).toString().toUtf8()).array();
}
}  // namespace

QString relativeTime(qint64 msecs)
{
    if (msecs <= 0)
        return tr("Never played");
    const auto then = QDateTime::fromMSecsSinceEpoch(msecs);
    const qint64 secs = then.secsTo(QDateTime::currentDateTime());
    if (secs < 60)
        return tr("Just now");
    if (secs < 3600)
        return QCoreApplication::translate("Lobby", "%n min ago", "", static_cast<int>(secs / 60));
    if (secs < 86400)
        return QCoreApplication::translate("Lobby", "%n hour(s) ago", "", static_cast<int>(secs / 3600));
    if (secs < 86400 * 14)
        return QCoreApplication::translate("Lobby", "%n day(s) ago", "", static_cast<int>(secs / 86400));
    return QLocale().toString(then.date(), QLocale::ShortFormat);
}

QList<ServerEntry> recentServers()
{
    QList<ServerEntry> out;
    for (const auto& v : readArray("LobbyRecentServers")) {
        auto obj = v.toObject();
        ServerEntry e;
        e.address = obj.value("address").toString();
        e.name = e.address;
        e.instanceId = obj.value("instanceId").toString();
        e.lastJoined = static_cast<qint64>(obj.value("lastJoined").toDouble());
        if (!e.address.isEmpty())
            out.append(e);
    }
    return out;
}

QList<ServerEntry> featuredServers()
{
    QList<ServerEntry> out;
    for (const auto& v : readArray("LobbyFeaturedServers")) {
        auto obj = v.toObject();
        ServerEntry e;
        e.address = obj.value("address").toString().trimmed();
        e.name = obj.value("name").toString().trimmed();
        if (e.name.isEmpty())
            e.name = e.address;
        e.featured = true;
        if (!e.address.isEmpty())
            out.append(e);
    }
    return out;
}

void saveFeaturedServers(const QList<ServerEntry>& servers)
{
    QJsonArray arr;
    for (const auto& s : servers)
        arr.append(QJsonObject{ { "name", s.name }, { "address", s.address } });
    APPLICATION->settings()->set("LobbyFeaturedServers", QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
}

void forgetRecentServer(const QString& address)
{
    QJsonArray out;
    for (const auto& v : readArray("LobbyRecentServers")) {
        if (v.toObject().value("address").toString() != address)
            out.append(v);
    }
    APPLICATION->settings()->set("LobbyRecentServers", QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
}

QString findMatchingInstance(const PartyInstanceInfo& info)
{
    auto instances = APPLICATION->instances();
    QString byVersionAndLoader;
    QString byVersion;
    for (int i = 0; i < instances->count(); i++) {
        auto inst = instances->at(i);
        if (!inst)
            continue;
        if (!info.name.isEmpty() && inst->name().compare(info.name, Qt::CaseInsensitive) == 0)
            return inst->id();
        if (info.mcVersion.isEmpty())
            continue;
        const auto mine = PartyInstanceInfo::fromInstance(inst);
        if (mine.mcVersion != info.mcVersion)
            continue;
        if (byVersionAndLoader.isEmpty() && mine.loader.compare(info.loader, Qt::CaseInsensitive) == 0)
            byVersionAndLoader = inst->id();
        if (byVersion.isEmpty())
            byVersion = inst->id();
    }
    return byVersionAndLoader.isEmpty() ? byVersion : byVersionAndLoader;
}

void applyStyle(QWidget* root, const LobbyStyle& style)
{
    root->setObjectName("lobbyRoot");
    root->setStyleSheet(style.styleSheet());
}

QFrame* card(QWidget* parent)
{
    auto frame = new QFrame(parent);
    frame->setProperty("lobbyCard", true);
    frame->setAttribute(Qt::WA_StyledBackground, true);
    return frame;
}

QLabel* label(const QString& text, const char* role, QWidget* parent)
{
    auto l = new QLabel(text, parent);
    if (role)
        l->setProperty("lobbyRole", role);
    return l;
}

QPushButton* button(const QString& text, QWidget* parent, const char* property)
{
    auto b = new QPushButton(text, parent);
    b->setCursor(Qt::PointingHandCursor);
    if (property)
        b->setProperty(property, true);
    return b;
}

void repolish(QWidget* widget)
{
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

QImage flipped(const QImage& image)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    return image.flipped(Qt::Horizontal);
#else
    return image.mirrored(true, false);
#endif
}

}  // namespace LobbyUtils
