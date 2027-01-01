// SPDX-License-Identifier: GPL-3.0-only
#include "MojangProof.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QList>
#include <QTimeZone>

#include <algorithm>
#include <vector>

// Qt can't sign with a key, and the launcher has no other library that can. RSA signing is one modular power, so it is here.
// It runs a few times a day on the player's own computer, so how long it takes gives nobody anything to measure.

namespace {

/** Lowest 32 bits first */
using Number = std::vector<quint32>;

Number numberOf(const QByteArray& bigEndian, size_t size)
{
    Number out(size, 0);
    for (qsizetype i = 0; i < bigEndian.size(); ++i) {
        const auto byte = static_cast<quint8>(bigEndian.at(bigEndian.size() - 1 - i));
        if (size_t(i / 4) < size)
            out[i / 4] |= quint32(byte) << (8 * (i % 4));
    }
    return out;
}

QByteArray bytesOf(const Number& n)
{
    QByteArray out(qsizetype(n.size() * 4), '\0');
    for (qsizetype i = 0; i < out.size(); ++i)
        out[out.size() - 1 - i] = char(n[i / 4] >> (8 * (i % 4)));
    return out;
}

/** a >= b, both of the same size */
bool reaches(const Number& a, const Number& b)
{
    for (size_t i = a.size(); i-- > 0;) {
        if (a[i] != b[i])
            return a[i] > b[i];
    }
    return true;
}

void subtract(Number& a, const Number& b)
{
    quint64 borrow = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        const quint64 d = quint64(a[i]) - b[i] - borrow;
        a[i] = quint32(d);
        borrow = (d >> 32) & 1;
    }
}

/** a = 2a mod n */
void twice(Number& a, const Number& n)
{
    quint32 carry = 0;
    for (auto& x : a) {
        const quint32 top = x >> 31;
        x = (x << 1) | carry;
        carry = top;
    }
    if (carry || reaches(a, n))
        subtract(a, n);
}

/** Montgomery's multiplication: a * b / 2^(32 * size) mod n */
Number multiply(const Number& a, const Number& b, const Number& n, quint32 inverse)
{
    const size_t size = n.size();
    Number t(size + 2, 0);
    for (size_t i = 0; i < size; ++i) {
        quint64 carry = 0;
        for (size_t j = 0; j < size; ++j) {
            const quint64 x = quint64(a[j]) * b[i] + t[j] + carry;
            t[j] = quint32(x);
            carry = x >> 32;
        }
        quint64 x = quint64(t[size]) + carry;
        t[size] = quint32(x);
        t[size + 1] = quint32(x >> 32);

        const quint32 m = t[0] * inverse;
        carry = (quint64(m) * n[0] + t[0]) >> 32;
        for (size_t j = 1; j < size; ++j) {
            const quint64 y = quint64(m) * n[j] + t[j] + carry;
            t[j - 1] = quint32(y);
            carry = y >> 32;
        }
        x = quint64(t[size]) + carry;
        t[size - 1] = quint32(x);
        t[size] = t[size + 1] + quint32(x >> 32);
    }
    const bool over = t[size] != 0;
    t.resize(size);
    if (over || reaches(t, n))
        subtract(t, n);
    return t;
}

/** base^exponent mod n; n is odd and its highest bit is set, base < n */
Number power(const Number& base, const Number& exponent, const Number& n)
{
    quint32 inverse = 1;  // -1/n mod 2^32, by Newton's method
    for (int i = 0; i < 5; ++i)
        inverse *= 2 - n[0] * inverse;
    inverse = 0 - inverse;

    Number one(n.size(), 0);  // 2^(32 * size) mod n: 1 in Montgomery's form
    subtract(one, n);
    Number x = base;
    for (size_t i = 0; i < n.size() * 32; ++i)
        twice(x, n);
    Number result = one;
    for (size_t i = exponent.size() * 32; i-- > 0;) {
        result = multiply(result, result, n, inverse);
        if ((exponent[i / 32] >> (i % 32)) & 1)
            result = multiply(result, x, n, inverse);
    }
    Number plain(n.size(), 0);
    plain[0] = 1;
    return multiply(result, plain, n, inverse);
}

/** Takes the next value off `der`, if it's of this kind. */
bool take(QByteArray& der, quint8 tag, QByteArray& value)
{
    if (der.size() < 2 || quint8(der.at(0)) != tag)
        return false;
    qsizetype length = quint8(der.at(1));
    qsizetype start = 2;
    if (length & 0x80) {
        const int count = int(length & 0x7f);
        if (count < 1 || count > 3 || der.size() < 2 + count)
            return false;
        length = 0;
        for (int i = 0; i < count; ++i)
            length = (length << 8) | quint8(der.at(start++));
    }
    if (der.size() - start < length)
        return false;
    value = der.mid(start, length);
    der = der.mid(start + length);
    return true;
}

