// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/ReleaseUpdate.h"
#include "io/CatalogCsv.h"
#include "io/FileFormat.h"
#include <monocypher-ed25519.h>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

using namespace tbh;
using namespace tbh::io::updates;
using namespace Qt::StringLiterals;

class UpdateTest : public QObject
{
    Q_OBJECT
    uint8_t secret[64]{};
    QByteArray key;
    QString error;
    const QString version = u"2.10.0"_s;
    const QString app = u"v"_s + version;
    const QString catalog = u"catalog-v"_s + version;
    const QByteArray payload = "synthetic application bytes";

    QJsonObject manifest(Kind kind, const QByteArray &data)
    {
        return {{u"schema"_s,1}, {u"repository"_s,u"intuitivetuningllc-cmd/Twisted_Builds_Harness_Designer"_s},
            {u"kind"_s, kind == Kind::Application ? u"application"_s : u"catalog"_s},
            {u"version"_s, version}, {u"platform"_s,kind == Kind::Application ? platform() : u"all"_s},
            {u"projectSchema"_s,io::kSchemaVersion}, {u"catalogSchema"_s,io::catalog::schemaVersion},
            {u"minimumApp"_s,u"1.50.0"_s}, {u"asset"_s,assetName(kind, version)},
            {u"size"_s, data.size()}, {u"sha256"_s, QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex())}};
    }

    QByteArray sign(const QByteArray &bytes)
    {
        QByteArray sig(64, Qt::Uninitialized);
        crypto_ed25519_sign(reinterpret_cast<uint8_t *>(sig.data()), secret,
                            reinterpret_cast<const uint8_t *>(bytes.constData()), size_t(bytes.size()));
        return sig;
    }

    std::optional<Release> signedRelease(const QJsonObject &row, Kind kind, const QString &tag)
    {
        const auto bytes = QJsonDocument(row).toJson();
        return authenticate(bytes, sign(bytes), key, kind, tag, {}, &error);
    }

