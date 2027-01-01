// SPDX-License-Identifier: GPL-3.0-only
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>

#include "party/MojangProof.h"

class MojangProofTest : public QObject {
    Q_OBJECT

    static QJsonDocument read(const char* name)
    {
        QFile f(QFINDTESTDATA(QString("testdata/MojangProof/%1").arg(name)));
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()) : QJsonDocument();
    }

   private slots:
    /** The same signatures as OpenSSL's: there is only one right one for each text. */
    void signsLikeOpenSsl()
    {
        const auto all = read("signatures.json").array();
        QCOMPARE(all.size(), 18);
        for (const auto& v : all) {
            const auto o = v.toObject();
            const auto signature = MojangProof::sign(o.value("key").toString().toLatin1(), o.value("text").toString().toUtf8());
            QCOMPARE(QString::fromLatin1(signature.toBase64()), o.value("signature").toString());
        }
    }

    void brokenKeys()
    {
        const auto key = read("signatures.json").array().first().toObject().value("key").toString().toLatin1();
        QVERIFY(MojangProof::sign({}, "x").isEmpty());
        QVERIFY(MojangProof::sign("nonsense", "x").isEmpty());
        for (int cut = 0; cut < key.size(); cut += 37)
            MojangProof::sign(key.left(cut), "x");  // doesn't crash
        // a changed exponent is noticed
        const auto lines = key.split('\n');
        auto changed = lines;
        changed[9] = QByteArray(changed[9].size(), 'B');
        QVERIFY(MojangProof::sign(changed.join('\n'), "x").isEmpty());
    }

    void proof()
    {
        const auto certificate = read("certificate.json").object();
        QVERIFY(MojangProof::isGood(certificate));
        auto old = certificate;
        old["expiresAt"] = "2020-01-02T03:04:05.678912Z";
        QVERIFY(!MojangProof::isGood(old));
        QVERIFY(!MojangProof::isGood({}));

        const QJsonObject profile{ { "properties", QJsonArray{ QJsonObject{ { "name", "textures" }, { "value", "dg==" }, { "signature", "cw==" } } } } };
        const QString uuid = "4A800370-6787-40dc-8c80-000000000000";
        const auto proof = MojangProof::make(certificate, profile, uuid, QUrl("https://Party.Example:443/"), "abc");
        QCOMPARE(proof.value("uuid").toString(), "4a800370678740dc8c80000000000000");
        QCOMPARE(proof.value("profile").toString(), "dg==");
        QCOMPARE(proof.value("expires_at"), certificate.value("expiresAt"));
        QCOMPARE(proof.value("signature").toString(), read("signatures.json").array().at(1).toObject().value("signature").toString());
        QVERIFY(!QJsonDocument(proof).toJson().contains("PRIVATE"));
        const auto local = MojangProof::make(certificate, profile, uuid, QUrl("http://127.0.0.1:8791"), "abc");
        QVERIFY(!local.isEmpty() && local.value("signature") != proof.value("signature"));
        QVERIFY(MojangProof::make(certificate, {}, uuid, QUrl("https://party.example"), "abc").isEmpty());
    }
};

QTEST_GUILESS_MAIN(MojangProofTest)

#include "MojangProof_test.moc"
