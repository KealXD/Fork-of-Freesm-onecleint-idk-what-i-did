// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Minimal UPnP IGD client
 */

#include "PartyUpnp.h"

#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUdpSocket>
#include <QXmlStreamReader>

namespace {

const QHostAddress kSsdpGroup("239.255.255.250");
constexpr quint16 kSsdpPort = 1900;
const QStringList kSearchTargets{
    "urn:schemas-upnp-org:device:InternetGatewayDevice:1",
    "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
    "urn:schemas-upnp-org:service:WANIPConnection:1",
    "urn:schemas-upnp-org:service:WANIPConnection:2",
    "urn:schemas-upnp-org:service:WANPPPConnection:1",
};

bool isPublicV4(const QHostAddress& a)
{
    if (a.protocol() != QAbstractSocket::IPv4Protocol || a.isLoopback() || a.isNull())
        return false;
    const quint32 v = a.toIPv4Address();
    const auto in = [v](quint32 net, int bits) { return (v >> (32 - bits)) == (net >> (32 - bits)); };
    return !(in(0x0A000000, 8) || in(0xAC100000, 12) || in(0xC0A80000, 16) || in(0x64400000, 10) || in(0xA9FE0000, 16) ||
             in(0x00000000, 8) || (v >> 28) >= 0xE);
}

/** The address of this machine on the router's network. */
QString localAddressFor(const QHostAddress& gateway)
{
    for (const auto& iface : QNetworkInterface::allInterfaces()) {
        if (!(iface.flags() & QNetworkInterface::IsUp) || (iface.flags() & QNetworkInterface::IsLoopBack))
            continue;
        for (const auto& e : iface.addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && gateway.isInSubnet(e.ip(), e.prefixLength()))
                return e.ip().toString();
    }
    return {};
}

}  // namespace

PartyUpnp::PartyUpnp(QObject* parent) : QObject(parent)
{
    m_nam = new QNetworkAccessManager(this);
    m_nam->setProxy(QNetworkProxy::NoProxy);  // the router is on the local network
    m_discoverTimeout.setSingleShot(true);
    m_discoverTimeout.setInterval(3000);
    connect(&m_discoverTimeout, &QTimer::timeout, this, [this] {
        if (!m_describing)
            fail(tr("no UPnP router answered"));
    });
    // routers may drop leases; renew well before the 2 h lease runs out
    m_renew.setInterval(45 * 60 * 1000);
    connect(&m_renew, &QTimer::timeout, this, [this] {
        if (m_external)
            addMapping(0);
    });
}

PartyUpnp::~PartyUpnp()
{
    unmap();
}

void PartyUpnp::map(quint16 internalPort)
{
    if (internalPort == 0)
        return;
    if (m_external && m_internal == internalPort)
        return;
    unmap();
    m_internal = internalPort;
    if (m_control.isValid())
        addMapping(0);
    else
        discover();
}

void PartyUpnp::discover()
{
    if (!m_udp) {
        m_udp = new QUdpSocket(this);
        connect(m_udp, &QUdpSocket::readyRead, this, &PartyUpnp::onDatagrams);
        if (!m_udp->bind(QHostAddress(QHostAddress::AnyIPv4), 0)) {
            fail(tr("could not open a UDP socket"));
            return;
        }
    }
    m_describing = false;
    for (const auto& st : kSearchTargets) {
        const QByteArray msg = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: " + st.toUtf8() +
                               "\r\n\r\n";
        m_udp->writeDatagram(msg, kSsdpGroup, kSsdpPort);
    }
    m_discoverTimeout.start();
}

void PartyUpnp::onDatagrams()
{
    while (m_udp && m_udp->hasPendingDatagrams()) {
        const auto dg = m_udp->receiveDatagram();
        if (m_describing)
            continue;
        const QString text = QString::fromUtf8(dg.data());
        const auto m = QRegularExpression("^LOCATION:\\s*(\\S+)", QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption)
                           .match(text);
        if (!m.hasMatch())
            continue;
        const QUrl location(m.captured(1));
        if (!location.isValid() || location.scheme() != "http")
            continue;
        m_describing = true;
        fetchDescription(location);
    }
}

