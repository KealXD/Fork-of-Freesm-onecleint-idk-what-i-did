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

#include "PartyPanel.h"

#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QToolButton>
#include <QVBoxLayout>

#include "party/PartyClient.h"
#include "party/PlayerSkins.h"
#include "ui/lobby/LobbyUtils.h"

namespace {
QScrollArea* scrollFor(QWidget* content, QWidget* parent)
{
    auto scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    content->setAttribute(Qt::WA_TranslucentBackground);
    scroll->setWidget(content);
    scroll->viewport()->setAutoFillBackground(false);
    return scroll;
}

QPushButton* smallButton(const QString& text, QWidget* parent, const char* property = nullptr)
{
    auto b = LobbyUtils::button(text, parent, property);
    b->setStyleSheet("padding: 3px 9px;");
    return b;
}
}  // namespace

PartyPanel::PartyPanel(PartyClient* client, QWidget* parent) : QFrame(parent), m_client(client)
{
    setObjectName("lobbyPartyPanel");
    setProperty("lobbyCard", true);
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedWidth(312);

    auto root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(10);

    // ---- header: connection status
    {
        auto head = new QHBoxLayout();
        auto title = LobbyUtils::label(tr("SOCIAL"), "section", this);
        m_statusDot = new QLabel(this);
        m_statusDot->setFixedSize(10, 10);
        m_statusText = LobbyUtils::label(QString(), "muted", this);
        m_statusText->setWordWrap(false);
        m_statusText->setMinimumWidth(0);
        m_statusText->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_reconnect = smallButton(QStringLiteral("↻"), this, "lobbyFlat");
        m_reconnect->setToolTip(tr("Reconnect to the party server"));
        m_settings = smallButton(QString(), this, "lobbyFlat");
        m_settings->setIcon(QIcon::fromTheme("settings"));
        m_settings->setToolTip(tr("Party settings"));
        head->addWidget(title);
        head->addSpacing(6);
        head->addWidget(m_statusDot);
        head->addWidget(m_statusText, 1);
        head->addWidget(m_reconnect);
        head->addWidget(m_settings);
        root->addLayout(head);
        connect(m_reconnect, &QPushButton::clicked, m_client, &PartyClient::connectToServer);
        connect(m_settings, &QPushButton::clicked, this, &PartyPanel::openSettingsRequested);
    }

    // ---- shown when no party server is configured / reachable
    {
        m_setupBox = new QFrame(this);
        auto l = new QVBoxLayout(m_setupBox);
        l->setContentsMargins(0, 0, 0, 0);
        m_setupText = LobbyUtils::label(QString(), "muted", m_setupBox);
        m_setupText->setWordWrap(true);
        auto setup = LobbyUtils::button(tr("Set up party server…"), m_setupBox, "lobbyAccent");
        l->addWidget(m_setupText);
        l->addWidget(setup);
        root->addWidget(m_setupBox);
        connect(setup, &QPushButton::clicked, this, &PartyPanel::openSettingsRequested);
    }

    // ---- party box
    {
        m_partyBox = new QFrame(this);
        auto l = new QVBoxLayout(m_partyBox);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(6);
        auto titleRow = new QHBoxLayout();
        m_partyTitle = LobbyUtils::label(tr("Party"), "subtitle", m_partyBox);
        m_codeButton = smallButton(QString(), m_partyBox);
        m_codeButton->setToolTip(tr("Party code — click to copy. Friends can join with it."));
        m_openToggle = smallButton(QString(), m_partyBox);
        m_openToggle->setCheckable(true);
        titleRow->addWidget(m_partyTitle, 1);
        titleRow->addWidget(m_codeButton);
        titleRow->addWidget(m_openToggle);
        l->addLayout(titleRow);

        m_targetLabel = LobbyUtils::label(QString(), "muted", m_partyBox);
        m_targetLabel->setWordWrap(true);
        l->addWidget(m_targetLabel);

        m_invites = new QVBoxLayout();
        m_invites->setSpacing(4);
        l->addLayout(m_invites);

        m_members = new QVBoxLayout();
        m_members->setSpacing(2);
        l->addLayout(m_members);

        m_noPartyButtons = new QWidget(m_partyBox);
        auto np = new QHBoxLayout(m_noPartyButtons);
        np->setContentsMargins(0, 0, 0, 0);
        auto create = LobbyUtils::button(tr("Create party"), m_noPartyButtons, "lobbyAccent");
        auto joinCode = LobbyUtils::button(tr("Join with code"), m_noPartyButtons);
        np->addWidget(create, 1);
        np->addWidget(joinCode, 1);
        l->addWidget(m_noPartyButtons);

        m_partyButtons = new QWidget(m_partyBox);
        auto pb = new QHBoxLayout(m_partyButtons);
        pb->setContentsMargins(0, 0, 0, 0);
        auto invite = LobbyUtils::button(tr("Invite…"), m_partyButtons, "lobbyAccent");
        m_readyButton = LobbyUtils::button(tr("Ready"), m_partyButtons);
        m_readyButton->setCheckable(true);
        auto leave = LobbyUtils::button(tr("Leave"), m_partyButtons);
        pb->addWidget(invite, 1);
        pb->addWidget(m_readyButton);
        pb->addWidget(leave);
        l->addWidget(m_partyButtons);
        root->addWidget(m_partyBox);

        connect(create, &QPushButton::clicked, m_client, &PartyClient::createParty);
        connect(joinCode, &QPushButton::clicked, this, &PartyPanel::askJoinCode);
        connect(invite, &QPushButton::clicked, this, &PartyPanel::showInviteMenu);
        connect(leave, &QPushButton::clicked, m_client, &PartyClient::leaveParty);
        connect(m_readyButton, &QPushButton::clicked, m_client, &PartyClient::setReady);
        connect(m_codeButton, &QPushButton::clicked, this, [this] {
            QApplication::clipboard()->setText(m_client->party().code);
            emit toastRequested(tr("Party code %1 copied.").arg(m_client->party().code));
        });
        connect(m_openToggle, &QPushButton::clicked, m_client, &PartyClient::setPartyOpen);
    }

    // ---- tabs: friends / chat / requests
    {
        auto tabRow = new QHBoxLayout();
        tabRow->setSpacing(4);
        auto group = new QButtonGroup(this);
        const QString names[3] = { tr("Friends"), tr("Chat"), tr("Requests") };
        for (int i = 0; i < 3; i++) {
            m_tabButtons[i] = LobbyUtils::button(names[i], this, "lobbyNav");
            m_tabButtons[i]->setCheckable(true);
            group->addButton(m_tabButtons[i], i);
            tabRow->addWidget(m_tabButtons[i]);
        }
        tabRow->addStretch(1);
        root->addLayout(tabRow);
        connect(group, &QButtonGroup::idClicked, this, &PartyPanel::showTab);

        m_tabs = new QStackedWidget(this);
        root->addWidget(m_tabs, 1);

        // friends
        auto friendsPage = new QWidget(m_tabs);
        auto fl = new QVBoxLayout(friendsPage);
        fl->setContentsMargins(0, 0, 0, 0);
        auto addRow = new QHBoxLayout();
        m_addFriend = new QLineEdit(friendsPage);
        m_addFriend->setPlaceholderText(tr("Add friend by username"));
        auto add = smallButton(tr("Add"), friendsPage, "lobbyAccent");
        addRow->addWidget(m_addFriend, 1);
        addRow->addWidget(add);
        fl->addLayout(addRow);
        auto friendsContent = new QWidget();
        m_friends = new QVBoxLayout(friendsContent);
        m_friends->setContentsMargins(0, 0, 4, 0);
        m_friends->setSpacing(2);
        m_friends->addStretch(1);
        m_friendsEmpty = LobbyUtils::label(
            tr("No friends yet. Add someone by their username — they need to use a launcher connected to the same party server."), "muted",
            friendsPage);
        m_friendsEmpty->setWordWrap(true);
        fl->addWidget(m_friendsEmpty);
        fl->addWidget(scrollFor(friendsContent, friendsPage), 1);
        m_tabs->addWidget(friendsPage);
        auto addFriend = [this] {
            const auto name = m_addFriend->text().trimmed();
            if (name.isEmpty())
                return;
            m_client->addFriend(name);
            m_addFriend->clear();
        };
        connect(add, &QPushButton::clicked, this, addFriend);
        connect(m_addFriend, &QLineEdit::returnPressed, this, addFriend);

        // chat
        auto chatPage = new QWidget(m_tabs);
        auto cl = new QVBoxLayout(chatPage);
        cl->setContentsMargins(0, 0, 0, 0);
        m_chat = new QTextBrowser(chatPage);
        m_chat->setOpenExternalLinks(false);
        m_chat->setOpenLinks(false);
        m_chat->viewport()->setAutoFillBackground(false);
        m_chatInput = new QLineEdit(chatPage);
        m_chatInput->setMaxLength(500);
        cl->addWidget(m_chat, 1);
        cl->addWidget(m_chatInput);
        m_tabs->addWidget(chatPage);
        connect(m_chatInput, &QLineEdit::returnPressed, this, [this] {
            m_client->sendChat(m_chatInput->text());
            m_chatInput->clear();
        });

        // requests
        auto requestsContent = new QWidget();
        m_requests = new QVBoxLayout(requestsContent);
        m_requests->setContentsMargins(0, 0, 4, 0);
        m_requests->setSpacing(2);
        m_requests->addStretch(1);
        m_tabs->addWidget(scrollFor(requestsContent, m_tabs));
    }

    m_rebuildTimer.setSingleShot(true);
    m_rebuildTimer.setInterval(50);
    connect(&m_rebuildTimer, &QTimer::timeout, this, &PartyPanel::rebuildAll);
    auto schedule = [this] { m_rebuildTimer.start(); };
    connect(m_client, &PartyClient::stateChanged, this, schedule);
    connect(m_client, &PartyClient::meChanged, this, schedule);
    connect(m_client, &PartyClient::friendsChanged, this, schedule);
    connect(m_client, &PartyClient::partyChanged, this, schedule);
    connect(m_client, &PartyClient::invitesChanged, this, schedule);
    connect(m_client, &PartyClient::chatReceived, this, &PartyPanel::appendChat);
    connect(PlayerSkins::instance(), &PlayerSkins::skinReady, this, schedule);

    m_tabButtons[0]->setChecked(true);
    showTab(0);
    rebuildAll();
}

