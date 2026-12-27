// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/CatalogManifest.h"
#include "io/CatalogCsv.h"
#include "model/Library.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace tbh;
namespace cat = tbh::io::catalog;

namespace {
QJsonObject record(const QString &part)
{
    return {{u"schemaVersion"_s, 1}, {u"category"_s, u"connectors"_s}, {u"type"_s, u"connector"_s},
        {u"manufacturer"_s, u"Synthetic fixture"_s}, {u"partNumber"_s, part},
        {u"verification"_s, u"unreviewed"_s}, {u"cavityCount"_s, 1}, {u"cavities"_s, QJsonArray{u"1"_s}}};
}

QByteArray pack(const QString &id, const QJsonArray &rows)
{
    return QJsonDocument(QJsonObject{{u"catalogPackVersion"_s, id}, {u"catalogParts"_s, rows}}).toJson();
}

QJsonObject entry(const QString &id, int order, const QByteArray &bytes, bool base = false, const QJsonArray &dependencies = {})
{
    return {{u"id"_s, id}, {u"version"_s, id}, {u"path"_s, id}, {u"schema"_s, 1}, {u"order"_s, order},
        {u"base"_s, base}, {u"dependencies"_s, dependencies}, {u"authorizedReplacements"_s, QJsonArray{}},
        {u"provenance"_s, u"Synthetic fixture"_s}, {u"distribution"_s, u"pending-review"_s},
        {u"sha256"_s, QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())}};
}
}

class TestCatalogManifest : public QObject {
    Q_OBJECT
private slots:
    void faultInjection_data()
    {
        QTest::addColumn<QString>("fault");
        for (const auto &name : {"missing", "empty", "invalid JSON", "duplicate field", "duplicate identity", "missing MPN",
                                 "unexpected replacement", "negative dimension", "unsupported schema", "unsupported version",
                                 "missing dependency", "extra record", "removed record", "corrupt final update", "all missing"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }
    void faultInjection()
    {
        QFETCH(QString, fault);
        const auto a = record(u"A"_s), b = record(u"B"_s), c = record(u"C"_s), d = record(u"D"_s);
        QHash<QString, QByteArray> files{{u"base"_s, pack(u"base"_s, {a})}, {u"independent"_s, pack(u"independent"_s, {b,c})},
                                       {u"final"_s, pack(u"final"_s, {d})}};
        const auto good = files;
        auto row = d;
        if (fault == u"empty") files[u"final"_s] = {};
        else if (fault == u"invalid JSON") files[u"final"_s] = "{";
        else if (fault == u"duplicate field") files[u"final"_s].replace("\"cavityCount\": 1", "\"cavityCount\": 1, \"cavityCount\": 2");
        else if (fault == u"duplicate identity") files[u"final"_s] = pack(u"final"_s, {d,d});
        else if (fault == u"missing MPN") { row.remove(u"partNumber"); files[u"final"_s] = pack(u"final"_s, {row}); }
        else if (fault == u"unexpected replacement") { row = a; row[u"description"] = u"changed"_s; files[u"final"_s] = pack(u"final"_s, {row}); }
        else if (fault == u"negative dimension") { row[u"widthMm"] = -1; files[u"final"_s] = pack(u"final"_s, {row}); }
        else if (fault == u"unsupported version") files[u"final"_s] = pack(u"other"_s, {d});
        else if (fault == u"extra record") files[u"independent"_s] = pack(u"independent"_s, {b,c,record(u"E"_s)});
        else if (fault == u"removed record") files[u"independent"_s] = pack(u"independent"_s, {b});
        auto last = entry(u"final"_s, 2, files.value(u"final"_s), false, {u"base"_s});
        if (fault == u"unsupported schema") last[u"schema"] = 99;
        if (fault == u"missing dependency") last[u"dependencies"] = QJsonArray{u"unavailable"_s};
        const QJsonArray entries{entry(u"base"_s, 0, files.value(u"base"_s), true),
            entry(u"independent"_s, 1, files.value(u"independent"_s)), last};
        const auto manifest = QJsonDocument(QJsonObject{{u"schemaVersion"_s, 1}, {u"packs"_s, entries}}).toJson();
        if (fault == u"missing") files.remove(u"final"_s);
        if (fault == u"corrupt final update") files[u"final"_s].append("corrupt");
        if (fault == u"all missing") files.clear();
        auto read = [&](const QString &path) -> std::optional<QByteArray> {
            return files.contains(path) ? std::optional(files.value(path)) : std::nullopt;
        };
        auto result = cat::loadFactoryCatalog(manifest, read);
        if (fault == u"all missing") { QVERIFY(!result.hasBase); QVERIFY(result.library.isEmpty()); }
        else {
            QVERIFY(result.hasBase);
            QVERIFY(std::any_of(result.library.catalogParts.begin(),result.library.catalogParts.end(),[&](const auto &part){return cat::identity(part)==cat::identity(a) && !part.contains(u"description");}));
            QVERIFY(std::any_of(result.library.catalogParts.begin(),result.library.catalogParts.end(),[&](const auto &part){return cat::identity(part)==cat::identity(b);}));
            if (fault == u"extra record" || fault == u"removed record") {
                QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(u'\n')));
                QCOMPARE(result.library.catalogParts.size(), fault == u"extra record" ? size_t(5) : size_t(3));
            } else {
                QVERIFY(!result.errors.isEmpty());
                QCOMPARE(result.library.catalogParts.size(), size_t(3));
            }
        }
        // A corrected resource and manifest can be passed to the same loader immediately.
        files = good;
        const auto restored = QJsonDocument(QJsonObject{{u"schemaVersion"_s,1},{u"packs"_s,QJsonArray{
            entry(u"base"_s,0,files.value(u"base"_s),true),entry(u"independent"_s,1,files.value(u"independent"_s)),
            entry(u"final"_s,2,files.value(u"final"_s),false,{u"base"_s})}}}).toJson();
        result = cat::loadFactoryCatalog(restored, read);
        QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(u'\n')));
        QCOMPARE(result.library.catalogParts.size(), size_t(4));
        QVERIFY(cat::searchRelevance(result.library.catalogParts.back(), u"D"_s));
    }
    void decodedDuplicateKeys()
    {
        QVERIFY(cat::hasUniqueJsonFields(R"({"a":{"b":1},"b":[{"b":1}]})"));
        QVERIFY(!cat::hasUniqueJsonFields(R"({"b":1,"\u0062":2})"));
        QVERIFY(!cat::hasUniqueJsonFields(R"({"a":{"b":1,"b":2}})"));
    }
};
QTEST_GUILESS_MAIN(TestCatalogManifest)
#include "tst_catalogmanifest.moc"
