// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QObject>
#include <atomic>
#include <thread>

class QTimer;

namespace tbh::app {

// The observer runs on an independent thread so a blocked Qt event loop can
// still be recorded. It reads only monotonic heartbeat time.
class UiWatchdog : public QObject {
public:
    explicit UiWatchdog(QObject *parent = nullptr);
    ~UiWatchdog() override;
private:
    QTimer *m_timer;
    std::atomic<qint64> m_heartbeat;
    std::jthread m_observer;
};

} // namespace tbh::app
