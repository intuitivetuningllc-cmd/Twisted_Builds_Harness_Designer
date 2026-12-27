// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/CatalogManifest.h"
#include "io/CatalogCsv.h"
#include "io/HarnessJson.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSet>
#include <algorithm>

namespace tbh::io::catalog {
using namespace Qt::StringLiterals;

namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::io::catalog::FactoryCatalog) };

// Qt's JSON parser checks syntax but silently keeps the last duplicate key.
// Walk its already validated input, comparing decoded keys in each object.
class JsonFields {
public:
    explicit JsonFields(const QByteArray &data) : m_data(data) {}
    bool value()
    {
        whitespace();
        const char ch = m_data.at(m_at);
        if (ch == '{' || ch == '[') {
            const bool object = ch == '{';
            const char end = object ? '}' : ']';
            ++m_at;
            whitespace();
            QSet<QString> keys;
            while (m_data.at(m_at) != end) {
                if (object) {
                    const auto token = string();
                    const auto key = QJsonDocument::fromJson("[" + token + "]").array().at(0).toString();
                    if (keys.contains(key)) return false;
                    keys.insert(key);
                    whitespace();
                    ++m_at; // colon
                }
                if (!value()) return false;
                whitespace();
                if (m_data.at(m_at) == ',') { ++m_at; whitespace(); }
            }
            ++m_at;
        } else if (ch == '"') {
            string();
        } else {
            while (m_at < m_data.size() && !QByteArrayView(",]} \t\r\n").contains(m_data.at(m_at))) ++m_at;
        }
        return true;
    }
private:
    void whitespace()
    {
        while (m_at < m_data.size() && QByteArrayView(" \t\r\n").contains(m_data.at(m_at))) ++m_at;
    }
    QByteArray string()
    {
        const qsizetype begin = m_at++;
        while (m_data.at(m_at) != '"') {
            if (m_data.at(m_at) == '\\') ++m_at;
            ++m_at;
        }
        ++m_at;
        return m_data.mid(begin, m_at - begin);
    }
    const QByteArray &m_data;
    qsizetype m_at = 0;
};
} // namespace

bool hasUniqueJsonFields(const QByteArray &bytes)
{
    const auto document = QJsonDocument::fromJson(bytes);
    if (document.isNull()) return false;
    // QJsonDocument accepts a UTF-8 BOM.
    const auto data = bytes.startsWith("\xef\xbb\xbf") ? bytes.mid(3) : bytes;
    return JsonFields(data).value();
}