void PartyPanel::setLobbyStyle(const LobbyStyle& style)
{
    m_style = style;
    rebuildAll();
}

void PartyPanel::showTab(int index)
{
    m_tabs->setCurrentIndex(index);
    m_tabButtons[index]->setChecked(true);
    if (index == 1) {
        m_tabButtons[1]->setText(tr("Chat"));
        m_chatInput->setFocus();
    }
}

void PartyPanel::clearLayout(QVBoxLayout* layout)
{
    // keeps a trailing stretch if there is one
    for (int i = layout->count() - 1; i >= 0; i--) {
        auto item = layout->itemAt(i);
        if (item->spacerItem())
            continue;
        layout->takeAt(i);
        if (auto w = item->widget())
            w->deleteLater();
        delete item;
    }
}

void PartyPanel::rebuildAll()
{
    rebuildStatus();
    rebuildParty();
    rebuildFriends();
    rebuildRequests();
}

void PartyPanel::rebuildStatus()
{
    using State = PartyClient::State;
    const auto state = m_client->state();
    QColor dot;
    switch (state) {
        case State::Connected:
            dot = QColor(46, 204, 113);
            break;
        case State::Connecting:
            dot = QColor(241, 196, 15);
            break;
        case State::Error:
            dot = QColor(231, 76, 60);
            break;
        default:
            dot = QColor(140, 140, 150);
    }
    QPixmap pm(10, 10);
    pm.fill(Qt::transparent);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(dot);
        p.drawEllipse(QRectF(1, 1, 8, 8));
    }
    m_statusDot->setPixmap(pm);
    const auto text = m_client->statusText();
    m_statusText->setText(text);
    m_statusText->setToolTip(text + (m_client->serverName().isEmpty() ? QString() : "\n" + m_client->serverName()));
    m_reconnect->setVisible(state == State::Error || state == State::Disconnected);

    const bool connected = state == State::Connected;
    m_setupBox->setVisible(!connected);
    if (state == State::NotConfigured) {
        m_setupText->setText(
            tr("Parties, friends and world sharing need a party server. Host the one that comes with this launcher "
               "(the party-server folder) or ask a friend for theirs, then enter its address in the settings."));
    } else if (state == State::Error) {
        m_setupText->setText(m_client->lastError());
    } else if (state == State::Connecting) {
        m_setupText->setText(tr("Connecting to the party server…"));
    } else {
        m_setupText->setText(tr("You're offline. Press ↻ to connect."));
    }
    m_setupBox->findChild<QPushButton*>()->setVisible(state == State::NotConfigured || state == State::Error);
    m_partyBox->setVisible(connected);
    for (auto b : m_tabButtons)
        b->setEnabled(connected);
    m_tabs->setEnabled(connected);
}