private slots:
    void initTestCase()
    {
        // Test-only key. No private key is used by the application or release workflow.
        uint8_t seed[32]{1}, publicKey[32]{};
        crypto_ed25519_key_pair(secret, publicKey, seed);
        key = QByteArray(reinterpret_cast<const char *>(publicKey), 32);
    }

    void stableVersions()
    {
        QJsonArray entries;
        for (const auto &tag : {u"v2.9.0"_s,app,u"v2.01.0"_s, u"v3.0.0-rc1"_s, catalog})
            entries.append(QJsonObject{{u"tag_name"_s,tag},{u"draft"_s,false},{u"prerelease"_s,false}});
        entries.append(QJsonObject{{u"tag_name"_s,u"v4.0.0"_s},{u"draft"_s,true},{u"prerelease"_s,false}});
        entries.append(QJsonObject{{u"tag_name"_s,u"v5.0.0"_s},{u"draft"_s,false},{u"prerelease"_s,true}});
        const auto data = QJsonDocument(entries).toJson();
        QCOMPARE(newestTag(data,Kind::Application,{},&error), app);
        QCOMPARE(newestTag(data,Kind::Catalog,{},&error), catalog);
        Library library;
        library.catalogVersions << u"catalog-v2.11.0"_s;
        QVERIFY(newestTag(data,Kind::Catalog,library,&error).isEmpty());
        QVERIFY(error.isEmpty());
        QVERIFY(newestTag({},Kind::Catalog,library,&error).isEmpty());
        QVERIFY(!error.isEmpty());
        QCOMPARE(repositoryApi().host(),u"api.github.com"_s);
        QCOMPARE(downloadUrl(app,manifestName(Kind::Application)).host(),u"github.com"_s);
    }

    void signedValidation()
    {
        const auto row = manifest(Kind::Catalog,payload);
        const auto bytes = QJsonDocument(row).toJson();
        const auto sig = sign(bytes);
        QVERIFY(authenticate(bytes,sig,key,Kind::Catalog,catalog,{},&error));
        QVERIFY(!authenticate(bytes,sig,{},Kind::Catalog,catalog,{},&error));
        QVERIFY(!authenticate(bytes,sig,QByteArray(32,'x'),Kind::Catalog,catalog,{},&error));
        QVERIFY(!authenticate(bytes,sig.left(63),key,Kind::Catalog,catalog,{},&error));
        QVERIFY(!authenticate(bytes+' ',sig,key,Kind::Catalog,catalog,{},&error));
        const auto duplicate = QByteArray("{\"schema\":1,") + bytes.mid(1);
        QVERIFY(!authenticate(duplicate,sign(duplicate),key,Kind::Catalog,catalog,{},&error));
        QVERIFY(!signedRelease(row,Kind::Application,app));
        QVERIFY(!signedRelease(row,Kind::Catalog,u"catalog-v2.11.0"_s));
        Library current;
        current.catalogVersions << catalog;
        QVERIFY(!authenticate(bytes,sig,key,Kind::Catalog,catalog,current,&error));
        const QJsonObject badFields{{u"schema"_s,2},{u"projectSchema"_s,8},{u"catalogSchema"_s,9},
            {u"minimumApp"_s,u"999.0.0"_s},{u"repository"_s,u"other/other"_s},{u"platform"_s,u"linux-x64"_s},
            {u"asset"_s,u"../x"_s},{u"size"_s,-1},{u"sha256"_s,u"no"_s}};
        for (auto field = badFields.begin(); field != badFields.end(); ++field) {
            auto bad = row;
            bad[field.key()] = field.value();
            QVERIFY2(!signedRelease(bad,Kind::Catalog,catalog),qPrintable(field.key()));
        }
    }

    void atomicApplication()
    {
        if (platform().isEmpty()) QSKIP("No release for this architecture");
        const auto release = signedRelease(manifest(Kind::Application, payload),Kind::Application,app);
        QVERIFY(release);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath(release->asset);
        QVERIFY(!stageApplication(*release,payload.left(4),directory.path(),&error));
        QVERIFY(!stageApplication(*release,QByteArray(payload.size(),'x'),directory.path(),&error));
        QVERIFY(!QFile::exists(path));
        QVERIFY(stageApplication(*release,payload,directory.path(),&error));
        QVERIFY(stageApplication(*release,payload,directory.path(),&error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), payload);
        file.close();
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("existing file");
        file.close();
        QVERIFY(!stageApplication(*release,payload,directory.path(),&error));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("existing file"));
    }

    void catalogTransaction()
    {
        const QJsonObject part{{u"schemaVersion"_s,1},{u"category"_s,u"connectors"_s},{u"type"_s,u"connector"_s},
            {u"manufacturer"_s,u"Synthetic fixture"_s},{u"partNumber"_s,u"P1"_s},{u"verification"_s,u"unreviewed"_s},
            {u"cavityCount"_s,1},{u"cavities"_s,QJsonArray{u"1"_s}}};
        const auto bytes = QJsonDocument(QJsonObject{{u"catalogPackVersion"_s,catalog},
            {u"catalogParts"_s,QJsonArray{part}}}).toJson();
        const auto release = signedRelease(manifest(Kind::Catalog,bytes),Kind::Catalog,catalog);
        QVERIFY(release);
        Library current;
        QVERIFY(!stageCatalog(*release,bytes.chopped(1),current,&error));
        const auto next = stageCatalog(*release,bytes,current,&error);
        QVERIFY2(next,qPrintable(error));
        QCOMPARE(next->catalogParts.size(),size_t(1));
        QVERIFY(!stageCatalog(*release,bytes,*next,&error));
        auto existing = part;
        existing[u"locked"] = true;
        existing[u"description"] = u"Local edit"_s;
        current.catalogParts.push_back(existing);
        QVERIFY(!stageCatalog(*release,bytes,current,&error));
        QCOMPARE(current.catalogParts.front(), existing);
    }
};

QTEST_GUILESS_MAIN(UpdateTest)
#include "tst_releaseupdate.moc"
