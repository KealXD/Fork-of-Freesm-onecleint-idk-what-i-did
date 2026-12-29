// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Draw your own cape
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

#include "CapeEditorDialog.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <functional>

#include "brthrhd/Cosmetics.h"
#include "ui/lobby/LobbyUtils.h"
#include "ui/lobby/PlayerModelWidget.h"

namespace {
constexpr int kW = 10;
constexpr int kH = 16;

QImage blankFace(const QColor& c)
{
    QImage img(kW, kH, QImage::Format_ARGB32);
    img.fill(c);
    return img;
}

QImage darker(const QImage& src, int factor)
{
    QImage out = src.copy();
    for (int y = 0; y < out.height(); y++)
        for (int x = 0; x < out.width(); x++)
            out.setPixelColor(x, y, out.pixelColor(x, y).darker(factor));
    return out;
}
}  // namespace

/** The two faces, big enough to draw on. Left button paints with the tool, right button picks a colour. */
class CapeCanvas : public QWidget {
   public:
    enum class Tool { Pencil, Fill, Picker };

    explicit CapeCanvas(QWidget* parent) : QWidget(parent)
    {
        setMinimumSize(2 * kW * 16 + 60, kH * 16 + 40);
        setCursor(Qt::CrossCursor);
        setMouseTracking(true);
    }

    QImage outside = blankFace(QColor("#8a5cff"));
    QImage inside = blankFace(QColor("#5a3aa8"));
    QColor color = QColor("#ffffff");
    Tool tool = Tool::Pencil;
    bool insideLocked = true;  // the inside follows the outside
    std::function<void()> onChange;
    std::function<void(const QColor&)> onPick;

    void undo()
    {
        if (m_undo.isEmpty())
            return;
        auto [o, i] = m_undo.takeLast();
        outside = o;
        inside = i;
        update();
        if (onChange)
            onChange();
    }

   protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const int cell = cellSize();
        for (int face = 0; face < 2; face++) {
            const QRect r = faceRect(face, cell);
            const QImage& img = face == 0 ? outside : inside;
            p.setPen(palette().color(QPalette::WindowText));
            p.drawText(QRect(r.left(), 0, r.width(), r.top() - 4), Qt::AlignHCenter | Qt::AlignBottom,
                       face == 0 ? QObject::tr("Outside") : (insideLocked ? QObject::tr("Inside (follows outside)") : QObject::tr("Inside")));
            p.drawImage(r, img);
            if (face == 1 && insideLocked)
                p.fillRect(r, QColor(0, 0, 0, 90));
            // grid
            p.setPen(QColor(255, 255, 255, 28));
            for (int x = 0; x <= kW; x++)
                p.drawLine(r.left() + x * cell, r.top(), r.left() + x * cell, r.bottom());
            for (int y = 0; y <= kH; y++)
                p.drawLine(r.left(), r.top() + y * cell, r.right(), r.top() + y * cell);
            if (m_hover.x() == face) {
                p.setPen(QPen(QColor(255, 255, 255, 200), 2));
                p.drawRect(r.left() + m_hoverPx.x() * cell, r.top() + m_hoverPx.y() * cell, cell, cell);
            }
        }
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        int face;
        QPoint px;
        if (!hit(e->position().toPoint(), face, px))
            return;
        if (e->button() == Qt::RightButton || tool == Tool::Picker) {
            color = (face == 0 ? outside : inside).pixelColor(px);
            if (onPick)
                onPick(color);
            return;
        }
        if (face == 1 && insideLocked)
            return;
        m_undo.append({ outside, inside });
        if (m_undo.size() > 60)
            m_undo.removeFirst();
        apply(face, px);
        m_painting = tool == Tool::Pencil;
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        int face;
        QPoint px;
        if (hit(e->position().toPoint(), face, px)) {
            m_hover = QPoint(face, 0);
            m_hoverPx = px;
            if (m_painting && (e->buttons() & Qt::LeftButton) && !(face == 1 && insideLocked))
                apply(face, px);
        } else {
            m_hover = QPoint(-1, 0);
        }
        update();
    }

    void mouseReleaseEvent(QMouseEvent*) override { m_painting = false; }
    void leaveEvent(QEvent*) override
    {
        m_hover = QPoint(-1, 0);
        update();
    }

   private:
    int cellSize() const { return qMax(6, qMin((width() - 60) / (2 * kW), (height() - 40) / kH)); }
    QRect faceRect(int face, int cell) const
    {
        const int total = 2 * kW * cell + 40;
        const int left = (width() - total) / 2 + face * (kW * cell + 40);
        return QRect(left, 30, kW * cell, kH * cell);
    }
    bool hit(const QPoint& pos, int& face, QPoint& px) const
    {
        const int cell = cellSize();
        for (int f = 0; f < 2; f++) {
            const QRect r = faceRect(f, cell);
            if (r.contains(pos)) {
                face = f;
                px = QPoint(qBound(0, (pos.x() - r.left()) / cell, kW - 1), qBound(0, (pos.y() - r.top()) / cell, kH - 1));
                return true;
            }
        }
        return false;
    }
    void apply(int face, const QPoint& px)
    {
        QImage& img = face == 0 ? outside : inside;
        if (tool == Tool::Fill) {
            const QColor target = img.pixelColor(px);
            if (target == color)
                return;
            QList<QPoint> stack{ px };
            while (!stack.isEmpty()) {
                const QPoint q = stack.takeLast();
                if (q.x() < 0 || q.y() < 0 || q.x() >= kW || q.y() >= kH || img.pixelColor(q) != target)
                    continue;
                img.setPixelColor(q, color);
                stack << QPoint(q.x() + 1, q.y()) << QPoint(q.x() - 1, q.y()) << QPoint(q.x(), q.y() + 1) << QPoint(q.x(), q.y() - 1);
            }
        } else {
            if (img.pixelColor(px) == color)
                return;
            img.setPixelColor(px, color);
        }
        update();
        if (onChange)
            onChange();
    }

    QList<QPair<QImage, QImage>> m_undo;
    bool m_painting = false;
    QPoint m_hover{ -1, 0 };
    QPoint m_hoverPx;
};