void PartyUpnp::fetchDescription(const QUrl& location)
{
    QNetworkRequest req(location);
    req.setTransferTimeout(4000);
    auto reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, location] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            m_describing = false;
            fail(tr("the router's UPnP description could not be read"));
            return;
        }
        QXmlStreamReader xml(reply->readAll());
        QUrl base = location;
        QString type, control, bestType, bestControl;
        int bestRank = 0;
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement())
                continue;
            const auto name = xml.name();
            if (name == QLatin1String("URLBase"))
                base = QUrl(xml.readElementText().trimmed());
            else if (name == QLatin1String("service"))
                type.clear(), control.clear();
            else if (name == QLatin1String("serviceType"))
                type = xml.readElementText().trimmed();
            else if (name == QLatin1String("controlURL")) {
                control = xml.readElementText().trimmed();
                const int rank = type.contains("WANIPConnection:2") ? 3 : type.contains("WANIPConnection:1") ? 2 : type.contains("WANPPPConnection") ? 1 : 0;
                if (rank > bestRank) {
                    bestRank = rank;
                    bestType = type;
                    bestControl = control;
                }
            }
        }
        if (bestRank == 0) {
            m_describing = false;
            fail(tr("the router doesn't offer port mapping"));
            return;
        }
        m_service = bestType;
        m_control = base.resolved(QUrl(bestControl));
        m_localIp = localAddressFor(QHostAddress(location.host()));
        if (m_localIp.isEmpty()) {
            fail(tr("couldn't tell this PC's address on the router's network"));
            return;
        }
        // a router behind another NAT (carrier-grade NAT) can't be reached from outside, mapping it would be useless
        soap("GetExternalIPAddress", {}, [this](bool ok, const QString& body) {
            const auto m = QRegularExpression("<NewExternalIPAddress>([^<]*)</NewExternalIPAddress>").match(body);
            if (ok && m.hasMatch() && !isPublicV4(QHostAddress(m.captured(1).trimmed()))) {
                fail(tr("your router is behind another network (carrier-grade NAT), so friends can't reach it directly"));
                return;
            }
            addMapping(0);
        });
    });
}

void PartyUpnp::addMapping(int attempt)
{
    if (!m_internal || !m_control.isValid())
        return;
    // same port outside as inside; on a clash try a few others
    const quint16 external = attempt == 0 && m_external ? m_external : quint16(m_internal + attempt);
    const int lease = attempt >= 4 ? 0 : 7200;  // some routers only take permanent leases
    const QString args = QString("<NewRemoteHost></NewRemoteHost><NewExternalPort>%1</NewExternalPort><NewProtocol>TCP</NewProtocol>"
                                 "<NewInternalPort>%2</NewInternalPort><NewInternalClient>%3</NewInternalClient><NewEnabled>1</NewEnabled>"
                                 "<NewPortMappingDescription>BRTHRHD party world</NewPortMappingDescription>"
                                 "<NewLeaseDuration>%4</NewLeaseDuration>")
                             .arg(external)
                             .arg(m_internal)
                             .arg(m_localIp)
                             .arg(lease);
    m_pendingExternal = external;
    soap("AddPortMapping", args, [this, attempt, external](bool ok, const QString& body) {
        if (ok) {
            const bool fresh = m_external != external;
            m_external = external;
            m_renew.start();
            if (fresh)
                emit mapped(external);
            return;
        }
        if (attempt < 4 && (body.contains("718") || body.contains("ConflictInMappingEntry") || body.contains("725") ||
                            body.contains("OnlyPermanentLeasesSupported"))) {
            addMapping(body.contains("725") || body.contains("OnlyPermanentLeasesSupported") ? 4 : attempt + 1);
            return;
        }
        m_external = 0;
        fail(tr("the router refused the port mapping"));
    });
}

void PartyUpnp::unmap()
{
    m_renew.stop();
    if (!m_external || !m_control.isValid()) {
        m_external = 0;
        return;
    }
    const QString args = QString("<NewRemoteHost></NewRemoteHost><NewExternalPort>%1</NewExternalPort><NewProtocol>TCP</NewProtocol>")
                             .arg(m_external);
    m_external = 0;
    soap("DeletePortMapping", args, [](bool, const QString&) {});
}

void PartyUpnp::soap(const QString& action, const QString& args, const std::function<void(bool, const QString&)>& done)
{
    const QString body = QString(R"(<?xml version="1.0"?>)"
                                 R"(<s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" )"
                                 R"(s:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body>)"
                                 R"(<u:%1 xmlns:u="%2">%3</u:%1></s:Body></s:Envelope>)")
                             .arg(action, m_service, args);
    QNetworkRequest req(m_control);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "text/xml; charset=\"utf-8\"");
    req.setRawHeader("SOAPAction", QString("\"%1#%2\"").arg(m_service, action).toUtf8());
    req.setTransferTimeout(4000);
    auto reply = m_nam->post(req, body.toUtf8());
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const QString text = QString::fromUtf8(reply->readAll());
        done(reply->error() == QNetworkReply::NoError, text);
    });
}

void PartyUpnp::fail(const QString& reason)
{
    m_discoverTimeout.stop();
    qWarning() << "[party] UPnP:" << reason;
    emit failed(reason);
}
