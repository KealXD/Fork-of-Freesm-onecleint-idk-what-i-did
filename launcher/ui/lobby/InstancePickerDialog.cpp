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

#include "InstancePickerDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "MMCTime.h"
#include "icons/IconList.h"
#include "party/PartyTypes.h"
#include "ui/lobby/LobbyUtils.h"

namespace {
enum Roles { IdRole = Qt::UserRole + 1, VersionRole, PlayedRole, LastLaunchRole, GroupRole, RunningRole };

class InstanceCardDelegate : public QStyledItemDelegate {
   public:
    InstanceCardDelegate(const LobbyStyle& style, QObject* parent) : QStyledItemDelegate(parent), m_style(style) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return { 236, 86 }; }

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
};
}  // namespace

InstancePickerDialog::InstancePickerDialog(const LobbyStyle& style, QWidget* parent) : QDialog(parent), m_style(style)
{
    setWindowTitle(tr("Choose an instance"));
    setModal(true);
    resize(900, 620);
    LobbyUtils::applyStyle(this, style);
    // the dialog itself is the "panel": give it a solid version of the panel colour
    QColor bg = style.dark ? QColor(20, 18, 30) : QColor(246, 246, 250);
    setStyleSheet(styleSheet() + QString("\n#lobbyRoot { background: %1; }").arg(bg.name()));

    auto root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 18);
    root->setSpacing(12);

    m_title = LobbyUtils::label(tr("What do you want to play?"), "title", this);
    m_subtitle = LobbyUtils::label(tr("Pick an instance to launch."), "muted", this);
    root->addWidget(m_title);
    root->addWidget(m_subtitle);

    auto filters = new QHBoxLayout();
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search instances…"));
    m_search->setClearButtonEnabled(true);
    m_group = new QComboBox(this);
    m_sort = new QComboBox(this);
    m_sort->addItem(tr("Recently played"), "recent");
    m_sort->addItem(tr("Name"), "name");
    m_sort->addItem(tr("Most played"), "played");
    filters->addWidget(m_search, 1);
    filters->addWidget(m_group);
    filters->addWidget(m_sort);
    root->addLayout(filters);

    m_list = new QListWidget(this);
    m_list->setViewMode(QListView::IconMode);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setUniformItemSizes(true);
    m_list->setSpacing(2);
    m_list->setGridSize(QSize(240, 90));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setMouseTracking(true);
    m_list->setItemDelegate(new InstanceCardDelegate(style, m_list));
    m_list->setFrameShape(QFrame::NoFrame);
    root->addWidget(m_list, 1);

    auto bottom = new QHBoxLayout();
    m_serverLabel = LobbyUtils::label(tr("Join server:"), "muted", this);
    m_server = new QComboBox(this);
    m_server->setEditable(true);
    m_server->setMinimumWidth(260);
    m_server->setInsertPolicy(QComboBox::NoInsert);
    m_server->addItem(tr("No server (main menu)"), QString());
    for (const auto& s : LobbyUtils::featuredServers())
        m_server->addItem(s.name == s.address ? s.address : QString("%1 — %2").arg(s.name, s.address), s.address);
    for (const auto& s : LobbyUtils::recentServers()) {
        if (m_server->findData(s.address) < 0)
            m_server->addItem(s.address, s.address);
    }
    m_server->lineEdit()->setPlaceholderText(tr("server address (optional)"));
    m_party = new QCheckBox(this);
    m_party->setVisible(false);
    bottom->addWidget(m_serverLabel);
    bottom->addWidget(m_server);
    bottom->addSpacing(12);
    bottom->addWidget(m_party);
    bottom->addStretch(1);
    auto cancel = LobbyUtils::button(tr("Cancel"), this);
    m_launch = LobbyUtils::button(tr("▶  Launch"), this, "lobbyAccent");
    m_launch->setDefault(true);
    bottom->addWidget(cancel);
    bottom->addWidget(m_launch);
    root->addLayout(bottom);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_launch, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) { accept(); });
    connect(m_list, &QListWidget::currentItemChanged, this, &InstancePickerDialog::updateLaunchButton);
    connect(m_search, &QLineEdit::textChanged, this, &InstancePickerDialog::applyFilter);
    connect(m_group, &QComboBox::currentIndexChanged, this, &InstancePickerDialog::applyFilter);
    connect(m_sort, &QComboBox::currentIndexChanged, this, [this] {
        const auto id = choice().instanceId;
        populate();
        setSelectedInstance(id);
    });

    populate();
    if (m_list->count() > 0)
        m_list->setCurrentRow(0);
    updateLaunchButton();
    m_search->setFocus();
}

