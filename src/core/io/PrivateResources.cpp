// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/PrivateResources.h"
#include "io/DeviceDefinition.h"

#include <atomic>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

namespace tbh::io {
namespace {
using namespace Qt::StringLiterals;
QHash<QString, QByteArray> snapshot;
std::atomic_bool started = false;

QByteArray digest(QByteArray bytes)
{
    bytes.replace("\r\n", "\n");
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}
}

bool loadPrivateResources(const QString &directory, QString *error)
{
    const auto fail = [&](const QString &path) {
        if (error) *error = path;
        return false;
    };
    if (started || directory.isEmpty()) return fail(directory);
    const QDir root(directory);
    QFile index(root.filePath(u"resources/catalog/distribution-register.json"_s));
    if (!index.open(QIODevice::ReadOnly) || index.size() > 1024 * 1024)
        return fail(index.fileName());
    const QByteArray data = index.readAll();
    // The editable directory cannot set its own trust policy or select arbitrary paths.
    if (digest(data) != TBH_REGISTER_SHA256) return fail(index.fileName());
    const auto resources = QJsonDocument::fromJson(data).object().value(u"resources").toArray();
    QHash<QString, QByteArray> staged;
    QSet<QString> devices;
    for (const auto &entry : resources) {
        const auto row = entry.toObject();
        const QString path = row.value(u"path").toString();
        const bool device = path.startsWith(u"resources/device-library/");
        if (!device && !path.startsWith(u"resources/catalog/")) continue;
        QFile file(root.filePath(path));
        if (!file.open(QIODevice::ReadOnly) || file.size() > 128 * 1024 * 1024)
            return fail(path);
        const QByteArray bytes = file.readAll();
        if (digest(bytes) != row.value(u"sha256").toString().toLatin1()) return fail(path);
        if (device) {
            const auto definition = readDeviceDefinition(bytes);
            if (!definition) return fail(path);
            const auto key = definition->id + u'/' + QString::number(definition->definitionVersion);
            if (devices.contains(key)) return fail(path);
            devices.insert(key);
        }
        staged.insert(u":/"_s + path.mid(10), bytes);
    }
    if (devices.isEmpty() || !staged.contains(u":/catalog/manifest.json"_s))
        return fail(index.fileName());
    snapshot = std::move(staged);
    started = true;
    return true;
}

std::optional<QByteArray> readResource(const QString &path)
{
    started.store(true, std::memory_order_relaxed);
    if (!snapshot.isEmpty()) {
        const auto it = snapshot.constFind(path);
        if (it == snapshot.cend()) return std::nullopt;
        return *it;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    return file.readAll();
}

QStringList deviceResourcePaths()
{
    started.store(true, std::memory_order_relaxed);
    const QDir directory(u":/device-library"_s);
    QStringList paths;
    if (snapshot.isEmpty()) {
        for (const auto &name : directory.entryList({u"*.json"_s}, QDir::Files, QDir::Name))
            paths << directory.filePath(name);
    } else {
        for (const auto &path : snapshot.keys())
            if (path.startsWith(u":/device-library/")) paths << path;
        paths.sort();
    }
    return paths;
}

} // namespace tbh::io