QPixmap PartyPanel::avatar(const PartyPerson& person, int size) const
{
    QPixmap face = PlayerSkins::instance()->face(person.name, person.provider, person.skinUrl, size);
    QPixmap out(size + 4, size + 4);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.drawPixmap(0, 0, face);
    const QColor dot = !person.status.online ? QColor(120, 120, 130) : person.status.isPlaying() ? m_style.accent : QColor(46, 204, 113);
    p.setPen(QPen(m_style.dark ? QColor(20, 18, 30) : QColor(255, 255, 255), 2));
    p.setBrush(dot);
    p.drawEllipse(QRectF(size - 8, size - 8, 11, 11));
    return out;
}

QWidget* PartyPanel::personRow(const PartyPerson& person, bool inPartyList)
{
    auto row = new QFrame();
    row->setProperty("lobbyRow", true);
    row->setAttribute(Qt::WA_StyledBackground, true);
    auto h = new QHBoxLayout(row);
    h->setContentsMargins(4, 3, 4, 3);
    h->setSpacing(8);

    auto face = new QLabel(row);
    face->setPixmap(avatar(person, 30));
    face->setFixedSize(34, 34);
    h->addWidget(face);

    auto texts = new QVBoxLayout();
    texts->setSpacing(0);
    const bool isMe = person.id == m_client->me().id;
    QString name = person.name;
    if (inPartyList && person.leader)
        name = QStringLiteral("♛ ") + name;
    if (isMe)
        name += tr(" (you)");
    if (inPartyList && person.ready && !person.leader)
        name += QStringLiteral("  ✓");
    auto nameLabel = new QLabel(name, row);
    QFont bold = nameLabel->font();
    bold.setBold(true);
    nameLabel->setFont(bold);
    auto statusLabel = LobbyUtils::label(person.status.describe(), "muted", row);
    statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusLabel->setToolTip(person.status.describe() + "\n" + person.providerLabel() + (person.verified ? "" : tr(" (unverified)")));
    texts->addWidget(nameLabel);
    texts->addWidget(statusLabel);
    h->addLayout(texts, 1);

    if (!isMe) {
        if (person.status.canJoinWorld()) {
            auto join = smallButton(tr("Join world"), row, "lobbyAccent");
            connect(join, &QPushButton::clicked, this, [this, person] { emit joinWorldRequested(person); });
            h->addWidget(join);
        } else if (person.status.canJoinServer()) {
            auto join = smallButton(tr("Join"), row, "lobbyAccent");
            join->setToolTip(tr("Launch and join %1").arg(person.status.server));
            connect(join, &QPushButton::clicked, this, [this, person] { emit joinServerRequested(person); });
            h->addWidget(join);
        } else if (!inPartyList && person.status.online && !m_client->party().member(person.id)) {
            auto invite = smallButton(tr("Invite"), row);
            connect(invite, &QPushButton::clicked, this, [this, person] { m_client->inviteById(person.id); });
            h->addWidget(invite);
        }

        auto more = new QToolButton(row);
        more->setProperty("lobbyMore", true);
        more->setText(QStringLiteral("⋯"));
        more->setAutoRaise(true);
        more->setPopupMode(QToolButton::InstantPopup);
        more->setCursor(Qt::PointingHandCursor);
        auto menu = new QMenu(more);
        if (person.status.canJoinServer())
            menu->addAction(tr("Join %1").arg(person.status.server), this, [this, person] { emit joinServerRequested(person); });
        if (person.status.canJoinWorld())
            menu->addAction(tr("Join their world"), this, [this, person] { emit joinWorldRequested(person); });
        if (!m_client->party().member(person.id))
            menu->addAction(tr("Invite to party"), this, [this, person] { m_client->inviteById(person.id); });
        if (inPartyList && m_client->isLeader()) {
            menu->addSeparator();
            menu->addAction(tr("Make party leader"), this, [this, person] { m_client->promoteMember(person.id); });
            menu->addAction(tr("Remove from party"), this, [this, person] { m_client->kickMember(person.id); });
        }
        menu->addSeparator();
        if (m_client->isFriend(person.id)) {
            menu->addAction(tr("Remove friend"), this, [this, person] { m_client->removeFriend(person.id); });
        } else if (!person.name.isEmpty()) {
            menu->addAction(tr("Add friend"), this, [this, person] { m_client->addFriend(person.name); });
        }
        menu->addAction(tr("Copy name"), this, [person] { QApplication::clipboard()->setText(person.name); });
        more->setMenu(menu);
        h->addWidget(more);
    }
    return row;
}