void InstancePickerDialog::populate()
{
    m_list->clear();
    const auto previousGroup = m_group->currentData().toString();
    m_group->blockSignals(true);
    m_group->clear();
    m_group->addItem(tr("All groups"), QString());

    struct Entry {
        BaseInstance* inst;
        QString group;
    };
    QList<Entry> entries;
    QStringList groups;
    auto instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        auto inst = instances->at(i);
        if (!inst)
            continue;
        const auto group = instances->getInstanceGroup(inst->id());
        entries.append({ inst, group });
        if (!group.isEmpty() && !groups.contains(group))
            groups.append(group);
    }
    groups.sort(Qt::CaseInsensitive);
    for (const auto& g : groups)
        m_group->addItem(g, g);
    m_group->setCurrentIndex(qMax(0, m_group->findData(previousGroup)));
    m_group->blockSignals(false);

    const auto sort = m_sort->currentData().toString();
    std::sort(entries.begin(), entries.end(), [&sort](const Entry& a, const Entry& b) {
        if (sort == "name")
            return a.inst->name().compare(b.inst->name(), Qt::CaseInsensitive) < 0;
        if (sort == "played")
            return a.inst->totalTimePlayed() > b.inst->totalTimePlayed();
        return a.inst->lastLaunch() > b.inst->lastLaunch();
    });

    for (const auto& e : entries) {
        auto item = new QListWidgetItem(m_list);
        const auto info = PartyInstanceInfo::fromInstance(e.inst);
        item->setText(e.inst->name());
        item->setIcon(APPLICATION->icons()->getIcon(e.inst->iconKey()));
        item->setData(IdRole, e.inst->id());
        item->setData(GroupRole, e.group);
        item->setData(VersionRole, info.versionLine().isEmpty() ? e.inst->typeName() : info.versionLine());
        QString played = LobbyUtils::relativeTime(e.inst->lastLaunch());
        if (e.inst->totalTimePlayed() > 0)
            played += " · " + Time::prettifyDuration(e.inst->totalTimePlayed(), true);
        item->setData(PlayedRole, played);
        item->setData(RunningRole, e.inst->isRunning());
        item->setToolTip(QString("%1\n%2").arg(e.inst->name(), info.versionLine()));
    }
    applyFilter();
}

void InstancePickerDialog::applyFilter()
{
    const auto text = m_search->text().trimmed();
    const auto group = m_group->currentData().toString();
    QListWidgetItem* firstVisible = nullptr;
    for (int i = 0; i < m_list->count(); i++) {
        auto item = m_list->item(i);
        bool visible = text.isEmpty() || item->text().contains(text, Qt::CaseInsensitive) ||
                       item->data(VersionRole).toString().contains(text, Qt::CaseInsensitive);
        if (!group.isEmpty() && item->data(GroupRole).toString() != group)
            visible = false;
        item->setHidden(!visible);
        if (visible && !firstVisible)
            firstVisible = item;
    }
    if (m_list->currentItem() && m_list->currentItem()->isHidden())
        m_list->setCurrentItem(firstVisible);
    else if (!m_list->currentItem() && firstVisible)
        m_list->setCurrentItem(firstVisible);
    updateLaunchButton();
}

void InstancePickerDialog::updateLaunchButton()
{
    auto item = m_list->currentItem();
    m_launch->setEnabled(item && !item->isHidden());
}

void InstancePickerDialog::setHeading(const QString& title, const QString& subtitle)
{
    m_title->setText(title);
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
}

void InstancePickerDialog::setSelectedInstance(const QString& instanceId)
{
    if (instanceId.isEmpty())
        return;
    for (int i = 0; i < m_list->count(); i++) {
        auto item = m_list->item(i);
        if (item->data(IdRole).toString() == instanceId) {
            m_list->setCurrentItem(item);
            m_list->scrollToItem(item);
            break;
        }
    }
    updateLaunchButton();
}

void InstancePickerDialog::setServer(const QString& server)
{
    const int idx = m_server->findData(server);
    if (idx >= 0)
        m_server->setCurrentIndex(idx);
    else
        m_server->setEditText(server);
}

void InstancePickerDialog::setServerChoiceVisible(bool visible)
{
    m_server->setVisible(visible);
    m_serverLabel->setVisible(visible);
}

void InstancePickerDialog::setPartyOption(bool visible, bool checked, int members)
{
    m_party->setVisible(visible);
    m_party->setChecked(checked);
    m_party->setText(tr("Bring my party along (%n other player(s))", "", members));
}

void InstancePickerDialog::setLaunchText(const QString& text)
{
    m_launch->setText(text);
}

InstancePickerDialog::Choice InstancePickerDialog::choice() const
{
    Choice c;
    if (auto item = m_list->currentItem())
        c.instanceId = item->data(IdRole).toString();
    if (!m_server->isHidden()) {
        // an item may be picked from the list (data = address) or typed in
        const auto typed = m_server->currentText().trimmed();
        const int idx = m_server->currentIndex();
        if (idx >= 0 && m_server->itemText(idx) == m_server->currentText())
            c.server = m_server->itemData(idx).toString();
        else
            c.server = typed;
    }
    c.withParty = !m_party->isHidden() && m_party->isChecked();
    return c;
}
