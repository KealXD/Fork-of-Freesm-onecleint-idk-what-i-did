// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QUrl>

/**
 * Proof of a Microsoft account for the party server, which can't ask Mojang: Mojang refuses every request from Cloudflare.
 *
 * The launcher brings what Mojang has signed: the player certificate (a key pair of the account, which the game signs chat
 * with) and the profile. The challenge is signed with the certificate's private key. That key and the access token stay here.
 */
namespace MojangProof {

/** What the server calls this kind of proof in its list of account types. */
inline constexpr auto KIND = "mojang-certificate";

/** Whether the certificate (Mojang's answer) is complete and lasts long enough to sign in with. */
bool isGood(const QJsonObject& certificate);

/** What to send with the answer to the challenge. Empty if the certificate or the profile (Mojang's answers) can't be used. */
QJsonObject make(const QJsonObject& certificate,
                 const QJsonObject& profile,
                 const QString& uuid,
                 const QUrl& server,
                 const QString& serverId);

/** RSASSA-PKCS1-v1_5 with SHA-256, by a PKCS #8 key in PEM. Empty if the key can't be used. */
QByteArray sign(const QByteArray& privateKeyPem, const QByteArray& text);

}  // namespace MojangProof
