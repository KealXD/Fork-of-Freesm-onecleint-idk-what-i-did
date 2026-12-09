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

#include "LobbyBackground.h"
#include "LobbyScenery.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QRandomGenerator>

#include "Application.h"
#include "ui/themes/ThemeManager.h"

void LobbyBackground::setStyle(const LobbyStyle& style)
{
    m_style = style;
}

void LobbyBackground::setInstanceImage(const QString& path)
{
    m_instanceImage = path;
}

QImage LobbyBackground::sourceImage()
{
    QString path;
    if (m_style.backgroundMode == "image")
        path = m_style.backgroundImage;
    else if (m_style.backgroundMode == "instance")
        path = m_instanceImage;
    else if (m_style.backgroundMode == "cat")
        path = APPLICATION->themeManager()->getCatPack();
    if (path.isEmpty())
        return {};
    if (path != m_loadedPath) {
        m_loadedPath = path;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        // keep memory and blur cost sane for huge wallpapers
        const auto size = reader.size();
        if (size.isValid() && (size.width() > 3840 || size.height() > 2160))
            reader.setScaledSize(size.scaled(3840, 2160, Qt::KeepAspectRatio));
        m_loadedImage = reader.read();
    }
    return m_loadedImage;
}

void LobbyBackground::paint(QPainter& painter, const QRect& rect)
{
    const auto key = m_style.backgroundKey() + '|' + m_instanceImage + '|' + QString::number(rect.width()) + 'x' +
                     QString::number(rect.height()) + '|' +
                     (m_style.backgroundMode == "cat" ? APPLICATION->themeManager()->getCatPack() : "");
    if (key != m_cacheKey || m_cache.isNull()) {
        m_cache = render(rect.size());
        m_cacheKey = key;
    }
    painter.drawPixmap(rect.topLeft(), m_cache);
}

