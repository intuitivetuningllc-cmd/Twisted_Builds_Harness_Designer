// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"
#include "Autosave.h"
#include "DevelopmentProfile.h"

#include "Document.h"
#include "io/TbhFile.h"
#include <QFileInfo>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

namespace tbh::app {

namespace {

QString pathFor(const QString &id, const char *suffix)
{
    return QDir(Autosave::recoveryDirectory()).filePath(id + QLatin1StringView(suffix));
}

// Copy the exact file bytes atomically. No direct-write fallback is permitted.
bool atomicCopy(const QString &source, const QString &destination, QString *error)
{
    QFile input(source);
    QSaveFile output(destination);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)) {
        if (error) *error = input.isOpen() ? output.errorString() : input.errorString();
        return false;
    }
    while (!input.atEnd()) {
        const auto bytes = input.read(65536);
        if (bytes.isEmpty() || output.write(bytes) != bytes.size()) {
            if (error) *error = bytes.isEmpty() ? input.errorString() : output.errorString();
            return false;
        }
    }
    if (output.commit()) return true;
    if (error) *error = output.errorString();
    return false;
}

} // namespace

Autosave::Autosave(Document *document, QObject *parent)
    : QObject(parent)
    , m_document(document)
    , m_id(QUuid::createUuid().toString(QUuid::WithoutBraces))
    , m_timer(new QTimer(this))
{
    QDir().mkpath(recoveryDirectory());
    m_lock = std::make_unique<QLockFile>(pathFor(m_id, ".lock"));
    m_lock->setStaleLockTime(0); // a lock is stale only when its process is gone
    m_lock->tryLock(0);

    connect(m_timer, &QTimer::timeout, this, [this] { saveNow(); });
    // Saved, new or opened: the recovery file no longer holds anything unsaved.
    connect(document, &Document::modifiedChanged, this, [this](bool modified) {
        if (!modified)
            discard();
    });
}

Autosave::~Autosave()
{
    discard();
    m_lock->unlock();
}

void Autosave::setIntervalMinutes(int minutes)
{
    if (minutes <= 0)
        m_timer->stop();
    else
        m_timer->start(minutes * 60 * 1000);
}

QString Autosave::recoveryFile() const
{
    return pathFor(m_id, ".tbh");
}

bool Autosave::saveNow(QString *error)
{
    diagnostics::Span operation(u"autosave.snapshot");
    if (!m_document->isModified()) {
        discard();
        return true;
    }
    QString why;
    auto fail = [&](const QString &message) {
        if (error)
            *error = message;
        diagnostics::event(u"autosave.failed");
        emit saveFailed(message);
        return false;
    };
    if (!m_lock->isLocked()) return fail(tr("Recovery session is not locked."));
    const QString previous = pathFor(m_id, ".previous.tbh");
    const bool hadPrevious = QFileInfo(recoveryFile()).isFile();
    if (hadPrevious && !atomicCopy(recoveryFile(), previous, &why)) return fail(why);
    if (!m_document->writeCopy(recoveryFile(), &why)) return fail(why);
    const QJsonObject meta{
        {QStringLiteral("originalPath"), m_document->filePath()},
        {QStringLiteral("harnessName"), m_document->model()->harness().info.name},
        {QStringLiteral("savedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
    };
    QSaveFile file(pathFor(m_id, ".json"));
    const QByteArray data = QJsonDocument(meta).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        const QString message = file.errorString();
        // If metadata fails, the last known matched snapshot remains recoverable.
        if (hadPrevious) atomicCopy(previous, recoveryFile(), nullptr);
        return fail(message);
    }
    QFile::remove(previous);
    emit saved(QDateTime::currentDateTime());
    return true;
}

void Autosave::discard()
{
    QFile::remove(pathFor(m_id, ".json"));
    QFile::remove(recoveryFile());
    QFile::remove(pathFor(m_id, ".previous.tbh"));
}

QString Autosave::recoveryDirectory()
{
    return profileDataDirectory() + QStringLiteral("/recovery");
}

std::vector<RecoveryInfo> Autosave::orphanedRecoveries()
{
    std::vector<RecoveryInfo> result;
    const QDir dir(recoveryDirectory());
    // Recover a valid snapshot even if a crash interrupted writing the companion metadata.
    QSet<QString> ids;
    for (const QString &name : dir.entryList({QStringLiteral("*.json")}, QDir::Files)) ids.insert(name.chopped(5));
    for (const QString &name : dir.entryList({QStringLiteral("*.tbh")}, QDir::Files))
        ids.insert(name.endsWith(u".previous.tbh") ? name.chopped(13) : name.chopped(4));
    for (const QString &id : ids) {
        QLockFile lock(pathFor(id, ".lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0))
            continue; // its session is still running
        lock.unlock();
        QString recovery = pathFor(id, ".tbh");
        auto harness = io::readTbhFile(recovery, nullptr);
        if (!harness) {
            recovery = pathFor(id, ".previous.tbh");
            harness = io::readTbhFile(recovery, nullptr);
        }
        if (!harness) continue;
        QFile file(pathFor(id, ".json"));
        const QJsonObject meta = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
        const QString original = meta.value(u"originalPath").toString();
        result.push_back(RecoveryInfo{id, recovery, original, harness->info.name, QFileInfo(recovery).lastModified(),
            original.isEmpty() ? QDateTime{} : QFileInfo(original).lastModified()});
    }
    std::sort(result.begin(), result.end(),
              [](const RecoveryInfo &a, const RecoveryInfo &b) { return a.savedAt > b.savedAt; });
    return result;
}

void Autosave::removeRecovery(const RecoveryInfo &info)
{
    QFile::remove(pathFor(info.id, ".json"));
    QFile::remove(pathFor(info.id, ".tbh"));
    QFile::remove(pathFor(info.id, ".previous.tbh"));
    QFile::remove(pathFor(info.id, ".lock"));
}

bool Autosave::restoreWithBackup(const RecoveryInfo &info, QString *backupPath, QString *error)
{
    const QFileInfo original(info.originalPath);
    if (!original.isFile() || !info.originalTimestamp.isValid() || original.lastModified() != info.originalTimestamp) {
        if (error) *error = tr("The original project changed since the recovery comparison. Reopen the recovery dialog.");
        return false;
    }
    if (!io::readTbhFile(info.recoveryFile, error) || !io::readTbhFile(info.originalPath, error)) return false;
    const QString backup = info.originalPath + QStringLiteral(".recovery-backup-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".tbh");
    if (!atomicCopy(info.originalPath, backup, error)) return false;
    if (backupPath) *backupPath = backup;
    if (QFileInfo(info.originalPath).lastModified() != info.originalTimestamp) {
        if (error) *error = tr("The saved project changed while making the backup.");
        return false;
    }
    return atomicCopy(info.recoveryFile, info.originalPath, error);
}

} // namespace tbh::app
