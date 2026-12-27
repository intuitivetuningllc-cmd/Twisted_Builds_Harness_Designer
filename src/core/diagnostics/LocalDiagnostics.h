// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QElapsedTimer>
#include <QString>

namespace tbh::diagnostics {

// Only fixed operation names and numeric durations are recorded. Callers never
// pass user paths, circuit text, project names or raw exception messages.
void initialize(const QString &directory, const QString &build);
QString logPath();
void setPerformanceRecording(bool enabled);
bool performanceRecording();
void event(QStringView operation, qint64 milliseconds = -1);
bool exportReport(const QString &path, QString *error = nullptr);

class Span {
public:
    explicit Span(QStringView operation, bool frequent = false);
    ~Span();
    Span(const Span &) = delete;
    Span &operator=(const Span &) = delete;
private:
    QString m_operation;
    QElapsedTimer m_timer;
    bool m_frequent;
};

} // namespace tbh::diagnostics
