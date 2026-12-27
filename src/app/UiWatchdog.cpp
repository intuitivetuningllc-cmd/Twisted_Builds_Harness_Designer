// SPDX-License-Identifier: GPL-3.0-or-later
#include "UiWatchdog.h"
#include "diagnostics/LocalDiagnostics.h"
#include <QTimer>
#include <chrono>

namespace tbh::app {
namespace {
qint64 millisecondsNow()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
}

UiWatchdog::UiWatchdog(QObject *parent)
    : QObject(parent), m_timer(new QTimer(this)), m_heartbeat(millisecondsNow())
{
    m_timer->setInterval(200);
    connect(m_timer, &QTimer::timeout, this, [this] { m_heartbeat.store(millisecondsNow()); });
    m_timer->start();
    m_observer = std::jthread([this](std::stop_token stop) {
        qint64 reported = 0;
        while (!stop.stop_requested()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            const auto age = millisecondsNow() - m_heartbeat.load();
            if (age >= 1500 && (reported == 0 || age - reported >= 5000)) {
                diagnostics::event(u"ui.event-loop.stall", age);
                reported = age;
            } else if (reported && age < 500) {
                diagnostics::event(u"ui.event-loop.resumed", reported);
                reported = 0;
            }
        }
    });
}
UiWatchdog::~UiWatchdog()
{
    m_observer.request_stop();
    if (m_observer.joinable()) m_observer.join();
}

} // namespace tbh::app
