// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Platinum: Skin Studio
 */

#include "SkinStudioDialog.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

#include "Application.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "party/PlayerSkins.h"
#include "settings/SettingsObject.h"
#include "ui/dialogs/skins/SkinManageDialog.h"
#include "ui/lobby/LobbyUtils.h"
#include "ui/lobby/PlayerModelWidget.h"

QString SkinStudioDialog::libraryPath()
{
    return FS::PathCombine(APPLICATION->dataRoot(), "skins");
}

bool SkinStudioDialog::isValidSkin(const QImage& image)
{
    return !image.isNull() && image.width() == 64 && (image.height() == 64 || image.height() == 32);
}

SkinStudioDialog::SkinStudioDialog(const LobbyStyle& style, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Skin Studio"));
    resize(900, 600);
    LobbyUtils::applyStyle(this, style);
    setStyleSheet(styleSheet() + QString("\n#lobbyRoot { background: %1; }").arg(style.platinum ? "#060607" : style.tungsten ? "#0a1430" : "#14121e"));

    auto root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 18);
    root->setSpacing(10);
    root->addWidget(LobbyUtils::label(tr("SKIN STUDIO"), "title", this));
    auto hint = LobbyUtils::label(tr("Your skin library. Drag the model to turn it."), "muted", this);
    root->addWidget(hint);

    auto body = new QHBoxLayout();
    body->setSpacing(16);

    m_list = new QListWidget(this);
    m_list->setViewMode(QListView::IconMode);
    m_list->setIconSize(QSize(64, 64));
    m_list->setGridSize(QSize(104, 104));
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setWordWrap(true);
    body->addWidget(m_list, 3);

    auto right = new QVBoxLayout();
    m_preview = new PlayerModelWidget(this);
    m_preview->setMinimumSize(240, 340);
    m_preview->setAnimated(true);
    right->addWidget(m_preview, 1);
    m_info = LobbyUtils::label(QString(), "muted", this);
    m_info->setAlignment(Qt::AlignHCenter);
    right->addWidget(m_info);
    m_slim = LobbyUtils::button(tr("Slim arms"), this);
    m_slim->setCheckable(true);
    right->addWidget(m_slim);
    body->addLayout(right, 2);
    root->addLayout(body, 1);

    auto buttons = new QHBoxLayout();
    auto importBtn = LobbyUtils::button(tr("Import PNG…"), this);
    auto copyBtn = LobbyUtils::button(tr("Copy a player's skin…"), this);
    auto deleteBtn = LobbyUtils::button(tr("Delete"), this);
    auto folderBtn = LobbyUtils::button(tr("Folder"), this);
    auto lobbyBtn = LobbyUtils::button(tr("Show in lobby"), this, "lobbyAccent");
    auto accountBtn = LobbyUtils::button(tr("Use on my account…"), this, "lobbyAccent");
    auto resetBtn = LobbyUtils::button(tr("Lobby: account skin"), this);
    auto close = LobbyUtils::button(tr("Close"), this);
    for (auto b : { importBtn, copyBtn, deleteBtn, folderBtn })
        buttons->addWidget(b);
    buttons->addStretch(1);
    for (auto b : { resetBtn, lobbyBtn, accountBtn, close })
        buttons->addWidget(b);
    root->addLayout(buttons);

    connect(m_list, &QListWidget::currentItemChanged, this, &SkinStudioDialog::showSelected);
    connect(m_slim, &QPushButton::toggled, this, &SkinStudioDialog::showSelected);
    connect(importBtn, &QPushButton::clicked, this, &SkinStudioDialog::importFile);
    connect(copyBtn, &QPushButton::clicked, this, &SkinStudioDialog::copyFromPlayer);
    connect(folderBtn, &QPushButton::clicked, this, [] { DesktopServices::openPath(libraryPath(), true); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(deleteBtn, &QPushButton::clicked, this, [this] {
        const auto path = selectedPath();
        if (path.isEmpty())
            return;
        if (QMessageBox::question(this, tr("Delete skin"), tr("Delete %1 from your library?").arg(QFileInfo(path).completeBaseName())) !=
            QMessageBox::Yes)
            return;
        QFile::remove(path);
        if (APPLICATION->settings()->get("BrthrhdLobbySkin").toString() == path)
            APPLICATION->settings()->set("BrthrhdLobbySkin", QString());
        reload();
    });
    connect(lobbyBtn, &QPushButton::clicked, this, [this] {
        const auto path = selectedPath();
        if (path.isEmpty())
            return;
        APPLICATION->settings()->set("BrthrhdLobbySkinSlim", m_slim->isChecked());
        APPLICATION->settings()->set("BrthrhdLobbySkin", path);
        m_info->setText(tr("The lobby now shows this skin."));
    });
    connect(resetBtn, &QPushButton::clicked, this, [this] {
        APPLICATION->settings()->set("BrthrhdLobbySkin", QString());
        m_info->setText(tr("The lobby shows your account's skin again."));
    });
    connect(accountBtn, &QPushButton::clicked, this, &SkinStudioDialog::applyToAccount);

    reload(APPLICATION->settings()->get("BrthrhdLobbySkin").toString());
}

QString SkinStudioDialog::selectedPath() const
{
    auto item = m_list->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void SkinStudioDialog::reload(const QString& select)
{
    QDir().mkpath(libraryPath());
    m_list->clear();
    const auto lobbySkin = APPLICATION->settings()->get("BrthrhdLobbySkin").toString();
    QListWidgetItem* toSelect = nullptr;
    const auto files = QDir(libraryPath()).entryInfoList({ "*.png" }, QDir::Files, QDir::Name | QDir::IgnoreCase);
    for (const auto& fi : files) {
        QImage img(fi.absoluteFilePath());
        if (!isValidSkin(img))
            continue;
        auto item = new QListWidgetItem(QIcon(PlayerSkins::faceFromSkin(img, 64)), fi.completeBaseName(), m_list);
        item->setData(Qt::UserRole, fi.absoluteFilePath());
        if (fi.absoluteFilePath() == lobbySkin)
            item->setText(QString::fromUtf8("★ ") + item->text());
        if (fi.absoluteFilePath() == select)
            toSelect = item;
    }
    if (m_list->count() == 0) {
        m_info->setText(tr("No skins yet: import a PNG or copy a player's skin."));
        m_preview->setSkin(PlayerSkins::defaultSkin(QColor("#9aa0ab")), false);
        return;
    }
    m_list->setCurrentItem(toSelect ? toSelect : m_list->item(0));
}

void SkinStudioDialog::showSelected()
{
    const auto path = selectedPath();
    if (path.isEmpty())
        return;
    QImage img(path);
    m_preview->setSkin(img, m_slim->isChecked());
    m_info->setText(QString("%1  •  %2×%3").arg(QFileInfo(path).completeBaseName()).arg(img.width()).arg(img.height()));
}

QString SkinStudioDialog::addToLibrary(const QImage& image, const QString& baseName)
{
    QString name = baseName;
    name.replace(QRegularExpression("[^A-Za-z0-9_\\- ]"), "_");
    if (name.isEmpty())
        name = "skin";
    QDir().mkpath(libraryPath());
    QString path = FS::PathCombine(libraryPath(), name + ".png");
    for (int i = 2; QFile::exists(path); ++i)
        path = FS::PathCombine(libraryPath(), QString("%1 (%2).png").arg(name).arg(i));
    image.save(path, "PNG");
    return path;
}

void SkinStudioDialog::importFile()
{
    const auto files = QFileDialog::getOpenFileNames(this, tr("Import skins"), QString(), tr("Skins (*.png)"));
    QString last;
    QStringList bad;
    for (const auto& f : files) {
        QImage img(f);
        if (!isValidSkin(img)) {
            bad << QFileInfo(f).fileName();
            continue;
        }
        last = addToLibrary(img, QFileInfo(f).completeBaseName());
    }
    if (!bad.isEmpty())
        QMessageBox::warning(this, tr("Import skins"), tr("Not a Minecraft skin (must be a 64×64 PNG):\n%1").arg(bad.join('\n')));
    if (!last.isEmpty())
        reload(last);
}

void SkinStudioDialog::copyFromPlayer()
{
    bool ok = false;
    const auto name = QInputDialog::getText(this, tr("Copy a player's skin"), tr("Player name (Ely.by skin system):"), QLineEdit::Normal,
                                            QString(), &ok)
                          .trimmed();
    if (!ok || name.isEmpty())
        return;
    QNetworkRequest request(PlayerSkins::skinUrlFor(name, "elyby", QString()));
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(20000);
    m_info->setText(tr("Downloading %1's skin…").arg(name));
    auto reply = APPLICATION->network()->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, name] {
        reply->deleteLater();
        QImage img;
        if (reply->error() == QNetworkReply::NoError)
            img.loadFromData(reply->readAll());
        if (!isValidSkin(img)) {
            m_info->setText(tr("Couldn't find a skin for %1.").arg(name));
            return;
        }
        reload(addToLibrary(img, name));
    });
}

void SkinStudioDialog::applyToAccount()
{
    auto account = APPLICATION->accounts()->defaultAccount();
    const auto path = selectedPath();
    if (!account) {
        QMessageBox::information(this, tr("Use on my account"), tr("Add or select an account first."));
        return;
    }
    switch (account->accountType()) {
        case AccountType::MSA: {
            QMessageBox::information(this, tr("Use on my account"),
                                     tr("The Microsoft skin manager opens next. Choose \"Import\" there and pick:\n%1").arg(path));
            SkinManageDialog dlg(this, account);
            dlg.exec();
            break;
        }
        case AccountType::Elyby:
            QMessageBox::information(this, tr("Use on my account"),
                                     tr("Ely.by skins are changed on the Ely.by website. Your skin library folder and the Ely.by skins "
                                        "page open now: upload the skin file there.\n\n%1")
                                         .arg(path));
            DesktopServices::openPath(libraryPath(), true);
            DesktopServices::openUrl(QUrl("https://ely.by/skins"));
            break;
        default:
            QMessageBox::information(this, tr("Use on my account"),
                                     tr("Offline accounts can't change their in-game skin. Use \"Show in lobby\" to see it in the "
                                        "launcher."));
            break;
    }
}
