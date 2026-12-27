// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/Interchange.h"
#include "io/CatalogManifest.h"
#include "io/FileFormat.h"
#include "io/HarnessJson.h"
#include "io/Review151.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSaveFile>

namespace tbh::io::interchange {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::io::interchange) };
constexpr qsizetype maxBytes = 256 * 1024 * 1024;
constexpr auto format = "Twisted Builds Harness Designer";

QJsonObject envelope(const QString &kind)
{
    return {{u"format"_s,QString::fromLatin1(format)},{u"schemaVersion"_s,schemaVersion},{u"kind"_s,kind}};
}

QJsonObject parse(const QByteArray &data, const QString &kind, QString *error)
{
    if (error) error->clear();
    const auto object = data.size() <= maxBytes ? QJsonDocument::fromJson(data).object() : QJsonObject{};
    if (object.value(u"format").toString() != QLatin1StringView(format)
        || object.value(u"schemaVersion").toDouble() != schemaVersion
        || object.value(u"kind").toString() != kind || !catalog::hasUniqueJsonFields(data)) {
        if (error) *error = Tr::tr("Invalid or unsupported schema 3 interchange file.");
        return {};
    }
    return object;
}

QStringList sections()
{
    return {QString(kHarnessEntry),QString(kConnectorsEntry),QString(kWiresEntry),QString(kCablesEntry),
            QString(kSplicesEntry),QString(kFreeEndsEntry),QString(kLayoutEntry),QString(kSchematicEntry),
            QString(kLibraryEntry),QString(kBomEntry)};
}

bool validName(const QString &name)
{
    return !name.isEmpty() && !name.startsWith(u'/') && !name.contains(u'\\') && !name.contains(u':')
        && !name.contains(QChar::Null) && !name.split(u'/').contains(u".."_s) && name != kManifestEntry;
}
}

QByteArray exportProject(const Harness &harness)
{
    auto object = envelope(u"project"_s);
    object[u"createdAt"] = harness.createdAt.toUTC().toString(Qt::ISODateWithMs);
    QJsonObject project, extensions;
    const auto keys = sections();
    for (const auto &[name,bytes] : harness.otherEntries) {
        if (!validName(name) || keys.contains(name)) return {};
    }
    for (const auto &[name,bytes] : serializeHarness(harness)) {
        if (!keys.contains(name)) {
            extensions[name] = QString::fromLatin1(bytes.toBase64());
            continue;
        }
        const auto json = QJsonDocument::fromJson(bytes);
        if (json.isNull()) return {};
        project[name] = json.isArray() ? QJsonValue(json.array()) : QJsonValue(json.object());
    }
    object[u"project"] = project;
    object[u"extensions"] = extensions;
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

std::optional<Harness> importProject(const QByteArray &data, QString *error)
{
    const auto object = parse(data,u"project"_s,error);
    if (object.isEmpty()) return {};
    const auto project = object.value(u"project").toObject();
    const auto extensions = object.value(u"extensions").toObject();
    const auto keys = sections();
    const auto invalid = [&]() -> std::optional<Harness> {
        if (error) *error = Tr::tr("Incomplete or ambiguous project sections in the interchange file.");
        return {};
    };
    if (project.size()!=keys.size() || !object.value(u"extensions").isObject()
        || !object.value(u"createdAt").isString() || object.size()!=6) return invalid();
    ZipEntries entries;
    for (const auto &name : keys) {
        const auto value = project.value(name);
        if (!value.isObject() && !value.isArray()) return invalid();
        const auto section = value.isArray() ? QJsonDocument(value.toArray()) : QJsonDocument(value.toObject());
        entries.emplace(name,section.toJson(QJsonDocument::Compact));
    }
    for (auto it=extensions.begin();it!=extensions.end();++it) {
        if (!validName(it.key()) || keys.contains(it.key()) || !it.value().isString()) return invalid();
        const auto bytes = QByteArray::fromBase64Encoding(it.value().toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
        if (!bytes || QString::fromLatin1(bytes.decoded.toBase64())!=it.value().toString()) return invalid();
        entries.emplace(it.key(),bytes.decoded);
    }
    auto result = deserializeHarness(entries,error);
    if (!result) return {};
    const auto timestamp = object.value(u"createdAt").toString();
    if (!timestamp.isEmpty()) {
        result->createdAt = QDateTime::fromString(timestamp,Qt::ISODateWithMs);
        if (!result->createdAt.isValid()) return invalid();
    }
    return result;
}

QByteArray exportLibrary(const Library &library)
{
    auto object = envelope(u"library"_s);
    auto active = library;
    review::migrateSensorRecords(active);
    object[u"library"] = QJsonDocument::fromJson(serializeLibrary(active)).object();
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

std::optional<Library> importLibrary(const QByteArray &data, QString *error)
{
    const auto object = parse(data,u"library"_s,error);
    if (object.isEmpty()) return {};
    if (object.size()!=4 || !object.value(u"library").isObject() || object.value(u"library").toObject().isEmpty()) {
        if (error) *error = Tr::tr("The interchange file has no library.");
        return {};
    }
    auto library = deserializeLibrary(QJsonDocument(object.value(u"library").toObject()).toJson(),error);
    if (library) review::migrateSensorRecords(*library);
    return library;
}

bool write(const QString &path, const QByteArray &data, QString *error)
{
    QSaveFile output(path);
    if (data.isEmpty() || data.size()>maxBytes || !output.open(QIODevice::WriteOnly)
        || output.write(data)!=data.size() || !output.commit()) {
        if (error) *error = output.errorString();
        return false;
    }
    return true;
}

QByteArray read(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size()>maxBytes) {
        if (error) *error = file.size()>maxBytes ? Tr::tr("Interchange file is too large.") : file.errorString();
        return {};
    }
    return file.readAll();
}

} // namespace tbh::io::interchange