void PartyPanel::rebuildParty()
{
    clearLayout(m_members);
    clearLayout(m_invites);
    const auto& party = m_client->party();
    const bool inParty = party.isValid();

    for (const auto& inv : m_client->invites()) {
        auto row = new QFrame();
        row->setProperty("lobbyCard", true);
        row->setAttribute(Qt::WA_StyledBackground, true);
        auto h = new QHBoxLayout(row);
        h->setContentsMargins(8, 6, 8, 6);
        auto face = new QLabel(row);
        face->setPixmap(PlayerSkins::instance()->face(inv.from.name, inv.from.provider, inv.from.skinUrl, 24));
        auto text = new QLabel(tr("<b>%1</b> invited you").arg(inv.from.name.toHtmlEscaped()), row);
        text->setWordWrap(true);
        auto accept = smallButton(tr("Join"), row, "lobbyAccent");
        auto decline = smallButton(QStringLiteral("✕"), row, "lobbyFlat");
        h->addWidget(face);
        h->addWidget(text, 1);
        h->addWidget(accept);
        h->addWidget(decline);
        const auto id = inv.id;
        connect(accept, &QPushButton::clicked, this, [this, id] { m_client->acceptInvite(id); });
        connect(decline, &QPushButton::clicked, this, [this, id] { m_client->declineInvite(id); });
        m_invites->addWidget(row);
    }

    m_noPartyButtons->setVisible(!inParty);
    m_partyButtons->setVisible(inParty);
    m_codeButton->setVisible(inParty);
    m_openToggle->setVisible(inParty && m_client->isLeader());
    if (!inParty) {
        m_partyTitle->setText(tr("Party"));
        m_targetLabel->setText(m_client->invites().isEmpty()
                                   ? tr("Play together: everyone in a party launches the same game when the leader hits Play.")
                                   : QString());
        m_targetLabel->setVisible(!m_targetLabel->text().isEmpty());
        return;
    }
    m_partyTitle->setText(tr("Party · %1/%2").arg(party.members.size()).arg(party.maxSize));
    m_codeButton->setText(QStringLiteral("# ") + party.code);
    m_openToggle->setChecked(party.open);
    m_openToggle->setText(party.open ? tr("Open") : tr("Invite only"));
    m_openToggle->setToolTip(party.open ? tr("Anyone with the code can join. Click to make it invite only.")
                                        : tr("Only invited players and your friends can join. Click to let anyone with the code in."));
    m_readyButton->setVisible(!m_client->isLeader());
    if (auto me = party.member(m_client->me().id))
        m_readyButton->setChecked(me->ready);

    QString target;
    if (!party.targetInstance.isEmpty())
        target = tr("Leader's pick: %1").arg(party.targetInstance.describe());
    if (!party.targetServer.isEmpty())
        target += (target.isEmpty() ? tr("Server: ") : QStringLiteral(" · ")) + party.targetServer;
    m_targetLabel->setText(target);
    m_targetLabel->setVisible(!target.isEmpty());

    for (const auto& member : party.members)
        m_members->addWidget(personRow(member, true));
}

