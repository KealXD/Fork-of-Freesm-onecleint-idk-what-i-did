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

#include "LobbySidebar.h"

#include <QAction>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QMenu>
#include <QScrollArea>
#include <QToolButton>
#include <QStyle>
#include <QVBoxLayout>

LobbySidebar::LobbySidebar(QWidget* parent) : QFrame(parent)
{
    setObjectName("lobbySidebar");
    setProperty("lobbyCard", true);
    setAttribute(Qt::WA_StyledBackground, true);

    auto outer = new QVBoxLayout(this);
    outer->setContentsMargins(8, 8, 8, 8);
    outer->setSpacing(4);

    auto head = new QHBoxLayout();
    head->setContentsMargins(0, 0, 0, 0);
    m_toggle = new QToolButton(this);
    m_toggle->setText(QStringLiteral("☰"));
    m_toggle->setToolTip(tr("Collapse or expand the menu"));
    m_toggle->setCursor(Qt::PointingHandCursor);
    m_toggle->setAutoRaise(true);
    m_title = new QLabel(tr("MENU"), this);
    m_title->setProperty("lobbyRole", "section");
    head->addWidget(m_toggle);
    head->addWidget(m_title, 1);
    outer->addLayout(head);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto content = new QWidget(m_scroll);
    content->setAttribute(Qt::WA_TranslucentBackground);
    content->setAutoFillBackground(false);
    m_list = new QVBoxLayout(content);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(1);
    m_list->addStretch(1);
    m_scroll->setWidget(content);
    m_scroll->viewport()->setAutoFillBackground(false);
    outer->addWidget(m_scroll, 1);

    connect(m_toggle, &QToolButton::clicked, this, [this] {
        setCompact(!m_compact);
        emit compactToggled(m_compact);
    });
    applyMode();
}

LobbySidebar::Section* LobbySidebar::section(const QString& id)
{
    for (auto& s : m_sections) {
        if (s.id == id)
            return &s;
    }
    return nullptr;
}

void LobbySidebar::addSection(const QString& id, const QString& title)
{
    Section s;
    s.id = id;
    s.separator = new QFrame(this);
    s.separator->setFixedHeight(10);
    s.header = new QLabel(title.toUpper(), this);
    s.header->setProperty("lobbyRole", "section");
    s.header->setContentsMargins(10, 2, 0, 2);
    // keep the trailing stretch last
    m_list->insertWidget(m_list->count() - 1, s.separator);
    m_list->insertWidget(m_list->count() - 1, s.header);
    m_sections.append(s);
    applyMode();
}

QToolButton* LobbySidebar::addAction(const QString& sectionId, QAction* action)
{
    auto s = section(sectionId);
    if (!s || !action)
        return nullptr;
    if (action->icon().isNull()) {
        // icon-less actions would centre their text; show them through a proxy action with an icon
        static const QHash<QString, QString> fallback = {
            { "actionChangeInstIcon", "appearance" }, { "actionUndoTrashInstance", "refresh" },
            { "actionClearMetadata", "refresh" },     { "actionCAT", "appearance" },
            { "actionChangeTheme", "appearance" },    { "actionViewLog", "log" },
            { "actionAddToPATH", "launch" },
        };
        auto proxy = new QAction(QIcon::fromTheme(fallback.value(action->objectName(), "tag")), action->text(), this);
        proxy->setObjectName(action->objectName());
        proxy->setCheckable(action->isCheckable());
        proxy->setMenu(action->menu());
        auto sync = [proxy, action] {
            proxy->setText(action->text());
            proxy->setToolTip(action->toolTip());
            proxy->setEnabled(action->isEnabled());
            proxy->setVisible(action->isVisible());
            proxy->setChecked(action->isChecked());
        };
        sync();
        connect(action, &QAction::changed, proxy, sync);
        connect(action, &QAction::toggled, proxy, &QAction::setChecked);
        connect(proxy, &QAction::triggered, action, [action] {
            if (!action->menu())
                action->trigger();
        });
        action = proxy;
    }
    auto button = new QToolButton(this);
    button->setDefaultAction(action);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setIconSize(QSize(18, 18));
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    button->setCursor(Qt::PointingHandCursor);
    button->setAutoRaise(true);
    if (action->menu())
        button->setPopupMode(QToolButton::InstantPopup);
    // insert after the last widget of this section
    int index = m_list->indexOf(s->header);
    if (!s->buttons.isEmpty())
        index = m_list->indexOf(s->buttons.last());
    m_list->insertWidget(index + 1, button);
    s->buttons.append(button);
    // keep the visibility in sync with the action (e.g. Discord link not configured)
    button->setVisible(action->isVisible() && !m_hidden.contains(sectionId));
    connect(action, &QAction::changed, button, [this, button, action, sectionId] {
        button->setVisible(action->isVisible() && !m_hidden.contains(sectionId));
        if (m_compact)
            button->setText(QString());
    });
    applyMode();
    return button;
}

void LobbySidebar::setCompact(bool compact)
{
    m_compact = compact;
    applyMode();
}

void LobbySidebar::setHiddenSections(const QStringList& ids)
{
    m_hidden = ids;
    applyMode();
}

void LobbySidebar::applyMode()
{
    m_title->setVisible(!m_compact);
    // collapsed: icon-only buttons need room for the icon plus its padding; the scrollbar would eat that room
    setFixedWidth(m_compact ? 64 : 228);
    m_scroll->setVerticalScrollBarPolicy(m_compact ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    bool first = true;
    for (auto& s : m_sections) {
        const bool hidden = m_hidden.contains(s.id);
        s.header->setVisible(!hidden && !m_compact);
        s.separator->setVisible(!hidden && !first);
        for (auto b : s.buttons) {
            auto action = b->defaultAction();
            b->setVisible(!hidden && action && action->isVisible());
            b->setToolButtonStyle(m_compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
            if (b->property("lobbyCompact").toBool() != m_compact) {
                b->setProperty("lobbyCompact", m_compact);
                b->style()->unpolish(b);
                b->style()->polish(b);
            }
            if (action) {
                // setDefaultAction copies the text; compact mode only shows icons + tooltips
                b->setText(m_compact ? QString() : action->text());
                b->setToolTip(action->toolTip().isEmpty() ? action->text() : action->toolTip());
            }
        }
        if (!hidden)
            first = false;
    }
}
