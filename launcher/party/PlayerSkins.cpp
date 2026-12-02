// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby / party support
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

#include "PlayerSkins.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPointer>

#include "Application.h"

PlayerSkins* PlayerSkins::instance()
{
    static QPointer<PlayerSkins> s_instance;
    if (!s_instance)
        s_instance = new PlayerSkins(APPLICATION);
    return s_instance;
}

PlayerSkins::PlayerSkins(QObject* parent) : QObject(parent) {}

QString PlayerSkins::keyFor(const QString& name, const QString& provider, const QString& skinUrl)
{
    if (!skinUrl.isEmpty())
        return skinUrl;
    return provider + ':' + name.toLower();
}

QUrl PlayerSkins::skinUrlFor(const QString& name, const QString& provider, const QString& skinUrl)
{
    if (!skinUrl.isEmpty())
        return QUrl(skinUrl);
    if (name.isEmpty())
        return {};
    // Ely.by serves skins by nickname (it also proxies Mojang skins for names it doesn't know)
    if (provider == "elyby" || provider == "offline" || provider.isEmpty())
        return QUrl(QString("http://skinsystem.ely.by/skins/%1.png").arg(QString::fromUtf8(QUrl::toPercentEncoding(name))));
    return {};
}

QImage PlayerSkins::skin(const QString& name, const QString& provider, const QString& skinUrl)
{
    const auto key = keyFor(name, provider, skinUrl);
    auto it = m_skins.constFind(key);
    if (it != m_skins.constEnd())
        return *it;
    if (!m_pending.contains(key) && !m_failed.contains(key)) {
        auto url = skinUrlFor(name, provider, skinUrl);
        if (url.isValid())
            fetch(key, url);
        else
            m_failed.insert(key);
    }
    return {};
}

void PlayerSkins::fetch(const QString& key, const QUrl& url)
{
    m_pending.insert(key);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(20000);
    auto reply = APPLICATION->network()->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, key] {
        reply->deleteLater();
        m_pending.remove(key);
        QImage image;
        if (reply->error() == QNetworkReply::NoError)
            image.loadFromData(reply->readAll());
        if (image.isNull() || image.width() != 64 || (image.height() != 64 && image.height() != 32)) {
            m_failed.insert(key);
            return;
        }
        m_skins.insert(key, image.convertToFormat(QImage::Format_ARGB32));
        emit skinReady(key);
    });
}

QPixmap PlayerSkins::face(const QString& name, const QString& provider, const QString& skinUrl, int size)
{
    auto image = skin(name, provider, skinUrl);
    if (image.isNull()) {
        // deterministic placeholder colour per name so lists don't look identical while loading
        auto hue = static_cast<int>(qHash(name.toLower()) % 360);
        image = defaultSkin(QColor::fromHsv(hue, 120, 200));
    }
    return faceFromSkin(image, size);
}

QPixmap PlayerSkins::faceFromSkin(const QImage& source, int size)
{
    if (source.isNull())
        return {};
    QImage skinImage = source.convertToFormat(QImage::Format_ARGB32);
    QImage faceImage(8, 8, QImage::Format_ARGB32);
    faceImage.fill(Qt::transparent);
    QPainter p(&faceImage);
    p.drawImage(0, 0, skinImage.copy(8, 8, 8, 8));
    // hat layer, unless it is a solid fill (common on old 64x32 skins, Minecraft hides those)
    QImage hat = skinImage.copy(40, 8, 8, 8);
    bool solid = true;
    const QRgb firstPixel = hat.pixel(0, 0);
    for (int y = 0; y < 8 && solid; y++) {
        for (int x = 0; x < 8; x++) {
            if (hat.pixel(x, y) != firstPixel || qAlpha(hat.pixel(x, y)) != 255) {
                solid = false;
                break;
            }
        }
    }
    if (!solid)
        p.drawImage(0, 0, hat);
    p.end();
    return QPixmap::fromImage(faceImage.scaled(size, size, Qt::IgnoreAspectRatio, Qt::FastTransformation));
}

QImage PlayerSkins::defaultSkin(const QColor& shirt)
{
    QImage img(64, 64, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    QPainter p(&img);
    const QColor skinTone(214, 170, 136);
    const QColor skinShade(196, 150, 118);
    const QColor hair(62, 42, 30);
    const QColor pants(52, 58, 82);
    const QColor shoes(38, 38, 44);
    const QColor shirtDark = shirt.darker(125);

    // fills the whole unwrapped texture area of a box: u,v origin, w x h x d
    auto box = [&p](int u, int v, int w, int h, int d, const QColor& c) {
        p.fillRect(u + d, v, 2 * w, d, c);        // top + bottom
        p.fillRect(u, v + d, 2 * (w + d), h, c);  // sides, front, back
    };

    // head
    box(0, 0, 8, 8, 8, skinTone);
    p.fillRect(8, 0, 8, 8, hair);   // top
    p.fillRect(0, 8, 32, 2, hair);  // hairline all around
    p.fillRect(24, 8, 8, 6, hair);  // back of the head
    p.fillRect(0, 10, 2, 2, hair);  // sideburns
    p.fillRect(22, 10, 2, 2, hair);
    // face
    p.fillRect(9, 12, 2, 1, Qt::white);
    p.fillRect(10, 12, 1, 1, QColor(40, 60, 110));
    p.fillRect(13, 12, 2, 1, Qt::white);
    p.fillRect(13, 12, 1, 1, QColor(40, 60, 110));
    p.fillRect(11, 14, 2, 1, skinShade);
    p.fillRect(10, 15, 4, 1, QColor(150, 90, 80));

    // body + sleeves
    box(16, 16, 8, 12, 4, shirt);
    p.fillRect(16, 30, 24, 2, shirtDark);  // hem
    p.fillRect(20, 20, 8, 1, shirtDark);   // collar line
    box(40, 16, 4, 12, 4, skinTone);       // right arm
    p.fillRect(40, 20, 16, 4, shirt);      // sleeve
    p.fillRect(44, 16, 4, 4, shirt);       // shoulder top
    box(32, 48, 4, 12, 4, skinTone);       // left arm
    p.fillRect(32, 52, 16, 4, shirt);
    p.fillRect(36, 48, 4, 4, shirt);

    // legs
    box(0, 16, 4, 12, 4, pants);
    p.fillRect(0, 30, 16, 2, shoes);
    p.fillRect(8, 16, 4, 4, shoes);  // sole
    box(16, 48, 4, 12, 4, pants);
    p.fillRect(16, 62, 16, 2, shoes);
    p.fillRect(24, 48, 4, 4, shoes);
    p.end();
    return img;
}
