// SPDX-License-Identifier: GPL-3.0-only
#include "SystemNotify.h"

#include <QApplication>
#include <QHash>
#include <QIcon>
#include <QPointer>
#include <QSystemTrayIcon>

#ifdef WITH_QTDBUS
#include <QtDBus/QtDBus>
#endif

namespace SystemNotify {
namespace {
std::function<void()> g_trayClick;
QHash<uint, std::function<void()>> g_dbusClicks;

/** Receives clicks on our notifications from the notification service (kept outside the D-Bus check so moc always finds it). */
class DBusListener : public QObject {
    Q_OBJECT
   public:
    using QObject::QObject;
   public slots:
    void actionInvoked(uint id, const QString&)
    {
        if (auto f = g_dbusClicks.take(id))
            f();
    }
    void closed(uint id, uint) { g_dbusClicks.remove(id); }
};

#ifdef WITH_QTDBUS
bool showDBus(const QString& title, const QString& body, std::function<void()> onClick)
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return false;
    static QPointer<DBusListener> listener;
    if (!listener) {
        listener = new DBusListener(qApp);
        bus.connect("org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "ActionInvoked",
                    listener, SLOT(actionInvoked(uint, QString)));
        bus.connect("org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
                    "NotificationClosed", listener, SLOT(closed(uint, uint)));
    }
    QDBusInterface iface("org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications", bus);
    if (!iface.isValid())
        return false;
    QVariantMap hints;
    hints["desktop-entry"] = QStringLiteral("io.github.KealXD.BRTHRHDClient");
    hints["category"] = QStringLiteral("im.received");
    const QStringList actions = onClick ? QStringList{ "default", QObject::tr("Open") } : QStringList{};
    QDBusReply<uint> reply = iface.call("Notify", QApplication::applicationDisplayName(), uint(0), QStringLiteral("io.github.KealXD.BRTHRHDClient"),
                                        title, body.toHtmlEscaped(), actions, hints, int(-1));
    if (!reply.isValid())
        return false;
    if (onClick)
        g_dbusClicks.insert(reply.value(), onClick);
    return true;
}
#endif

void showTray(const QString& title, const QString& body, std::function<void()> onClick)
{
    static QPointer<QSystemTrayIcon> tray;
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    if (!tray) {
        tray = new QSystemTrayIcon(QApplication::windowIcon(), qApp);
        tray->setToolTip(QApplication::applicationDisplayName());
        QObject::connect(tray, &QSystemTrayIcon::messageClicked, [] {
            if (g_trayClick)
                g_trayClick();
        });
        QObject::connect(tray, &QSystemTrayIcon::activated, [](QSystemTrayIcon::ActivationReason) {
            if (g_trayClick)
                g_trayClick();
        });
    }
    g_trayClick = std::move(onClick);
    tray->show();  // a message needs a visible icon
    tray->showMessage(title, body, QApplication::windowIcon(), 8000);
}
}  // namespace

void show(const QString& title, const QString& body, std::function<void()> onClick)
{
#ifdef WITH_QTDBUS
    if (showDBus(title, body, onClick))
        return;
#endif
    showTray(title, body, std::move(onClick));
}
}  // namespace SystemNotify

#include "SystemNotify.moc"