FactoryCatalog loadFactoryCatalog(const QByteArray &manifest, const PackReader &read)
{
    FactoryCatalog result;
    const auto root = QJsonDocument::fromJson(manifest).object();
    if (!hasUniqueJsonFields(manifest) || root.value(u"schemaVersion").toInt() != 1
        || !root.value(u"packs").isArray()) {
        result.errors << Tr::tr("The factory catalog manifest is missing or invalid.");
        return result;
    }
    auto packs = root.value(u"packs").toArray();
    std::vector<QJsonObject> entries;
    for (const auto &value : packs) entries.push_back(value.toObject());
    std::stable_sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
        return a.value(u"order").toInt(-1) < b.value(u"order").toInt(-1);
    });
    QSet<QString> seenIds, seenPaths, loaded;
    QSet<int> orders;
    for (const auto &entry : entries) {
        const auto id = entry.value(u"id").toString();
        const auto path = entry.value(u"path").toString();
        const int order = entry.value(u"order").toInt(-1);
        const auto fail = [&](const QString &reason) { result.errors << Tr::tr("%1 (%2): %3").arg(id, path, reason); };
        if (id.isEmpty() || path.isEmpty() || order < 0 || seenIds.contains(id) || seenPaths.contains(path)
            || orders.contains(order) || entry.value(u"schema").toInt() != schemaVersion
            || entry.value(u"version").toString().isEmpty() || entry.value(u"provenance").toString().isEmpty()
            || entry.value(u"distribution").toString().isEmpty() || !entry.value(u"dependencies").isArray()
            || !entry.value(u"authorizedReplacements").isArray() || !entry.value(u"base").isBool()) {
            fail(Tr::tr("Invalid or repeated manifest entry."));
            continue;
        }
        seenIds.insert(id); seenPaths.insert(path); orders.insert(order);
        const auto dependencies = entry.value(u"dependencies").toArray();
        if (std::any_of(dependencies.begin(), dependencies.end(), [&](const auto &dependency) {
                return !loaded.contains(dependency.toString()); })) {
            fail(Tr::tr("A required catalog dependency is unavailable."));
            continue;
        }
        const auto data = read(path);
        if (!data || data->isEmpty()) { fail(Tr::tr("Catalog resource missing or empty.")); continue; }
        auto canonical = *data;
        canonical.replace("\r\n", "\n"); // text resources are checked out with platform line endings
        if (QString::fromLatin1(QCryptographicHash::hash(canonical, QCryptographicHash::Sha256).toHex()) != entry.value(u"sha256").toString()) {
            fail(Tr::tr("Catalog resource integrity check failed.")); continue;
        }
        if (!hasUniqueJsonFields(*data)) { fail(Tr::tr("Invalid JSON or duplicate JSON fields.")); continue; }
        const auto packRoot = QJsonDocument::fromJson(*data).object();
        const QString version = packRoot.value(u"catalogPackVersion").toString();
        const bool containsNative = std::any_of(types().begin(), types().end(), [&](const Type &type) {
            return type.nativeArray && packRoot.contains(QLatin1StringView(type.nativeArray));
        });
        if (containsNative || !packRoot.value(u"catalogParts").isArray() || version != entry.value(u"version").toString()) {
            fail(Tr::tr("Invalid factory pack structure or unsupported pack version."));
            continue;
        }
        QString error;
        const auto pack = deserializeLibrary(*data, &error);
        if (!pack || pack->catalogParts.empty()) {
            fail(error.isEmpty() ? Tr::tr("Empty catalog pack.") : error);
            continue;
        }
        QSet<QString> allowed;
        for (const auto &value : entry.value(u"authorizedReplacements").toArray())
            allowed.insert(QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)));
        // Factory packs are already typed JSON. Avoid formatting every field as
        // CSV and reparsing it on each startup; CSV remains an explicit import path.
        Library staged = result.library;
        QHash<QString, size_t> positions;
        for (size_t i=0; i<staged.catalogParts.size(); ++i) positions.insert(identity(staged.catalogParts[i]), i);
        bool valid = true;
        bool changed = false;
        for (auto row : pack->catalogParts) {
            row[u"packVersion"] = version;
            if (verificationStatus(row) == VerificationStatus::LegacyReviewed) row[u"verification"] = u"source-backed"_s;
            // Existing rows have already passed validation. Revalidate only rows affected
            // by pack version, verification normalization or the retained owner label.
            const auto key = identity(row);
            const auto existing = positions.constFind(key);
            if (existing != positions.constEnd()) {
                const auto &prior = staged.catalogParts[*existing];
                if (prior.contains(u"userLabel")) row[u"userLabel"] = prior.value(u"userLabel");
            }
            error = recordError(row);
            if (!error.isEmpty()) { valid = false; break; }
            if (existing == positions.constEnd()) {
                positions.insert(key, staged.catalogParts.size());
                staged.catalogParts.push_back(std::move(row));
            } else {
                auto &prior = staged.catalogParts[*existing];
                if (prior == row) continue;
                if (!allowed.contains(key) || prior.value(u"locked").toBool()) { valid = false; break; }
                prior = std::move(row);
            }
            changed = true;
        }
        if (!valid) { fail(Tr::tr("An invalid record or unauthorized replacement was found.")); continue; }
        if (changed && !staged.catalogVersions.contains(version)) staged.catalogVersions << version;
        if (positions.size() != qsizetype(staged.catalogParts.size())) {
            fail(Tr::tr("The staged catalog failed validation: %1").arg(error)); continue;
        }
        result.library = std::move(staged);
        result.loaded << id;
        loaded.insert(id);
        result.hasBase |= entry.value(u"base").toBool();
    }
    if (!result.hasBase) result.errors << Tr::tr("No safe base catalog is available. Restore the factory resources before creating a new library.");
    return result;
}

} // namespace tbh::io::catalog