QByteArray withoutZeros(QByteArray number)
{
    while (number.startsWith('\0'))
        number.remove(0, 1);
    return number;
}

struct Key {
    QByteArray n, e, d;
};

bool readKey(const QByteArray& pem, Key& key)
{
    QByteArray base64;
    for (const auto& line : pem.split('\n')) {
        if (!line.startsWith("-----"))
            base64 += line.trimmed();
    }
    const quint8 INTEGER = 0x02, OCTETS = 0x04, SEQUENCE = 0x30;
    QByteArray rest = QByteArray::fromBase64(base64), info, value, rsa;
    // PKCS #8: version, which kind of key, and the key itself
    if (!take(rest, SEQUENCE, info) || !take(info, INTEGER, value) || !take(info, SEQUENCE, value) || !take(info, OCTETS, value))
        return false;
    if (!take(value, SEQUENCE, rsa) || !take(rsa, INTEGER, value) || !take(rsa, INTEGER, key.n) || !take(rsa, INTEGER, key.e) ||
        !take(rsa, INTEGER, key.d))
        return false;
    key.n = withoutZeros(key.n);
    key.e = withoutZeros(key.e);
    key.d = withoutZeros(key.d);
    const auto size = key.n.size();
    return size >= 128 && size <= 1024 && size % 4 == 0 && (quint8(key.n.front()) & 0x80) && (key.n.back() & 1) && !key.e.isEmpty() &&
           key.e.size() <= size && !key.d.isEmpty() && key.d.size() <= size;
}

QString serverName(const QUrl& url)
{
    const int usual = url.scheme() == "https" ? 443 : 80;
    const int port = url.port(usual);
    const QString host = url.host(QUrl::FullyEncoded).toLower();
    return port == usual ? host : QStringLiteral("%1:%2").arg(host).arg(port);
}

}  // namespace

QByteArray MojangProof::sign(const QByteArray& pem, const QByteArray& text)
{
    Key key;
    if (!readKey(pem, key))
        return {};
    const QByteArray digest =
        QByteArray::fromHex("3031300d060960864801650304020105000420") + QCryptographicHash::hash(text, QCryptographicHash::Sha256);
    QByteArray padded(key.n.size(), char(0xff));
    padded[0] = 0;
    padded[1] = 1;
    padded[padded.size() - digest.size() - 1] = 0;
    std::copy(digest.begin(), digest.end(), padded.end() - digest.size());

    const size_t size = key.n.size() / 4;
    const Number n = numberOf(key.n, size);
    const Number message = numberOf(padded, size);
    const Number signature = power(message, numberOf(key.d, size), n);
    // a wrong signature could give the key away, and would be of no use
    if (power(signature, numberOf(key.e, (key.e.size() + 3) / 4), n) != message)
        return {};
    return bytesOf(signature);
}

bool MojangProof::isGood(const QJsonObject& certificate)
{
    const auto keys = certificate.value("keyPair").toObject();
    if (keys.value("privateKey").toString().isEmpty() || keys.value("publicKey").toString().isEmpty() ||
        certificate.value("publicKeySignatureV2").toString().isEmpty())
        return false;
    // to the second is enough here: Mojang writes more digits than Qt reads
    auto end = QDateTime::fromString(certificate.value("expiresAt").toString().left(19), "yyyy-MM-ddTHH:mm:ss");
    end.setTimeZone(QTimeZone::UTC);
    return end.isValid() && end > QDateTime::currentDateTimeUtc().addSecs(600);
}

QJsonObject MojangProof::make(const QJsonObject& certificate,
                              const QJsonObject& profile,
                              const QString& uuid,
                              const QUrl& server,
                              const QString& serverId)
{
    QJsonObject textures;
    for (const auto& p : profile.value("properties").toArray()) {
        if (p.toObject().value("name").toString() == "textures")
            textures = p.toObject();
    }
    const auto keys = certificate.value("keyPair").toObject();
    const QString text = QStringLiteral("brthrhd-party sign-in\n%1\n%2").arg(serverName(server), serverId);
    const QByteArray signature = sign(keys.value("privateKey").toString().toLatin1(), text.toUtf8());
    if (signature.isEmpty() || textures.value("signature").toString().isEmpty())
        return {};
    return {
        { "uuid", QString(uuid).remove('-').toLower() },
        { "public_key", keys.value("publicKey") },
        { "expires_at", certificate.value("expiresAt") },
        { "key_signature", certificate.value("publicKeySignatureV2") },
        { "signature", QString::fromLatin1(signature.toBase64()) },
        { "profile", textures.value("value") },
        { "profile_signature", textures.value("signature") },
    };
}
