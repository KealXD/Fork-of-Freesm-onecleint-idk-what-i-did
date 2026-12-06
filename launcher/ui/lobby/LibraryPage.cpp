// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The lobby's Library tab
 */

#include "LibraryPage.h"

#include <QAction>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "ui/lobby/InstanceCards.h"
#include "ui/lobby/LobbyUtils.h"

using namespace InstanceCards;

LibraryPage::LibraryPage(QWidget* parent) : QWidget(parent)
{
    auto col = new QVBoxLayout(this);
    col->setContentsMargins(6, 4, 6, 0);
    col->setSpacing(10);

    auto head = new QHBoxLayout();
    auto titles = new QVBoxLayout();
    titles->setSpacing(0);
    titles->addWidget(LobbyUtils::label(tr("Library"), "title", this));
    m_count = LobbyUtils::label(QString(), "muted", this);
    titles->addWidget(m_count);
    head->addLayout(titles, 1);
    m_headerButtons = new QWidget(this);
    auto hb = new QHBoxLayout(m_headerButtons);
    hb->setContentsMargins(0, 0, 0, 0);
    hb->setSpacing(6);
    head->addWidget(m_headerButtons, 0, Qt::AlignBottom);
    col->addLayout(head);

    auto filters = new QHBoxLayout();
    filters->setSpacing(8);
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
    col->addLayout(filters);

    m_list = new QListWidget(this);
    m_list->setViewMode(QListView::IconMode);
    m_list->setFlow(QListView::LeftToRight);
    m_list->setWrapping(true);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setUniformItemSizes(true);
    m_list->setSpacing(2);
    m_list->setMouseTracking(true);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    col->addWidget(m_list, 1);

    m_empty = LobbyUtils::label(tr("No instances yet. Create one with “New instance”."), "muted", this);
    m_empty->setAlignment(Qt::AlignCenter);
    col->addWidget(m_empty, 1);

    auto hint = LobbyUtils::label(tr("Click to select  •  Double-click to play  •  Right-click for options"), "section", this);
    col->addWidget(hint);

    m_refresh.setSingleShot(true);
    m_refresh.setInterval(120);
    connect(&m_refresh, &QTimer::timeout, this, &LibraryPage::populate);
    auto instances = APPLICATION->instances();
    connect(instances, &InstanceList::dataChanged, this, &LibraryPage::scheduleRefresh);
    connect(instances, &InstanceList::rowsInserted, this, &LibraryPage::scheduleRefresh);
    connect(instances, &InstanceList::rowsRemoved, this, &LibraryPage::scheduleRefresh);
    connect(instances, &InstanceList::modelReset, this, &LibraryPage::scheduleRefresh);
    connect(instances, &InstanceList::instancesChanged, this, &LibraryPage::scheduleRefresh);

    connect(m_search, &QLineEdit::textChanged, this, &LibraryPage::applyFilter);
    connect(m_group, &QComboBox::currentIndexChanged, this, &LibraryPage::applyFilter);
    connect(m_sort, &QComboBox::currentIndexChanged, this, &LibraryPage::populate);
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        emit selectInstanceRequested(item->data(IdRole).toString());
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        const auto id = item->data(IdRole).toString();
        emit selectInstanceRequested(id);
        emit launchRequested(id);
    });
    connect(m_list, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto item = m_list->itemAt(pos);
        if (!item)
            return;
        m_list->setCurrentItem(item);
        const auto id = item->data(IdRole).toString();
        emit selectInstanceRequested(id);
        QMenu menu(this);
        menu.setObjectName("lobbyRoot");
        menu.setStyleSheet(m_style.styleSheet());
        auto play = menu.addAction(QIcon::fromTheme("launch"), tr("Play"));
        connect(play, &QAction::triggered, this, [this, id] { emit launchRequested(id); });
        menu.addSeparator();
        for (auto a : m_instanceActions)
            if (a->isVisible())
                menu.addAction(a);
        menu.exec(m_list->viewport()->mapToGlobal(pos));
    });
    populate();
}

void LibraryPage::setLobbyStyle(const LobbyStyle& style)
{
    m_style = style;
    auto old = m_list->itemDelegate();
    m_list->setItemDelegate(InstanceCards::delegate(style, m_list, true));
    if (old && old->parent() == m_list)
        old->deleteLater();
    m_list->viewport()->update();
}

void LibraryPage::setHeaderActions(QAction* add, QAction* import, QAction* browse, QAction* classic)
{
    auto hb = static_cast<QHBoxLayout*>(m_headerButtons->layout());
    auto addButton = [this, hb](QAction* a, const QString& text, const char* prop) {
        if (!a)
            return;
        auto b = LobbyUtils::button(text, m_headerButtons, prop);
        b->setToolTip(a->toolTip());
        connect(b, &QPushButton::clicked, a, &QAction::trigger);
        hb->addWidget(b);
    };
    addButton(classic, tr("Classic view"), "lobbyFlat");
    addButton(browse, tr("Browse modpacks"), nullptr);
    addButton(import, tr("Import"), nullptr);
    addButton(add, tr("+ New instance"), "lobbyAccent");
}

void LibraryPage::setCurrentInstance(const QString& id)
{
    m_current = id;
    for (int i = 0; i < m_list->count(); ++i) {
        auto item = m_list->item(i);
        const bool cur = item->data(IdRole).toString() == id;
        item->setData(CurrentRole, cur);
        if (cur)
            m_list->setCurrentItem(item);
    }
}

void LibraryPage::populate()
{
    const auto previousGroup = m_group->currentData().toString();
    {
        QSignalBlocker b(m_group);
        m_group->clear();
        m_group->addItem(tr("All groups"), QString());
    }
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
    {
        QSignalBlocker b(m_group);
        for (const auto& g : groups)
            m_group->addItem(g, g);
        m_group->setCurrentIndex(qMax(0, m_group->findData(previousGroup)));
    }
    const auto sort = m_sort->currentData().toString();
    std::sort(entries.begin(), entries.end(), [&sort](const Entry& a, const Entry& b) {
        if (sort == "name")
            return a.inst->name().compare(b.inst->name(), Qt::CaseInsensitive) < 0;
        if (sort == "played")
            return a.inst->totalTimePlayed() > b.inst->totalTimePlayed();
        return a.inst->lastLaunch() > b.inst->lastLaunch();
    });

    m_list->clear();
    for (const auto& e : entries)
        InstanceCards::fill(new QListWidgetItem(m_list), e.inst, e.group);
    m_count->setText(tr("%n instance(s)", "", entries.size()));
    m_list->setVisible(!entries.isEmpty());
    m_empty->setVisible(entries.isEmpty());
    setCurrentInstance(m_current);
    applyFilter();
}

void LibraryPage::applyFilter()
{
    const auto text = m_search->text().trimmed();
    const auto group = m_group->currentData().toString();
    for (int i = 0; i < m_list->count(); i++) {
        auto item = m_list->item(i);
        bool visible = text.isEmpty() || item->text().contains(text, Qt::CaseInsensitive) ||
                       item->data(VersionRole).toString().contains(text, Qt::CaseInsensitive);
        if (!group.isEmpty() && item->data(GroupRole).toString() != group)
            visible = false;
        item->setHidden(!visible);
    }
}