/** The pixels of a cape texture that vanilla's elytra is made of, a row each; bit 0 is x = 22. The mod's CapeElytra has the same. */
static constexpr quint32 kElytraShape[22] = {
    0x03fe00, 0x000c00, 0x0ff000, 0x1ff000, 0x3fe000, 0x3fe000, 0x3fe000, 0x7fe000,
    0x7fe000, 0x7fe000, 0x7fe000, 0xffc001, 0xffc001, 0xffc001, 0xffc001, 0xffc001,
    0xff8001, 0xff8001, 0xff8001, 0xff0001, 0xff0001, 0xfe0001,
};

QImage CapeEditorDialog::compose(const QImage& outside, const QImage& inside, int scale)
{
    const int k = qMax(1, scale);
    QImage tex(64 * k, 32 * k, QImage::Format_ARGB32);
    tex.fill(Qt::transparent);
    QPainter p(&tex);
    p.setRenderHint(QPainter::SmoothPixmapTransform, k > 1 && outside.width() != kW);
    // one cape pixel's worth of the source, along each border
    const auto top = [](const QImage& f) { return QRect(0, 0, f.width(), qMax(1, f.height() / kH)); };
    const auto bottom = [](const QImage& f) { const int t = qMax(1, f.height() / kH); return QRect(0, f.height() - t, f.width(), t); };
    const auto left = [](const QImage& f) { return QRect(0, 0, qMax(1, f.width() / kW), f.height()); };
    const auto right = [](const QImage& f) { const int t = qMax(1, f.width() / kW); return QRect(f.width() - t, 0, t, f.height()); };
    const auto r = [k](int x, int y, int w, int h) { return QRect(x * k, y * k, w * k, h * k); };
    // the cape box (10x16x1 at 0,0): faces, then the 1 px edges from the outside's border pixels
    p.drawImage(r(1, 1, kW, kH), outside);
    p.drawImage(r(12, 1, kW, kH), inside);
    p.drawImage(r(1, 0, kW, 1), outside, top(outside));
    p.drawImage(r(11, 0, kW, 1), outside, bottom(outside));
    p.drawImage(r(0, 1, 1, kH), outside, left(outside));
    p.drawImage(r(11, 1, 1, kH), outside, right(outside));
    // the elytra (10x20x2 at 22,0) wears the same picture. Its boxes only look like wings because most of their texture is
    // see-through, so just the pixels vanilla's elytra has are painted; the side facing outwards is the one at 36,2
    QRegion wings;
    for (int y = 0; y < 22; ++y)
        for (int x = 0; x < 24; ++x)
            if (kElytraShape[y] >> x & 1)
                wings += r(22 + x, y, 1, 1);
    p.setClipRegion(wings);
    p.drawImage(r(36, 2, kW, 20), outside);
    p.drawImage(r(22, 2, 2, 20), outside, right(outside));
    p.drawImage(r(34, 2, 2, 20), outside, left(outside));
    p.drawImage(r(24, 0, kW, 2), outside, top(outside));
    p.drawImage(r(34, 0, kW, 2), outside, top(outside));
    p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    for (const QRect& edge : { r(22, 0, 24, 2), r(22, 2, 2, 20), r(34, 2, 2, 20) })
        p.fillRect(edge, QColor(0, 0, 0, 64));
    return tex;
}