QPixmap LobbyBackground::render(const QSize& size)
{
    if (size.isEmpty())
        return {};
    QImage canvas(size, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(m_style.dark ? QColor(12, 11, 18) : QColor(240, 240, 246));
    QPainter p(&canvas);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRect rect(QPoint(0, 0), size);

    bool drewImage = false;
    if (m_style.backgroundMode == "solid") {
        p.fillRect(rect, m_style.solidColor);
        drewImage = true;
    } else if (LobbyScenery::isScenery(m_style.backgroundMode)) {
        LobbyScenery::paint(p, rect, m_style.backgroundMode);
        drewImage = true;
    } else if (m_style.backgroundMode != "procedural") {
        auto image = sourceImage();
        if (!image.isNull()) {
            const auto fit = m_style.backgroundFit;
            if (fit == "tile") {
                p.fillRect(rect, QBrush(image));
            } else if (fit == "stretch") {
                p.drawImage(rect, image);
            } else if (fit == "center") {
                p.drawImage(QPoint((size.width() - image.width()) / 2, (size.height() - image.height()) / 2), image);
            } else {
                const auto mode = fit == "contain" ? Qt::KeepAspectRatio : Qt::KeepAspectRatioByExpanding;
                const auto scaled = image.size().scaled(size, mode);
                const QRect target(QPoint((size.width() - scaled.width()) / 2, (size.height() - scaled.height()) / 2), scaled);
                p.drawImage(target, image);
            }
            drewImage = true;
        }
    }
    if (!drewImage && m_style.platinum) {
        // Platinum: black field, the V emblem large and faint, fine silver diagonals
        p.fillRect(rect, QColor(4, 4, 5));
        QImage art(":/brthrhd/splash-platinum.png");
        if (!art.isNull()) {
            const auto scaled = art.size().scaled(size, Qt::KeepAspectRatioByExpanding);
            p.setOpacity(0.16);
            p.drawImage(QRect(QPoint((size.width() - scaled.width()) / 2, (size.height() - scaled.height()) / 2), scaled), art);
            p.setOpacity(1);
        }
        p.setPen(QPen(QColor(255, 255, 255, 10), 1));
        for (int x = -size.height(); x < size.width(); x += 22)
            p.drawLine(x, size.height(), x + size.height(), 0);
        drewImage = true;
    }
    if (!drewImage && m_style.tungsten) {
        // Tungsten: navy field with the Vladistan flag, dimmed, and faint steel diagonals
        p.fillRect(rect, QColor(8, 16, 38));
        QImage art(":/brthrhd/splash-tungsten.png");
        if (!art.isNull()) {
            const auto scaled = art.size().scaled(size, Qt::KeepAspectRatioByExpanding);
            p.setOpacity(0.30);
            p.drawImage(QRect(QPoint((size.width() - scaled.width()) / 2, (size.height() - scaled.height()) / 2), scaled), art);
            p.setOpacity(1);
        }
        p.setPen(QPen(QColor(170, 200, 255, 12), 1));
        for (int x = -size.height(); x < size.width(); x += 26)
            p.drawLine(x, 0, x + size.height(), size.height());
        drewImage = true;
    }
    if (!drewImage)
        paintProcedural(p, rect, m_style.accent, m_style.dark);
    p.end();

    if (m_style.backgroundBlur > 0)
        canvas = blurred(canvas, m_style.backgroundBlur);

    QPainter overlay(&canvas);
    if (m_style.backgroundDim > 0)
        overlay.fillRect(rect,
                         QColor(m_style.dark ? 0 : 255, m_style.dark ? 0 : 255, m_style.dark ? 0 : 255, m_style.backgroundDim * 255 / 100));
    // soft vignette so panels at the edges stay readable on busy wallpapers
    QRadialGradient vignette(rect.center(), qMax(size.width(), size.height()) * 0.75);
    vignette.setColorAt(0.55, QColor(0, 0, 0, 0));
    vignette.setColorAt(1.0, QColor(0, 0, 0, m_style.dark ? 110 : 40));
    overlay.fillRect(rect, vignette);
    overlay.end();
    return QPixmap::fromImage(canvas);
}

void LobbyBackground::paintProcedural(QPainter& p, const QRect& rect, const QColor& accent, bool dark)
{
    const int w = rect.width();
    const int h = rect.height();
    const int hue = accent.hslHue() < 0 ? 260 : accent.hslHue();

    // sky
    QLinearGradient sky(rect.topLeft(), rect.bottomLeft());
    if (dark) {
        sky.setColorAt(0.0, QColor::fromHsl(hue, 60, 14));
        sky.setColorAt(0.55, QColor::fromHsl((hue + 20) % 360, 55, 26));
        sky.setColorAt(1.0, QColor::fromHsl((hue + 35) % 360, 45, 18));
    } else {
        sky.setColorAt(0.0, QColor::fromHsl(hue, 90, 236));
        sky.setColorAt(0.6, QColor::fromHsl((hue + 20) % 360, 80, 222));
        sky.setColorAt(1.0, QColor::fromHsl((hue + 35) % 360, 60, 205));
    }
    p.fillRect(rect, sky);

    // big glow behind where the player stands
    QRadialGradient glow(QPointF(w * 0.42, h * 0.38), qMax(w, h) * 0.45);
    QColor g1 = accent;
    g1.setAlpha(dark ? 95 : 70);
    QColor g2 = accent;
    g2.setAlpha(0);
    glow.setColorAt(0.0, g1);
    glow.setColorAt(1.0, g2);
    p.fillRect(rect, glow);

    QRandomGenerator rng(0x5eed1e5);  // fixed seed: the scene must not change between repaints

    // square "stars" / particles
    const int stars = qBound(40, w * h / 9000, 400);
    for (int i = 0; i < stars; i++) {
        const double x = rng.bounded(1.0) * w;
        const double y = rng.bounded(1.0) * h * 0.62;
        const int s = 1 + static_cast<int>(rng.bounded(3));
        QColor c = dark ? QColor(255, 255, 255) : accent.darker(150);
        c.setAlpha(static_cast<int>(25 + rng.bounded(110)));
        p.fillRect(QRectF(x, y, s, s), c);
    }

    // three layers of blocky hills, back to front
    const int block = qMax(14, h / 34);
    struct Layer {
        double base;  // baseline as a fraction of the height
        double amp;   // amplitude in blocks
        int lightness;
        int alpha;
    };
    const Layer layers[] = {
        { 0.62, 5.0, dark ? 30 : 200, 255 },
        { 0.73, 4.0, dark ? 20 : 175, 255 },
        { 0.84, 3.0, dark ? 12 : 150, 255 },
    };
    int layerIndex = 0;
    for (const auto& layer : layers) {
        const int columns = w / block + 2;
        QPainterPath path;
        path.moveTo(0, h);
        double height = rng.bounded(layer.amp);
        int lastTop = 0;
        for (int c = 0; c < columns; c++) {
            // random walk, pulled back towards the middle
            height += (rng.bounded(1.0) - 0.5) * 1.6 - (height - layer.amp / 2) * 0.12;
            height = qBound(0.0, height, layer.amp);
            const int top = static_cast<int>(h * layer.base - qRound(height) * block);
            path.lineTo(c * block, c == 0 ? top : lastTop);
            path.lineTo(c * block, top);
            lastTop = top;
        }
        path.lineTo(columns * block, lastTop);
        path.lineTo(columns * block, h);
        path.closeSubpath();
        QColor fill = QColor::fromHsl((hue + 10 * layerIndex) % 360, dark ? 35 : 30, layer.lightness);
        fill.setAlpha(layer.alpha);
        p.fillPath(path, fill);
        // accent rim light along the top edge of the front-most layers
        if (layerIndex > 0) {
            QColor rim = accent;
            rim.setAlpha(dark ? 70 + 40 * layerIndex : 90);
            p.strokePath(path, QPen(rim, qMax(2, block / 6)));
        }
        layerIndex++;
    }
}

QImage LobbyBackground::blurred(const QImage& input, int radius)
{
    if (radius <= 0 || input.isNull())
        return input;
    // blur a downscaled copy (much faster, and the result is soft anyway), then scale back up
    const int factor = radius > 6 ? 4 : 2;
    QImage img =
        input.scaled(qMax(1, input.width() / factor), qMax(1, input.height() / factor), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
            .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int r = qMax(1, radius / factor);
    const int w = img.width();
    const int h = img.height();
    QList<QRgb> line(qMax(w, h));

    auto boxPass = [&](bool horizontal) {
        const int outer = horizontal ? h : w;
        const int inner = horizontal ? w : h;
        for (int o = 0; o < outer; o++) {
            auto px = [&](int i) -> QRgb& {
                return horizontal ? reinterpret_cast<QRgb*>(img.scanLine(o))[i] : reinterpret_cast<QRgb*>(img.scanLine(i))[o];
            };
            for (int i = 0; i < inner; i++)
                line[i] = px(i);
            int sa = 0, sr = 0, sg = 0, sb = 0;
            const int window = 2 * r + 1;
            for (int i = -r; i <= r; i++) {
                const QRgb c = line[qBound(0, i, inner - 1)];
                sa += qAlpha(c);
                sr += qRed(c);
                sg += qGreen(c);
                sb += qBlue(c);
            }
            for (int i = 0; i < inner; i++) {
                px(i) = qRgba(sr / window, sg / window, sb / window, sa / window);
                const QRgb out = line[qBound(0, i - r, inner - 1)];
                const QRgb in = line[qBound(0, i + r + 1, inner - 1)];
                sa += qAlpha(in) - qAlpha(out);
                sr += qRed(in) - qRed(out);
                sg += qGreen(in) - qGreen(out);
                sb += qBlue(in) - qBlue(out);
            }
        }
    };
    for (int pass = 0; pass < 3; pass++) {
        boxPass(true);
        boxPass(false);
    }
    return img.scaled(input.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QString LobbyBackground::latestScreenshot(const QString& gameRoot)
{
    QDir dir(QDir(gameRoot).filePath("screenshots"));
    if (!dir.exists())
        return {};
    const auto files = dir.entryInfoList({ "*.png", "*.jpg", "*.jpeg" }, QDir::Files, QDir::Time);
    return files.isEmpty() ? QString() : files.first().absoluteFilePath();
}