void PartyPanel::rebuildFriends()
{
    clearLayout(m_friends);
    const auto& friends = m_client->friends();
    int online = 0;
    for (const auto& f : friends) {
        if (f.status.online)
            online++;
        m_friends->insertWidget(m_friends->count() - 1, personRow(f, false));
    }
    m_friendsEmpty->setVisible(friends.isEmpty());
    m_tabButtons[0]->setText(friends.isEmpty() ? tr("Friends") : tr("Friends (%1/%2)").arg(online).arg(friends.size()));
}

void PartyPanel::rebuildRequests()
{
    clearLayout(m_requests);
    const auto& incoming = m_client->incomingRequests();
    const auto& outgoing = m_client->outgoingRequests();
    auto addRow = [this](const PartyPerson& p, bool isIncoming) {
        auto row = new QFrame();
        row->setProperty("lobbyRow", true);
        row->setAttribute(Qt::WA_StyledBackground, true);
        auto h = new QHBoxLayout(row);
        h->setContentsMargins(4, 3, 4, 3);
        auto face = new QLabel(row);
        face->setPixmap(PlayerSkins::instance()->face(p.name, p.provider, p.skinUrl, 28));
        auto texts = new QVBoxLayout();
        texts->setSpacing(0);
        texts->addWidget(new QLabel(p.name, row));
        texts->addWidget(LobbyUtils::label(isIncoming ? tr("wants to be friends") : tr("request sent"), "muted", row));
        h->addWidget(face);
        h->addLayout(texts, 1);
        const auto id = p.id;
        if (isIncoming) {
            auto accept = smallButton(tr("Accept"), row, "lobbyAccent");
            auto decline = smallButton(QStringLiteral("✕"), row, "lobbyFlat");
            connect(accept, &QPushButton::clicked, this, [this, id] { m_client->acceptFriend(id); });
            connect(decline, &QPushButton::clicked, this, [this, id] { m_client->declineFriend(id); });
            h->addWidget(accept);
            h->addWidget(decline);
        } else {
            auto cancel = smallButton(tr("Cancel"), row, "lobbyFlat");
            connect(cancel, &QPushButton::clicked, this, [this, id] { m_client->declineFriend(id); });
            h->addWidget(cancel);
        }
        m_requests->insertWidget(m_requests->count() - 1, row);
    };
    for (const auto& p : incoming)
        addRow(p, true);
    for (const auto& p : outgoing)
        addRow(p, false);
    if (incoming.isEmpty() && outgoing.isEmpty()) {
        auto empty = LobbyUtils::label(tr("No pending friend requests."), "muted", nullptr);
        m_requests->insertWidget(0, empty);
    }
    m_tabButtons[2]->setText(incoming.isEmpty() ? tr("Requests") : tr("Requests (%1)").arg(incoming.size()));
    m_chatInput->setEnabled(m_client->inParty());
    m_chatInput->setPlaceholderText(m_client->inParty() ? tr("Message your party…") : tr("Join a party to chat"));
}