CapeEditorDialog::CapeEditorDialog(const QString& existingId, const QImage& skin, bool slim, const LobbyStyle& style, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(existingId.isEmpty() ? tr("Draw a cape") : tr("Edit cape"));
    LobbyUtils::applyStyle(this, style);
    resize(860, 560);

    auto root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(10);
    root->addWidget(LobbyUtils::label(existingId.isEmpty() ? tr("Draw a cape") : tr("Edit cape"), "title", this));
    auto intro = LobbyUtils::label(tr("Paint the outside and inside of your cape, or import a picture. Other players with BRTHRHD "
                                      "Cosmetics see it too once you're signed in with a Microsoft or Ely.by account. "
                                      "Keep it friendly: everyone can see it."),
                                   "muted", this);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto body = new QHBoxLayout();
    body->setSpacing(16);
    root->addLayout(body, 1);

    auto left = new QVBoxLayout();
    m_canvas = new CapeCanvas(this);
    left->addWidget(m_canvas, 1);

    // tools
    auto tools = new QHBoxLayout();
    tools->setSpacing(6);
    auto group = new QButtonGroup(this);
    const QList<QPair<CapeCanvas::Tool, QString>> toolNames{ { CapeCanvas::Tool::Pencil, tr("Pencil") },
                                                             { CapeCanvas::Tool::Fill, tr("Fill") },
                                                             { CapeCanvas::Tool::Picker, tr("Pick colour") } };
    for (const auto& [tool, name] : toolNames) {
        auto b = LobbyUtils::button(name, this);
        b->setCheckable(true);
        b->setChecked(tool == CapeCanvas::Tool::Pencil);
        group->addButton(b);
        connect(b, &QPushButton::clicked, this, [this, tool] { m_canvas->tool = tool; });
        tools->addWidget(b);
    }
    auto undo = LobbyUtils::button(tr("Undo"), this);
    undo->setShortcut(QKeySequence::Undo);
    connect(undo, &QPushButton::clicked, this, [this] { m_canvas->undo(); });
    tools->addWidget(undo);
    tools->addStretch(1);
    m_mirror = new QCheckBox(tr("Inside follows outside"), this);
    m_mirror->setChecked(true);
    m_mirror->setToolTip(tr("The inside is a slightly darker copy of the outside"));
    connect(m_mirror, &QCheckBox::toggled, this, [this](bool on) {
        m_canvas->insideLocked = on;
        if (!m_source.isNull() && !m_sourceIsTexture)
            applyImport();  // the picture's own inside follows too
        else
            changed();
    });
    tools->addWidget(m_mirror);
    left->addLayout(tools);

    // colours
    auto colors = new QHBoxLayout();
    colors->setSpacing(4);
    m_colorButton = new QPushButton(this);
    m_colorButton->setFixedSize(44, 28);
    m_colorButton->setToolTip(tr("Choose any colour"));
    connect(m_colorButton, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_canvas->color, this, tr("Cape colour"));
        if (c.isValid())
            setColor(c);
    });
    colors->addWidget(m_colorButton);
    const QStringList swatches{ "#ffffff", "#c8c8c8", "#6e6e6e", "#1d1d21", "#000000", "#e53935", "#ff8f00", "#fdd835",
                                "#43a047", "#00acc1", "#1e88e5", "#3949ab", "#8a5cff", "#d81b60", "#6d4c41", "#ffc0cb" };
    for (const auto& hex : swatches) {
        auto s = new QPushButton(this);
        s->setFixedSize(22, 22);
        s->setCursor(Qt::PointingHandCursor);
        s->setStyleSheet(QString("QPushButton { background: %1; border: 1px solid rgba(255,255,255,60); border-radius: 4px; }").arg(hex));
        connect(s, &QPushButton::clicked, this, [this, hex] { setColor(QColor(hex)); });
        colors->addWidget(s);
    }
    colors->addStretch(1);
    left->addLayout(colors);
    m_hint = LobbyUtils::label(tr("Right-click a pixel to pick up its colour."), "muted", this);
    left->addWidget(m_hint);
    body->addLayout(left, 1);

    // live preview
    auto right = new QVBoxLayout();
    m_preview = new PlayerModelWidget(this);
    m_preview->setMinimumSize(220, 320);
    m_preview->setSkin(skin, slim);
    m_preview->setView(160, 6);
    m_preview->setToolTip(tr("Drag to turn"));
    right->addWidget(m_preview, 1);
    auto import = LobbyUtils::button(tr("Import picture…"), this);
    import->setToolTip(tr("A cape texture (twice as wide as tall) or any picture for the outside"));
    connect(import, &QPushButton::clicked, this, &CapeEditorDialog::importImage);
    right->addWidget(import);
    auto qualityRow = new QHBoxLayout();
    qualityRow->addWidget(LobbyUtils::label(tr("Quality"), "muted", this));
    m_quality = new QComboBox(this);
    m_quality->setToolTip(tr("How detailed an imported picture stays. Higher looks sharper up close but makes a bigger file."));
    m_quality->addItem(tr("Auto"), 0);
    const QList<QPair<int, QString>> qualities{ { 64, tr("Classic") }, { 128, tr("2×") }, { 256, tr("4×") }, { 512, tr("8×") },
                                                { 1024, tr("HD") },   { 2048, tr("2K") }, { 4096, tr("4K") } };
    for (const auto& [w, name] : qualities)
        m_quality->addItem(QString("%1 (%2×%3)").arg(name).arg(w).arg(w / 2), w);
    connect(m_quality, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_source.isNull())
            applyImport();
    });
    qualityRow->addWidget(m_quality, 1);
    right->addLayout(qualityRow);
    m_qualityInfo = LobbyUtils::label(QString(), "muted", this);
    m_qualityInfo->setWordWrap(true);
    right->addWidget(m_qualityInfo);
    body->addLayout(right);

    auto buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto cancel = LobbyUtils::button(tr("Cancel"), this);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    auto saveButton = LobbyUtils::button(tr("Save and wear"), this, "lobbyAccent");
    saveButton->setDefault(true);
    connect(saveButton, &QPushButton::clicked, this, &CapeEditorDialog::save);
    buttons->addWidget(cancel);
    buttons->addWidget(saveButton);
    root->addLayout(buttons);

    m_canvas->onChange = [this] {
        m_imported = QImage();  // edited: build the texture from the faces from now on
        m_source = QImage();
        changed();
    };
    m_canvas->onPick = [this](const QColor& c) { setColor(c); };

    if (!existingId.isEmpty()) {
        QImage tex(Cosmetics::customCapeFile(existingId));
        if (!tex.isNull()) {
            const QImage small = tex.width() == 64 ? tex.convertToFormat(QImage::Format_ARGB32)
                                                   : tex.scaled(64, 32, Qt::IgnoreAspectRatio, Qt::FastTransformation).convertToFormat(QImage::Format_ARGB32);
            m_canvas->outside = small.copy(1, 1, kW, kH);
            m_canvas->inside = small.copy(12, 1, kW, kH);
            const bool follows = m_canvas->inside == darker(m_canvas->outside.mirrored(true, false), 130);
            m_mirror->setChecked(follows);
            m_canvas->insideLocked = follows;
            if (tex.width() != 64) {
                m_imported = tex.convertToFormat(QImage::Format_ARGB32);
                m_source = m_imported;
                m_sourceIsTexture = true;
            }
        }
    }
    setColor(m_canvas->color);
    changed();
}

