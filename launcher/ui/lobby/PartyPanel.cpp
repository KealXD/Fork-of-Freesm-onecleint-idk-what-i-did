// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Lobby / party support
 *
 *  Layout and wording of the party tab follow OneClient's lobby panel
 *  (Polyfrost/OneLauncher, packages/oneclient_app/src/components/lobby, GPL-3.0).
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
#include <QDialog>
#include <QDialogButtonBox>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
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
constexpr int kMaxSlots = 3;  // empty "Invite a player" rows shown at most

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

QString expiresIn(const QDateTime& when)
{
    const auto secs = QDateTime::currentDateTimeUtc().secsTo(when.toUTC());
    if (!when.isValid() || secs <= 0)
        return {};
    if (secs < 60)
        return QCoreApplication::translate("PartyPanel", "expires in %1s").arg(secs);
    return QCoreApplication::translate("PartyPanel", "expires in %1m").arg((secs + 59) / 60);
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

    // ---- shown while not connected
    {
        m_setupBox = new QFrame(this);
        auto l = new QVBoxLayout(m_setupBox);
        l->setContentsMargins(0, 0, 0, 0);
        m_setupText = LobbyUtils::label(QString(), "muted", m_setupBox);
        m_setupText->setWordWrap(true);
        m_setupText->setAlignment(Qt::AlignCenter);
        m_setupButton = LobbyUtils::button(tr("Party settings…"), m_setupBox, "lobbyAccent");
        l->addStretch(1);
        l->addWidget(m_setupText);
        l->addSpacing(6);
        l->addWidget(m_setupButton);
        l->addStretch(2);
        root->addWidget(m_setupBox, 1);
        connect(m_setupButton, &QPushButton::clicked, this, &PartyPanel::openSettingsRequested);
    }

    // ---- tabs: party / friends / chat
    {
        m_tabBar = new QWidget(this);
        auto tabRow = new QHBoxLayout(m_tabBar);
        tabRow->setContentsMargins(0, 0, 0, 0);
        tabRow->setSpacing(4);
        auto group = new QButtonGroup(this);
        const QString names[3] = { tr("Party"), tr("Friends"), tr("Chat") };
        for (int i = 0; i < 3; i++) {
            m_tabButtons[i] = LobbyUtils::button(names[i], this, "lobbyNav");
            m_tabButtons[i]->setCheckable(true);
            group->addButton(m_tabButtons[i], i);
            tabRow->addWidget(m_tabButtons[i]);
        }
        tabRow->addStretch(1);
        root->addWidget(m_tabBar);
        connect(group, &QButtonGroup::idClicked, this, &PartyPanel::showTab);

        m_tabs = new QStackedWidget(this);
        root->addWidget(m_tabs, 1);

        // party
        auto partyPage = new QWidget(m_tabs);
        auto pl = new QVBoxLayout(partyPage);
        pl->setContentsMargins(0, 0, 0, 0);
        pl->setSpacing(8);
        auto partyContent = new QWidget();
        m_partyList = new QVBoxLayout(partyContent);
        m_partyList->setContentsMargins(0, 0, 4, 0);
        m_partyList->setSpacing(4);
        m_partyList->addStretch(1);
        pl->addWidget(scrollFor(partyContent, partyPage), 1);

        m_partyFooter = new QWidget(partyPage);
        auto fl = new QVBoxLayout(m_partyFooter);
        fl->setContentsMargins(0, 0, 0, 0);
        fl->setSpacing(6);
        m_inviteHint = LobbyUtils::label(QString(), "muted", m_partyFooter);
        m_inviteHint->setWordWrap(true);
        m_inviteHint->setAlignment(Qt::AlignCenter);
        m_inviteButton = LobbyUtils::button(tr("Invite players"), m_partyFooter, "lobbyAccent");
        auto buttons = new QHBoxLayout();
        buttons->setSpacing(6);
        m_leaveButton = LobbyUtils::button(tr("Leave"), m_partyFooter);
        m_disbandButton = LobbyUtils::button(tr("Disband"), m_partyFooter);
        m_disbandButton->setStyleSheet("color: #ff6b6b;");
        buttons->addWidget(m_leaveButton, 1);
        buttons->addWidget(m_disbandButton, 1);
        fl->addWidget(m_inviteHint);
        fl->addWidget(m_inviteButton);
        fl->addLayout(buttons);
        pl->addWidget(m_partyFooter);
        m_tabs->addWidget(partyPage);

        connect(m_inviteButton, &QPushButton::clicked, this, &PartyPanel::showInviteDialog);
        connect(m_leaveButton, &QPushButton::clicked, this, [this] {
            if (confirm(tr("Leave party?"), leaveBody(), tr("Leave")))
                m_client->leaveParty();
        });
        connect(m_disbandButton, &QPushButton::clicked, this, [this] {
            if (confirm(tr("Disband party?"),
                        tr("All %1 players will be removed and pending invites cancelled.").arg(m_client->party().members.size()),
                        tr("Disband"), true))
                m_client->disbandParty();
        });

        // friends
        auto friendsPage = new QWidget(m_tabs);
        auto frl = new QVBoxLayout(friendsPage);
        frl->setContentsMargins(0, 0, 0, 0);
        auto addRow = new QHBoxLayout();
        m_addFriend = new QLineEdit(friendsPage);
        m_addFriend->setPlaceholderText(tr("Add friend by username"));
        auto add = smallButton(tr("Add"), friendsPage, "lobbyAccent");
        addRow->addWidget(m_addFriend, 1);
        addRow->addWidget(add);
        frl->addLayout(addRow);
        auto friendsContent = new QWidget();
        m_friendList = new QVBoxLayout(friendsContent);
        m_friendList->setContentsMargins(0, 0, 4, 0);
        m_friendList->setSpacing(4);
        m_friendList->addStretch(1);
        frl->addWidget(scrollFor(friendsContent, friendsPage), 1);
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
        m_chat->setPlaceholderText(tr("Only people in your party see these messages."));
        m_chatInput = new QLineEdit(chatPage);
        m_chatInput->setMaxLength(300);
        cl->addWidget(m_chat, 1);
        cl->addWidget(m_chatInput);
        m_tabs->addWidget(chatPage);
        connect(m_chatInput, &QLineEdit::returnPressed, this, [this] {
            m_client->sendChat(m_chatInput->text());
            m_chatInput->clear();
        });

        // private conversation with a friend
        m_convPage = new QWidget(m_tabs);
        auto vl = new QVBoxLayout(m_convPage);
        vl->setContentsMargins(0, 0, 0, 0);
        auto head = new QHBoxLayout();
        auto back = smallButton(QStringLiteral("←"), m_convPage, "lobbyFlat");
        back->setToolTip(tr("Back to friends"));
        m_convFace = new QLabel(m_convPage);
        m_convFace->setFixedSize(30, 30);
        auto nameCol = new QVBoxLayout();
        nameCol->setSpacing(0);
        m_convName = new QLabel(m_convPage);
        QFont bold = m_convName->font();
        bold.setBold(true);
        m_convName->setFont(bold);
        m_convStatus = LobbyUtils::label(QString(), "muted", m_convPage);
        m_convStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        nameCol->addWidget(m_convName);
        nameCol->addWidget(m_convStatus);
        head->addWidget(back);
        head->addWidget(m_convFace);
        head->addLayout(nameCol, 1);
        vl->addLayout(head);
        m_convView = new QTextBrowser(m_convPage);
        m_convView->setOpenExternalLinks(false);
        m_convView->setOpenLinks(false);
        m_convView->viewport()->setAutoFillBackground(false);
        m_convInput = new QLineEdit(m_convPage);
        m_convInput->setMaxLength(500);
        vl->addWidget(m_convView, 1);
        vl->addWidget(m_convInput);
        m_tabs->addWidget(m_convPage);
        connect(back, &QPushButton::clicked, this, [this] { showTab(1); });
        connect(m_convInput, &QLineEdit::returnPressed, this, [this] {
            if (m_convWith.isEmpty())
                return;
            m_client->sendMessage(m_convWith, m_convInput->text());
            m_convInput->clear();
        });
        connect(m_convView, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
            if (url.toString() == "older" && !m_convWith.isEmpty())
                m_client->loadMessages(m_convWith, true);
        });
        connect(m_client, &PartyClient::messagesChanged, this, [this](const QString& friendId) {
            if (friendId != m_convWith)
                return;
            renderConversation();
            if (isReading(friendId))
                m_client->markMessagesRead(friendId);
        });
    }

    m_rebuildTimer.setSingleShot(true);
    m_rebuildTimer.setInterval(50);
    connect(&m_rebuildTimer, &QTimer::timeout, this, &PartyPanel::rebuildAll);
    auto schedule = [this] { m_rebuildTimer.start(); };
    connect(m_client, &PartyClient::stateChanged, this, schedule);
    connect(m_client, &PartyClient::meChanged, this, schedule);
    connect(m_client, &PartyClient::friendsChanged, this, schedule);
    connect(m_client, &PartyClient::friendsChanged, this, [this] {
        refreshTabBadges();
        refreshConversationHeader();
    });
    connect(m_client, &PartyClient::partyChanged, this, schedule);
    connect(m_client, &PartyClient::invitesChanged, this, schedule);
    connect(m_client, &PartyClient::chatReceived, this, &PartyPanel::appendChat);
    connect(PlayerSkins::instance(), &PlayerSkins::skinReady, this, schedule);
    // invite expiry countdowns
    m_clockTimer.setInterval(30000);
    connect(&m_clockTimer, &QTimer::timeout, this, [this] {
        if (!m_client->invites().isEmpty() || !m_client->sentInvites().isEmpty())
            m_rebuildTimer.start();
    });
    m_clockTimer.start();

    // coming back to the launcher with a conversation open reads it
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive && isReading(m_convWith))
            m_client->markMessagesRead(m_convWith);
    });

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
    if (index != 3)
        m_convWith.clear();
    m_tabs->setCurrentIndex(index);
    m_tabButtons[index == 3 ? 1 : index]->setChecked(true);  // a conversation belongs to Friends
    if (index == 2) {
        m_tabButtons[2]->setText(tr("Chat"));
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
    // the full reason is shown in the panel body; keep the header short
    const auto text = state == State::Error ? tr("Not connected") : m_client->statusText();
    m_statusText->setText(text);
    m_statusText->setToolTip(text + (m_client->serverName().isEmpty() ? QString() : "\n" + m_client->serverName()));
    m_reconnect->setVisible(state == State::Error || state == State::Disconnected);

    const bool connected = state == State::Connected;
    m_setupBox->setVisible(!connected);
    if (state == State::NotConfigured) {
        m_setupText->setText(tr("This build has no party server set. Enter one in the party settings."));
    } else if (state == State::Error) {
        m_setupText->setText(m_client->lastError());
    } else if (state == State::Connecting) {
        m_setupText->setText(tr("Connecting to the party server…"));
    } else {
        m_setupText->setText(tr("You're offline. Press ↻ to connect."));
    }
    m_setupButton->setVisible(state == State::NotConfigured || state == State::Error);
    for (auto b : m_tabButtons)
        b->setEnabled(connected);
    m_tabs->setVisible(connected);
    m_tabBar->setVisible(connected);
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

QWidget* PartyPanel::sectionHeader(const QString& title, const QString& count)
{
    auto w = new QWidget();
    auto h = new QHBoxLayout(w);
    h->setContentsMargins(2, 6, 2, 0);
    h->addWidget(LobbyUtils::label(title, "section", w));
    h->addStretch(1);
    if (!count.isEmpty())
        h->addWidget(LobbyUtils::label(count, "muted", w));
    return w;
}

QWidget* PartyPanel::joinButton(const PartyPerson& person, QWidget* parent)
{
    if (person.id == m_client->me().id)
        return nullptr;
    if (person.status.canJoinWorld()) {
        auto join = smallButton(tr("Join world"), parent, "lobbyAccent");
        join->setToolTip(tr("Join \"%1\"").arg(person.status.worldName));
        connect(join, &QPushButton::clicked, this, [this, person] { emit joinWorldRequested(person); });
        return join;
    }
    if (person.status.canJoinServer()) {
        auto join = smallButton(tr("Join"), parent, "lobbyAccent");
        join->setToolTip(tr("Launch and join %1").arg(person.status.server));
        connect(join, &QPushButton::clicked, this, [this, person] { emit joinServerRequested(person); });
        return join;
    }
    return nullptr;
}

QWidget* PartyPanel::memberRow(const PartyPerson& member)
{
    const auto& party = m_client->party();
    const bool isMe = member.id == m_client->me().id;
    const bool isLeader = member.id == party.leaderId;

    auto row = new QFrame();
    row->setProperty("lobbyRow", true);
    row->setAttribute(Qt::WA_StyledBackground, true);
    auto h = new QHBoxLayout(row);
    h->setContentsMargins(4, 3, 4, 3);
    h->setSpacing(8);

    auto face = new QLabel(row);
    face->setPixmap(avatar(member, 30));
    face->setFixedSize(34, 34);
    h->addWidget(face);

    auto texts = new QVBoxLayout();
    texts->setSpacing(0);
    auto nameRow = new QHBoxLayout();
    nameRow->setSpacing(5);
    auto nameLabel = new QLabel(member.name, row);
    QFont bold = nameLabel->font();
    bold.setBold(true);
    nameLabel->setFont(bold);
    nameRow->addWidget(nameLabel);
    auto tag = [&](const QString& text, const QColor& color) {
        auto t = new QLabel(text, row);
        t->setStyleSheet(QString("color: %1; border: 1px solid %1; border-radius: 4px; padding: 0 4px; font-size: 9px; font-weight: bold;")
                             .arg(color.name()));
        nameRow->addWidget(t);
    };
    if (isLeader)
        tag(tr("LEADER"), QColor(241, 196, 15));
    if (isMe)
        tag(tr("YOU"), m_style.accent);
    nameRow->addStretch(1);
    auto statusLabel = LobbyUtils::label(member.status.describe(), "muted", row);
    statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusLabel->setToolTip(member.status.describe() + "\n" + member.providerLabel() + (member.verified ? "" : tr(" (unverified)")));
    texts->addLayout(nameRow);
    texts->addWidget(statusLabel);
    h->addLayout(texts, 1);

    if (auto join = joinButton(member, row))
        h->addWidget(join);

    if (!isMe) {
        auto more = new QToolButton(row);
        more->setProperty("lobbyMore", true);
        more->setText(QStringLiteral("⋯"));
        more->setToolTip(tr("More"));
        more->setAutoRaise(true);
        more->setPopupMode(QToolButton::InstantPopup);
        more->setCursor(Qt::PointingHandCursor);
        auto menu = new QMenu(more);
        if (m_client->isLeader()) {
            menu->addAction(tr("Make leader"), this, [this, member] {
                if (confirm(tr("Transfer leadership?"),
                            tr("%1 will become the leader. You'll no longer be able to kick players or change party settings.").arg(member.name),
                            tr("Make leader")))
                    m_client->promoteMember(member.id);
            });
            menu->addAction(tr("Kick from party"), this, [this, member] {
                if (confirm(tr("Kick %1?").arg(member.name),
                            tr("%1 will be removed from the party. They can only rejoin if invited again.").arg(member.name), tr("Kick"), true))
                    m_client->kickMember(member.id);
            });
            menu->addSeparator();
        }
        if (!m_client->isFriend(member.id))
            menu->addAction(tr("Add friend"), this, [this, member] { m_client->addFriend(member.name); });
        menu->addAction(tr("Copy name"), this, [member] { QApplication::clipboard()->setText(member.name); });
        more->setMenu(menu);
        h->addWidget(more);
    }
    if (!member.status.online) {
        auto fade = new QGraphicsOpacityEffect(row);
        fade->setOpacity(0.6);
        row->setGraphicsEffect(fade);
    }
    return row;
}

QWidget* PartyPanel::inviteSlot()
{
    auto slot = new QPushButton(QStringLiteral("＋  ") + tr("Invite a player"));
    slot->setCursor(Qt::PointingHandCursor);
    slot->setMinimumHeight(38);
    // solid, not see-through: an opaque card colour with a plain border
    auto over = [](QColor base, const QColor& top) {
        base.setAlpha(255);
        const qreal a = top.alphaF();
        return QColor::fromRgbF(base.redF() * (1 - a) + top.redF() * a, base.greenF() * (1 - a) + top.greenF() * a,
                                base.blueF() * (1 - a) + top.blueF() * a);
    };
    const QColor fill = over(m_style.panel(), m_style.hover());
    const QColor fillHover = over(fill, m_style.hover());
    const QColor edge = over(fill, m_style.border());
    slot->setStyleSheet(QString("QPushButton { background: %1; border: 1px solid %2; border-radius: 8px; color: %3; text-align: left; "
                                "padding-left: 12px; }"
                                "QPushButton:hover { background: %4; border-color: %5; color: %6; }")
                            .arg(fill.name(), edge.name(), m_style.mutedText().name(), fillHover.name(), m_style.accent.name(),
                                 m_style.text().name()));
    connect(slot, &QPushButton::clicked, this, &PartyPanel::showInviteDialog);
    return slot;
}

QWidget* PartyPanel::simpleRow(const PartyPerson& person, const QString& sub, const QList<QWidget*>& trailing)
{
    auto row = new QFrame();
    row->setProperty("lobbyRow", true);
    row->setAttribute(Qt::WA_StyledBackground, true);
    auto h = new QHBoxLayout(row);
    h->setContentsMargins(4, 3, 4, 3);
    h->setSpacing(8);
    auto face = new QLabel(row);
    face->setPixmap(PlayerSkins::instance()->face(person.name, person.provider, person.skinUrl, 26));
    h->addWidget(face);
    auto texts = new QVBoxLayout();
    texts->setSpacing(0);
    auto name = new QLabel(person.name, row);
    QFont bold = name->font();
    bold.setBold(true);
    name->setFont(bold);
    texts->addWidget(name);
    auto subLabel = LobbyUtils::label(sub, "muted", row);
    subLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    texts->addWidget(subLabel);
    h->addLayout(texts, 1);
    for (auto w : trailing) {
        w->setParent(row);
        h->addWidget(w);
    }
    return row;
}

QString PartyPanel::leaveBody() const
{
    const auto& party = m_client->party();
    if (party.members.size() <= 1)
        return tr("You're the only player, so the party will close.");
    if (m_client->isLeader()) {
        // the server hands leadership to the longest-standing member who is online
        QString next;
        for (const auto& m : party.members) {
            if (m.id != m_client->me().id && (next.isEmpty() || m.status.online)) {
                next = m.name;
                if (m.status.online)
                    break;
            }
        }
        return tr("Leadership will pass to %1.").arg(next);
    }
    return tr("You'll need a new invite from %1 to rejoin.").arg(party.leader() ? party.leader()->name : tr("the leader"));
}

bool PartyPanel::confirm(const QString& title, const QString& body, const QString& action, bool destructive)
{
    // the title also goes in the box itself: not every window manager shows dialog titles
    QMessageBox box(QMessageBox::Question, title, QString("<b>%1</b>").arg(title.toHtmlEscaped()), QMessageBox::NoButton, this);
    box.setInformativeText(body);
    auto ok = box.addButton(action, destructive ? QMessageBox::DestructiveRole : QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == ok;
}

void PartyPanel::acceptInvite(const QString& inviteId)
{
    if (m_client->inParty()) {
        if (!confirm(tr("Leave your party to join?"), leaveBody(), tr("Join")))
            return;
        m_client->acceptInvite(inviteId, true);
        return;
    }
    m_client->acceptInvite(inviteId, false);
}

void PartyPanel::rebuildParty()
{
    clearLayout(m_partyList);
    auto add = [this](QWidget* w) { m_partyList->insertWidget(m_partyList->count() - 1, w); };
    const auto& party = m_client->party();
    const auto meId = m_client->me().id;

    // INVITES: what others sent us, shown first like OneClient
    if (!m_client->invites().isEmpty()) {
        add(sectionHeader(tr("INVITES"), QString::number(m_client->invites().size())));
        for (const auto& inv : m_client->invites()) {
            auto decline = smallButton(tr("Decline"), nullptr, "lobbyFlat");
            auto accept = smallButton(tr("Join"), nullptr, "lobbyAccent");
            const auto id = inv.id;
            connect(accept, &QPushButton::clicked, this, [this, id] { acceptInvite(id); });
            connect(decline, &QPushButton::clicked, this, [this, id] { m_client->declineInvite(id); });
            auto row = simpleRow(inv.sender, tr("Party %1/%2").arg(inv.partySize).arg(inv.maxSize), { decline, accept });
            row->setToolTip(expiresIn(inv.expires));
            add(row);
        }
    }

    if (!party.isValid()) {
        // empty state
        auto card = new QFrame();
        card->setProperty("lobbyCard", true);
        card->setAttribute(Qt::WA_StyledBackground, true);
        auto l = new QVBoxLayout(card);
        l->setContentsMargins(14, 16, 14, 16);
        l->setSpacing(8);
        auto title = LobbyUtils::label(tr("You're not in a party"), "subtitle", card);
        title->setAlignment(Qt::AlignCenter);
        auto body = LobbyUtils::label(tr("Create a party to play with up to 8 friends, or accept an invite from one."), "muted", card);
        body->setWordWrap(true);
        body->setAlignment(Qt::AlignCenter);
        auto create = LobbyUtils::button(tr("Create party"), card, "lobbyAccent");
        connect(create, &QPushButton::clicked, m_client, &PartyClient::createParty);
        l->addWidget(title);
        l->addWidget(body);
        l->addWidget(create);
        add(card);
        m_partyFooter->setVisible(false);
        m_tabButtons[0]->setText(m_client->invites().isEmpty() ? tr("Party") : tr("Party (%1)").arg(m_client->invites().size()));
        m_chatInput->setEnabled(false);
        m_chatInput->setPlaceholderText(tr("Join a party to chat"));
        return;
    }

    // header: "Your party" / "Steve's party", 3/8 players · 2 online
    {
        auto head = new QWidget();
        auto h = new QHBoxLayout(head);
        h->setContentsMargins(2, 0, 2, 0);
        auto texts = new QVBoxLayout();
        texts->setSpacing(0);
        const auto leaderName = party.leader() ? party.leader()->name : QString();
        texts->addWidget(LobbyUtils::label(m_client->isLeader() ? tr("Your party") : tr("%1's party").arg(leaderName), "subtitle", head));
        texts->addWidget(LobbyUtils::label(
            tr("%1/%2 players · %3 online").arg(party.members.size()).arg(party.maxSize).arg(party.onlineCount()), "muted", head));
        h->addLayout(texts, 1);
        if (m_client->isLeader()) {
            auto more = new QToolButton(head);
            more->setProperty("lobbyMore", true);
            more->setText(QStringLiteral("⚙"));
            more->setToolTip(tr("Party settings"));
            more->setAutoRaise(true);
            more->setPopupMode(QToolButton::InstantPopup);
            more->setCursor(Qt::PointingHandCursor);
            auto menu = new QMenu(more);
            auto leaderOnly = menu->addAction(tr("Only I can invite players"));
            leaderOnly->setCheckable(true);
            leaderOnly->setChecked(party.invitePolicy == "leader");
            connect(leaderOnly, &QAction::toggled, m_client, &PartyClient::setLeaderOnlyInvites);
            more->setMenu(menu);
            h->addWidget(more);
        }
        add(head);
    }

    // PLAYERS
    add(sectionHeader(tr("PLAYERS")));
    for (const auto& member : party.members)
        add(memberRow(member));

    const bool canInvite = party.canInvite(meId);
    const int free = party.maxSize - static_cast<int>(party.members.size()) - static_cast<int>(m_client->sentInvites().size());
    if (canInvite) {
        for (int i = 0; i < qMin(free, kMaxSlots); i++)
            add(inviteSlot());
    }

    // PENDING: invites our party sent
    if (!m_client->sentInvites().isEmpty()) {
        add(sectionHeader(tr("PENDING"), QString::number(m_client->sentInvites().size())));
        for (const auto& inv : m_client->sentInvites()) {
            QList<QWidget*> trailing;
            if (inv.sender.id == meId || m_client->isLeader()) {
                auto cancel = smallButton(tr("Cancel"), nullptr, "lobbyFlat");
                const auto id = inv.id;
                connect(cancel, &QPushButton::clicked, this, [this, id] { m_client->cancelInvite(id); });
                trailing.append(cancel);
            }
            QString sub = inv.sender.id == meId ? tr("Invited by you") : tr("Invited by %1").arg(inv.sender.name);
            const auto exp = expiresIn(inv.expires);
            if (!exp.isEmpty())
                sub += " · " + exp;
            add(simpleRow(inv.recipient, sub, trailing));
        }
    }

    // footer
    m_partyFooter->setVisible(true);
    m_inviteButton->setVisible(canInvite);
    m_inviteButton->setEnabled(!party.isFull());
    m_inviteButton->setToolTip(party.isFull() ? tr("The party is full. Kick a player to invite someone else.") : QString());
    m_inviteHint->setVisible(!canInvite);
    m_inviteHint->setText(tr("Only %1 can invite players").arg(party.leader() ? party.leader()->name : tr("the leader")));
    m_disbandButton->setVisible(m_client->isLeader() && party.members.size() > 1);
    m_tabButtons[0]->setText(tr("Party %1/%2").arg(party.members.size()).arg(party.maxSize));
    m_chatInput->setEnabled(true);
    m_chatInput->setPlaceholderText(tr("Message your party…"));
}

QWidget* PartyPanel::friendRow(const PartyPerson& person)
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
    auto nameLabel = new QLabel(person.name, row);
    QFont bold = nameLabel->font();
    bold.setBold(true);
    nameLabel->setFont(bold);
    auto statusLabel = LobbyUtils::label(person.status.describe(), "muted", row);
    statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusLabel->setToolTip(person.status.describe() + "\n" + person.providerLabel());
    texts->addWidget(nameLabel);
    texts->addWidget(statusLabel);
    h->addLayout(texts, 1);

    const auto& party = m_client->party();
    const bool inMyParty = party.member(person.id) != nullptr;
    bool invited = false;
    for (const auto& inv : m_client->sentInvites())
        invited |= inv.recipient.id == person.id;
    const bool canInvite = !inMyParty && !invited && (!party.isValid() || (party.canInvite(m_client->me().id) && !party.isFull()));

    if (auto join = joinButton(person, row)) {
        h->addWidget(join);
    } else if (canInvite && person.status.online) {
        auto invite = smallButton(tr("Invite"), row);
        connect(invite, &QPushButton::clicked, this, [this, id = person.id] { m_client->invite(id); });
        h->addWidget(invite);
    }

    auto message = smallButton(person.unread > 0 ? QStringLiteral("💬 %1").arg(person.unread) : QStringLiteral("💬"), row,
                               person.unread > 0 ? "lobbyAccent" : "lobbyFlat");
    message->setToolTip(person.unread > 0 ? tr("%n unread message(s) from %1", "", person.unread).arg(person.name) : tr("Message %1").arg(person.name));
    connect(message, &QPushButton::clicked, this, [this, id = person.id] { openConversation(id); });
    h->addWidget(message);

    auto more = new QToolButton(row);
    more->setProperty("lobbyMore", true);
    more->setText(QStringLiteral("⋯"));
    more->setToolTip(tr("More"));
    more->setAutoRaise(true);
    more->setPopupMode(QToolButton::InstantPopup);
    more->setCursor(Qt::PointingHandCursor);
    auto menu = new QMenu(more);
    menu->addAction(tr("Send a message"), this, [this, id = person.id] { openConversation(id); });
    if (person.status.canJoinServer())
        menu->addAction(tr("Join %1").arg(person.status.server), this, [this, person] { emit joinServerRequested(person); });
    if (person.status.canJoinWorld())
        menu->addAction(tr("Join their world"), this, [this, person] { emit joinWorldRequested(person); });
    if (canInvite)
        menu->addAction(person.status.online ? tr("Invite to party") : tr("Invite anyway"), this,
                        [this, id = person.id] { m_client->invite(id); });
    menu->addSeparator();
    menu->addAction(tr("Remove friend"), this, [this, person] {
        if (confirm(tr("Remove %1?").arg(person.name), tr("You'll have to send a new friend request to add them again."), tr("Remove"), true))
            m_client->removeFriend(person.id);
    });
    menu->addAction(tr("Copy name"), this, [person] { QApplication::clipboard()->setText(person.name); });
    more->setMenu(menu);
    h->addWidget(more);
    if (!person.status.online) {
        auto fade = new QGraphicsOpacityEffect(row);
        fade->setOpacity(0.6);
        row->setGraphicsEffect(fade);
    }
    return row;
}

void PartyPanel::rebuildFriends()
{
    clearLayout(m_friendList);
    auto add = [this](QWidget* w) { m_friendList->insertWidget(m_friendList->count() - 1, w); };
    const auto& incoming = m_client->incomingRequests();
    const auto& outgoing = m_client->outgoingRequests();
    const auto& friends = m_client->friends();

    if (!incoming.isEmpty() || !outgoing.isEmpty()) {
        add(sectionHeader(tr("REQUESTS"), QString::number(incoming.size() + outgoing.size())));
        for (const auto& p : incoming) {
            auto ignore = smallButton(tr("Ignore"), nullptr, "lobbyFlat");
            auto accept = smallButton(tr("Accept"), nullptr, "lobbyAccent");
            connect(accept, &QPushButton::clicked, this, [this, id = p.id] { m_client->acceptFriend(id); });
            connect(ignore, &QPushButton::clicked, this, [this, id = p.id] { m_client->declineFriend(id); });
            add(simpleRow(p, tr("Wants to be friends"), { ignore, accept }));
        }
        for (const auto& p : outgoing) {
            auto cancel = smallButton(tr("Cancel"), nullptr, "lobbyFlat");
            connect(cancel, &QPushButton::clicked, this, [this, id = p.id] { m_client->declineFriend(id); });
            add(simpleRow(p, tr("Request sent"), { cancel }));
        }
    }

    int online = 0;
    for (const auto& f : friends)
        online += f.status.online ? 1 : 0;
    add(sectionHeader(tr("FRIENDS"), friends.isEmpty() ? QString() : tr("%1 online").arg(online)));
    if (friends.isEmpty()) {
        auto empty = LobbyUtils::label(tr("No friends yet. Add someone by their username — they need to open the BRTHRHD Client once first."),
                                       "muted", nullptr);
        empty->setWordWrap(true);
        add(empty);
    }
    for (const auto& f : friends)
        add(friendRow(f));

    QString label = tr("Friends");
    if (!incoming.isEmpty())
        label = tr("Friends (%1 new)").arg(incoming.size());
    else if (!friends.isEmpty())
        label = tr("Friends %1/%2").arg(online).arg(friends.size());
    m_friendsTabLabel = label;
    refreshTabBadges();
}

void PartyPanel::appendChat(const PartyChatMessage& message)
{
    const auto time = message.time.toLocalTime().toString("HH:mm");
    const auto accent = m_style.accent.name();
    m_chat->append(
        QString("<span style='color:%1'>%2</span> <b style='color:%3'>%4</b>: %5")
            .arg(m_style.mutedText().name(QColor::HexArgb), time, accent, message.from.name.toHtmlEscaped(), message.text.toHtmlEscaped()));
    m_chat->verticalScrollBar()->setValue(m_chat->verticalScrollBar()->maximum());
    if (m_tabs->currentIndex() != 2)
        m_tabButtons[2]->setText(tr("Chat •"));
}

void PartyPanel::openConversation(const QString& friendId)
{
    if (!m_client->findPerson(friendId))
        return;
    const bool fresh = m_convWith != friendId;
    showTab(3);
    m_convWith = friendId;
    m_convInput->clear();
    refreshConversationHeader();
    renderConversation();
    if (fresh)
        m_client->loadMessages(friendId);
    m_client->markMessagesRead(friendId);
    m_convInput->setFocus();
}

bool PartyPanel::isReading(const QString& friendId) const
{
    return !friendId.isEmpty() && m_convWith == friendId && m_tabs->currentIndex() == 3 && isVisible() && window()->isActiveWindow();
}

void PartyPanel::refreshTabBadges()
{
    const int unread = m_client->unreadMessages();
    const QString base = m_friendsTabLabel.isEmpty() ? tr("Friends") : m_friendsTabLabel;
    m_tabButtons[1]->setText(unread > 0 ? tr("%1 • ✉ %2").arg(base).arg(unread) : base);
}

void PartyPanel::refreshConversationHeader()
{
    if (m_convWith.isEmpty())
        return;
    const auto person = m_client->findPerson(m_convWith);
    if (!person) {  // no longer friends
        showTab(1);
        return;
    }
    m_convFace->setPixmap(avatar(*person, 28));
    m_convName->setText(person->name);
    m_convStatus->setText(person->status.describe());
    m_convInput->setPlaceholderText(tr("Message %1").arg(person->name));
}

void PartyPanel::renderConversation()
{
    if (m_convWith.isEmpty())
        return;
    const auto messages = m_client->messagesWith(m_convWith);
    const auto person = m_client->findPerson(m_convWith);
    const QString theirName = person ? person->name : QString();
    const auto muted = m_style.mutedText().name(QColor::HexArgb);
    const auto accent = m_style.accent.name();
    QString html;
    if (m_client->moreMessagesWith(m_convWith))
        html += QString("<p align='center'><a href='older' style='color:%1'>%2</a></p>").arg(accent, tr("Show older messages"));
    if (messages.isEmpty())
        html += QString("<p align='center' style='color:%1'><br>%2</p>")
                    .arg(muted, tr("No messages yet. Say hi! Only %1 can see this conversation.").arg(theirName.toHtmlEscaped()));
    QDate day;
    for (const auto& m : messages) {
        if (m.time.date() != day) {
            day = m.time.date();
            const auto label = day == QDate::currentDate() ? tr("Today") : day == QDate::currentDate().addDays(-1) ? tr("Yesterday") : QLocale().toString(day, QLocale::ShortFormat);
            html += QString("<p align='center' style='color:%1; font-size:small'>%2</p>").arg(muted, label);
        }
        const bool mine = m.from == m_client->me().id;
        const auto text = m.text.toHtmlEscaped().replace("\n", "<br>");
        html += QString("<p align='%1' style='margin:2px 0'><span style='color:%2; font-size:small'>%3%4</span><br>%5</p>")
                    .arg(mine ? "right" : "left", mine ? muted : accent,
                         mine ? tr("You") : theirName.toHtmlEscaped(), " · " + m.time.toString("HH:mm"), text);
    }
    const bool atBottom = m_convView->verticalScrollBar()->value() >= m_convView->verticalScrollBar()->maximum() - 4;
    const int fromBottom = m_convView->verticalScrollBar()->maximum() - m_convView->verticalScrollBar()->value();
    m_convView->setHtml(html);
    // stay at the newest message, or keep the place when older ones were added above
    auto bar = m_convView->verticalScrollBar();
    bar->setValue(atBottom ? bar->maximum() : bar->maximum() - fromBottom);
}

void PartyPanel::addSystemMessage(const QString& text)
{
    if (!m_client->inParty())
        return;
    m_chat->append(QString("<i style='color:%1'>%2</i>").arg(m_style.mutedText().name(QColor::HexArgb), text.toHtmlEscaped()));
}

void PartyPanel::showInviteDialog()
{
    if (!m_client->isConnected())
        return;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Invite players"));
    dlg.resize(380, 460);
    auto l = new QVBoxLayout(&dlg);
    auto search = new QLineEdit(&dlg);
    search->setPlaceholderText(tr("Search friends"));
    search->setClearButtonEnabled(true);
    l->addWidget(search);
    auto content = new QWidget();
    auto list = new QVBoxLayout(content);
    list->setContentsMargins(0, 0, 4, 0);
    list->setSpacing(4);
    list->addStretch(1);
    l->addWidget(scrollFor(content, &dlg), 1);
    auto hint = LobbyUtils::label(QString(), "muted", &dlg);
    hint->setWordWrap(true);
    l->addWidget(hint);
    auto box = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    l->addWidget(box);

    auto fill = [this, list, search, hint] {
        clearLayout(list);
        const auto needle = search->text().trimmed();
        const auto& party = m_client->party();
        int shown = 0;
        for (const auto& f : m_client->friends()) {
            if (!needle.isEmpty() && !f.name.contains(needle, Qt::CaseInsensitive))
                continue;
            bool invited = false;
            for (const auto& inv : m_client->sentInvites())
                invited |= inv.recipient.id == f.id;
            auto button = smallButton(QString(), nullptr);
            if (party.member(f.id)) {
                button->setText(tr("In party"));
                button->setEnabled(false);
            } else if (invited) {
                button->setText(tr("Invited"));
                button->setEnabled(false);
            } else {
                button->setText(f.status.online ? tr("Invite") : tr("Invite anyway"));
                button->setProperty("lobbyAccent", f.status.online);
                button->setEnabled(!party.isFull());
                connect(button, &QPushButton::clicked, this, [this, id = f.id, button] {
                    m_client->invite(id);
                    button->setText(tr("Invited"));
                    button->setEnabled(false);
                });
            }
            list->insertWidget(list->count() - 1, simpleRow(f, f.status.describe(), { button }));
            shown++;
        }
        if (m_client->friends().isEmpty())
            hint->setText(tr("You have no friends yet. Add them in the Friends tab by username."));
        else if (shown == 0)
            hint->setText(tr("No friends match your search."));
        else if (party.isFull())
            hint->setText(tr("The party is full. Kick a player to invite someone else."));
        else
            hint->setText(tr("Invites expire after 10 minutes."));
    };
    connect(search, &QLineEdit::textChanged, &dlg, fill);
    connect(m_client, &PartyClient::friendsChanged, &dlg, fill);
    connect(m_client, &PartyClient::invitesChanged, &dlg, fill);
    connect(m_client, &PartyClient::partyChanged, &dlg, fill);
    fill();
    dlg.exec();
}