void PartyPanel::appendChat(const PartyChatMessage& message)
{
    const auto time = message.time.toLocalTime().toString("HH:mm");
    const auto accent = m_style.accent.name();
    m_chat->append(
        QString("<span style='color:%1'>%2</span> <b style='color:%3'>%4</b>: %5")
            .arg(m_style.mutedText().name(QColor::HexArgb), time, accent, message.from.name.toHtmlEscaped(), message.text.toHtmlEscaped()));
    m_chat->verticalScrollBar()->setValue(m_chat->verticalScrollBar()->maximum());
    if (m_tabs->currentIndex() != 1)
        m_tabButtons[1]->setText(tr("Chat •"));
}

void PartyPanel::addSystemMessage(const QString& text)
{
    if (!m_client->inParty())
        return;
    m_chat->append(QString("<i style='color:%1'>%2</i>").arg(m_style.mutedText().name(QColor::HexArgb), text.toHtmlEscaped()));
}

void PartyPanel::showInviteMenu()
{
    QMenu menu(this);
    int count = 0;
    for (const auto& f : m_client->friends()) {
        if (!f.status.online || m_client->party().member(f.id))
            continue;
        menu.addAction(QIcon(PlayerSkins::instance()->face(f.name, f.provider, f.skinUrl, 20)), f.name, this,
                       [this, id = f.id] { m_client->inviteById(id); });
        count++;
    }
    if (count == 0) {
        auto none = menu.addAction(tr("No friends online"));
        none->setEnabled(false);
    }
    menu.addSeparator();
    menu.addAction(tr("Invite by username…"), this, [this] {
        bool ok = false;
        const auto name = QInputDialog::getText(this, tr("Invite to party"), tr("Username:"), QLineEdit::Normal, QString(), &ok);
        if (ok && !name.trimmed().isEmpty())
            m_client->inviteByName(name);
    });
    menu.addAction(tr("Copy party code"), this, [this] {
        QApplication::clipboard()->setText(m_client->party().code);
        emit toastRequested(tr("Party code %1 copied.").arg(m_client->party().code));
    });
    menu.exec(QCursor::pos());
}

void PartyPanel::askJoinCode()
{
    bool ok = false;
    const auto code = QInputDialog::getText(this, tr("Join a party"), tr("Party code:"), QLineEdit::Normal, QString(), &ok);
    if (ok && !code.trimmed().isEmpty())
        m_client->joinParty(code);
}