void CapeEditorDialog::setColor(const QColor& color)
{
    m_canvas->color = color;
    m_colorButton->setStyleSheet(QString("QPushButton { background: %1; border: 2px solid rgba(255,255,255,140); border-radius: 6px; }").arg(color.name()));
}

void CapeEditorDialog::changed()
{
    if (m_canvas->insideLocked)
        m_canvas->inside = darker(m_canvas->outside.mirrored(true, false), 130);
    m_canvas->update();
    const QImage tex = m_imported.isNull() ? compose(m_canvas->outside, m_canvas->inside) : m_imported;
    m_preview->setCapeImage(tex);
    m_qualityInfo->setText(m_source.isNull() ? tr("Drawn capes are classic pixel art (64×32). Import a picture to use a higher quality.")
                                             : tr("This cape: %1×%2").arg(tex.width()).arg(tex.height()));
}

void CapeEditorDialog::importImage()
{
    const QString file = QFileDialog::getOpenFileName(this, tr("Import a picture"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                                                      tr("Images (*.png *.jpg *.jpeg *.bmp *.gif *.webp)"));
    if (file.isEmpty())
        return;
    QImage img(file);
    if (img.isNull()) {
        QMessageBox::warning(this, tr("Import a picture"), tr("That file couldn't be opened as a picture."));
        return;
    }
    m_source = img.convertToFormat(QImage::Format_ARGB32);
    m_sourceIsTexture = m_source.width() == m_source.height() * 2 && m_source.width() >= 64;
    applyImport();
}

int CapeEditorDialog::importWidth() const
{
    const int picked = m_quality->currentData().toInt();
    if (picked > 0)
        return picked;
    // Auto: as much detail as the picture has, in steps of 64x32
    int w = 64;
    if (m_sourceIsTexture)
        while (w * 2 <= qMin(4096, m_source.width()))
            w *= 2;
    else  // the outside face is 10x16 cape pixels
        while (w * 2 <= 4096 && kW * (w * 2 / 64) <= m_source.width() && kH * (w * 2 / 64) <= m_source.height())
            w *= 2;
    return w;
}

void CapeEditorDialog::applyImport()
{
    const int w = importWidth();
    const int k = w / 64;
    if (m_sourceIsTexture) {
        // a whole cape texture: kept as it is, only resized to the quality picked
        QImage tex = m_source.width() == w ? m_source
                                           : m_source.scaled(w, w / 2, Qt::IgnoreAspectRatio,
                                                             m_source.width() < w || m_source.width() % w == 0 ? Qt::FastTransformation : Qt::SmoothTransformation);
        const QImage small = m_source.scaled(64, 32, Qt::IgnoreAspectRatio, m_source.width() % 64 == 0 ? Qt::FastTransformation : Qt::SmoothTransformation);
        m_canvas->outside = small.copy(1, 1, kW, kH);
        m_canvas->inside = small.copy(12, 1, kW, kH);
        m_mirror->blockSignals(true);
        m_mirror->setChecked(false);
        m_mirror->blockSignals(false);
        m_canvas->insideLocked = false;
        m_imported = tex.convertToFormat(QImage::Format_ARGB32);
    } else {
        // any picture: fill the outside with it, cropped to the cape's shape (capes are opaque in game)
        const auto cover = [this](int fw, int fh) {
            QImage face = m_source.scaled(fw, fh, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            face = face.copy((face.width() - fw) / 2, (face.height() - fh) / 2, fw, fh);
            QImage opaque(fw, fh, QImage::Format_ARGB32);
            opaque.fill(QColor("#1d1d21"));
            QPainter(&opaque).drawImage(0, 0, face);
            return opaque;
        };
        m_canvas->outside = cover(kW, kH);
        if (m_canvas->insideLocked)
            m_canvas->inside = darker(m_canvas->outside.mirrored(true, false), 130);
        if (k == 1) {
            m_imported = QImage();
        } else {
            const QImage outside = cover(kW * k, kH * k);
            const QImage inside = m_canvas->insideLocked ? darker(outside.mirrored(true, false), 130)
                                                         : m_canvas->inside.scaled(kW * k, kH * k, Qt::IgnoreAspectRatio, Qt::FastTransformation);
            m_imported = compose(outside, inside, k);
        }
    }
    changed();
}

void CapeEditorDialog::save()
{
    const QImage tex = m_imported.isNull() ? compose(m_canvas->outside, m_canvas->inside) : m_imported;
    const QString id = Cosmetics::saveCustomCape(tex);
    if (id.isEmpty()) {
        QMessageBox::warning(this, tr("Save cape"),
                             tex.width() > 64 ? tr("This cape is too big to share at %1×%2. Pick a lower quality and try again.").arg(tex.width()).arg(tex.height())
                                              : tr("The cape couldn't be saved."));
        return;
    }
    m_savedId = id;
    accept();
}
