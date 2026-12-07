// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Minimal UPnP IGD client: maps the hosted LAN world's port on the home router, so party guests can
 *  connect straight to the host instead of through the party relay (lower ping). Opt-in.
 */

#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <functional>

class QNetworkAccessManager;
class QUdpSocket;

class PartyUpnp : public QObject {
    Q_OBJECT
   public:
    explicit PartyUpnp(QObject* parent = nullptr);
    ~PartyUpnp() override;

    /** Maps internalPort (TCP) on the router. Emits mapped() or failed(). */
    void map(quint16 internalPort);
    /** Removes the mapping, if any. */
    void unmap();
    quint16 externalPort() const { return m_external; }
    bool isMapped() const { return m_external != 0; }

   signals:
    void mapped(quint16 externalPort);
    void failed(const QString& reason);

   private:
    void discover();
    void onDatagrams();
    void fetchDescription(const QUrl& location);
    void addMapping(int attempt);
    void soap(const QString& action, const QString& args, const std::function<void(bool ok, const QString& body)>& done);
    void fail(const QString& reason);

    QNetworkAccessManager* m_nam = nullptr;
    QUdpSocket* m_udp = nullptr;
    QTimer m_discoverTimeout;
    QTimer m_renew;
    QUrl m_control;
    QString m_service;
    QString m_localIp;
    quint16 m_internal = 0;
    quint16 m_external = 0;
    quint16 m_pendingExternal = 0;
    bool m_describing = false;
};
