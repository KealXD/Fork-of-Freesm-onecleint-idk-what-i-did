// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Instance cards shared by the instance picker and the lobby Library
 */

#include "InstanceCards.h"

#include <QListWidgetItem>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>

#include "Application.h"
#include "BaseInstance.h"
#include "MMCTime.h"
#include "icons/IconList.h"
#include "party/PartyTypes.h"
#include "ui/lobby/LobbyUtils.h"

using namespace InstanceCards;

namespace {

class InstanceCardDelegate : public QStyledItemDelegate {
   public:
    InstanceCardDelegate(const LobbyStyle& style, QObject* parent, bool large) : QStyledItemDelegate(parent), m_style(style), m_large(large) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return m_large ? QSize(268, 96) : QSize(236, 86); }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(option.rect).adjusted(4, 4, -4, -4);
        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const qreal radius = qMax(4, m_style.radius * 2 / 3);

        QPainterPath path;
        path.addRoundedRect(r, radius, radius);
        QColor bg = m_style.input();
        if (hovered)
            bg = m_style.hover();
        p->fillPath(path, bg);
        if (index.data(CurrentRole).toBool()) {
            p->setPen(QPen(m_style.mutedText(), 1, Qt::DashLine));
            p->drawPath(path);
        }
        if (selected) {
            QColor glow = m_style.accent;
            glow.setAlpha(55);
            p->fillPath(path, glow);
            p->setPen(QPen(m_style.accent, 2));
            p->drawPath(path);
        }

        const QIcon icon = index.data(Qt::DecorationRole).value<QIcon>();
        const QRect iconRect(static_cast<int>(r.left()) + 12, static_cast<int>(r.center().y()) - 24, 48, 48);
        icon.paint(p, iconRect);

        const int textLeft = iconRect.right() + 12;
        const int textWidth = static_cast<int>(r.right()) - textLeft - 10;
        QFont nameFont = option.font;
        nameFont.setBold(true);
        nameFont.setPixelSize(m_style.px(14));
        p->setFont(nameFont);
        p->setPen(m_style.text());
        QFontMetrics fm(nameFont);
        const int top = static_cast<int>(r.top()) + 12;
        p->drawText(QRect(textLeft, top, textWidth, fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                    fm.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, textWidth));

        QFont small = option.font;
        small.setPixelSize(m_style.px(12));
        p->setFont(small);
        QFontMetrics sfm(small);
        p->setPen(m_style.mutedText());
        const int line2 = top + fm.height() + 3;
        p->drawText(QRect(textLeft, line2, textWidth, sfm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                    sfm.elidedText(index.data(VersionRole).toString(), Qt::ElideRight, textWidth));
        QString third = index.data(RunningRole).toBool() ? QObject::tr("● Running") : index.data(PlayedRole).toString();
        if (index.data(RunningRole).toBool())
            p->setPen(m_style.accent);
        p->drawText(QRect(textLeft, line2 + sfm.height() + 2, textWidth, sfm.height()), Qt::AlignLeft | Qt::AlignVCenter,
                    sfm.elidedText(third, Qt::ElideRight, textWidth));
        p->restore();
    }

   private:
    LobbyStyle m_style;
    bool m_large = false;
};
}  // namespace

QStyledItemDelegate* InstanceCards::delegate(const LobbyStyle& style, QObject* parent, bool large)
{
    return new InstanceCardDelegate(style, parent, large);
}

void InstanceCards::fill(QListWidgetItem* item, BaseInstance* inst, const QString& group)
{
    const auto info = PartyInstanceInfo::fromInstance(inst);
    item->setText(inst->name());
    item->setIcon(APPLICATION->icons()->getIcon(inst->iconKey()));
    item->setData(IdRole, inst->id());
    item->setData(GroupRole, group);
    item->setData(VersionRole, info.versionLine().isEmpty() ? inst->typeName() : info.versionLine());
    QString played = LobbyUtils::relativeTime(inst->lastLaunch());
    if (inst->totalTimePlayed() > 0)
        played += " · " + Time::prettifyDuration(inst->totalTimePlayed(), true);
    item->setData(PlayedRole, played);
    item->setData(LastLaunchRole, inst->lastLaunch());
    item->setData(RunningRole, inst->isRunning());
    item->setToolTip(QString("%1\n%2").arg(inst->name(), info.versionLine()));
}
