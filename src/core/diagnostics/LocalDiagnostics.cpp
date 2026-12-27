// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSysInfo>
#include <QThread>
#include <atomic>

namespace tbh::diagnostics {
namespace {
constexpr qint64 kMaxLogBytes = 1024 * 1024;
QMutex mutex;
QString path;
std::atomic_bool initialized{false};
std::atomic_bool recording{false};

void appendUnlocked(const QByteArray &line)
{
    QLockFile lock(path + QStringLiteral(".lock"));
    lock.setStaleLockTime(10000);
    if (!lock.tryLock(0)) return;
    if (QFileInfo(path).size() + line.size() > kMaxLogBytes) {
        QFile::remove(path + QStringLiteral(".2"));
        QFile::rename(path + QStringLiteral(".1"), path + QStringLiteral(".2"));
        if (!QFile::rename(path, path + QStringLiteral(".1"))) return;
    }
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Append)) file.write(line);
}
}

void initialize(const QString &directory, const QString &build)
{
    QMutexLocker guard(&mutex);
    if (!QDir().mkpath(directory)) return;
    path = QDir(directory).filePath(QStringLiteral("debug.log"));
    initialized.store(true);
    appendUnlocked(QStringLiteral("%1 session build=%2 os=%3 arch=%4 logical-cpus=%5 qt=%6\n")
        .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs), build,
             QSysInfo::productType(), QSysInfo::currentCpuArchitecture())
        .arg(QThread::idealThreadCount()).arg(QString::fromLatin1(qVersion())).toUtf8());
}

QString logPath()
{
    QMutexLocker guard(&mutex);
    return path;
}

void setPerformanceRecording(bool enabled)
{
    recording.store(enabled);
    event(enabled ? QStringView(u"performance.recording.started") : QStringView(u"performance.recording.stopped"));
}

bool performanceRecording() { return recording.load(); }

void event(QStringView operation, qint64 milliseconds)
{
    if (!initialized.load()) return;
    static const QRegularExpression identifier(QStringLiteral("^[a-z][a-z0-9_.-]{0,79}$"));
    if (!identifier.matchView(operation).hasMatch()) return;
    const QString duration = milliseconds < 0 ? QString() : QStringLiteral(" duration_ms=%1").arg(milliseconds);
    const QByteArray line = QStringLiteral("%1 %2%3\n").arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs),
        operation, duration).toUtf8();
    QMutexLocker guard(&mutex);
    appendUnlocked(line);
}

bool exportReport(const QString &destination, QString *error)
{
    QMutexLocker guard(&mutex);
    QSaveFile report(destination);
    if (!report.open(QIODevice::WriteOnly)) {
        if (error) *error = report.errorString();
        return false;
    }
    report.write("Twisted Builds local diagnostic report\nFixed operation identifiers only; project data and paths omitted.\n");
    QLockFile lock(path + QStringLiteral(".lock"));
    if (!lock.tryLock(100)) {
        if (error) *error = QStringLiteral("Diagnostic log is busy.");
        return false;
    }
    for (const QString &name : {path + QStringLiteral(".2"), path + QStringLiteral(".1"), path}) {
        QFile source(name);
        if (!source.open(QIODevice::ReadOnly)) continue;
        const auto bytes = source.readAll();
        if (report.write(bytes) != bytes.size()) {
            if (error) *error = report.errorString();
            return false;
        }
    }
    if (report.commit()) return true;
    if (error) *error = report.errorString();
    return false;
}

Span::Span(QStringView operation, bool frequent)
    : m_operation(operation), m_frequent(frequent)
{
    if (initialized.load()) m_timer.start();
}

Span::~Span()
{
    if (!m_timer.isValid()) return;
    const auto elapsed = m_timer.elapsed();
    if (!m_frequent || performanceRecording() || elapsed >= 15) event(m_operation, elapsed);
}

} // namespace tbh::diagnostics
