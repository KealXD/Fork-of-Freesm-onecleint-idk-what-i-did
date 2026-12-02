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

#include "LobbyToasts.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include "ui/lobby/LobbyUtils.h"

LobbyToasts::LobbyToasts(QWidget* parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(8);
    parent->installEventFilter(this);
    hide();
}

bool LobbyToasts::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize)
        reposition();
    return QWidget::eventFilter(watched, event);
}

void LobbyToasts::reposition()
{
    if (m_layout->count() == 0) {
        hide();
        return;
    }
    adjustSize();
    const int w = 330;
    resize(w, sizeHint().height());
    move(qMax(8, parentWidget()->width() - w - 24 - m_rightInset), 64);
    show();
    raise();
}

void LobbyToasts::setRightInset(int inset)
{
    m_rightInset = qMax(0, inset);
    reposition();
}

void LobbyToasts::dismissIf(const std::function<bool(const QString& key)>& predicate)
{
    for (int i = 0; i < m_layout->count(); i++) {
        auto w = m_layout->itemAt(i)->widget();
        if (!w)
            continue;
        const auto key = w->property("toastKey").toString();
        if (!key.isEmpty() && predicate(key))
            w->deleteLater();
    }
}

void LobbyToasts::showToast(const QString& text, const QList<Action>& actions, const QPixmap& icon, const QString& key, int timeoutMs)
{
    if (!key.isEmpty())
        dismissIf([&key](const QString& k) { return k == key; });
    auto toast = LobbyUtils::card(this);
    toast->setProperty("toastKey", key);
    toast->setFixedWidth(330);
    auto h = new QHBoxLayout(toast);
    h->setContentsMargins(12, 10, 10, 10);
    h->setSpacing(10);
    if (!icon.isNull()) {
        auto iconLabel = new QLabel(toast);
        iconLabel->setPixmap(icon);
        iconLabel->setAlignment(Qt::AlignTop);
        h->addWidget(iconLabel);
    }
    auto v = new QVBoxLayout();
    v->setSpacing(6);
    auto label = new QLabel(text, toast);
    label->setWordWrap(true);
    v->addWidget(label);
    if (!actions.isEmpty()) {
        auto row = new QHBoxLayout();
        row->addStretch(1);
        bool first = true;
        for (const auto& action : actions) {
            auto b = LobbyUtils::button(action.first, toast, first ? "lobbyAccent" : nullptr);
            b->setStyleSheet("padding: 3px 10px;");
            auto fn = action.second;
            QPointer<QFrame> guard(toast);
            connect(b, &QPushButton::clicked, this, [this, fn, guard] {
                if (fn)
                    fn();
                if (guard)
                    guard->deleteLater();
                QTimer::singleShot(0, this, &LobbyToasts::reposition);
            });
            row->addWidget(b);
            first = false;
        }
        v->addLayout(row);
    }
    h->addLayout(v, 1);
    auto close = new QPushButton(QStringLiteral("✕"), toast);
    close->setProperty("lobbyFlat", true);
    close->setCursor(Qt::PointingHandCursor);
    close->setStyleSheet("padding: 0px 4px;");
    h->addWidget(close, 0, Qt::AlignTop);
    connect(close, &QPushButton::clicked, toast, &QObject::deleteLater);
    connect(toast, &QObject::destroyed, this, [this] { QTimer::singleShot(0, this, &LobbyToasts::reposition); });

    m_layout->addWidget(toast);
    // never pile up endlessly
    while (m_layout->count() > 4) {
        auto item = m_layout->takeAt(0);
        if (item->widget())
            item->widget()->deleteLater();
        delete item;
    }
    QTimer::singleShot(timeoutMs + (actions.isEmpty() ? 0 : 10000), toast, &QObject::deleteLater);
    reposition();
}
