// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "calc/Protection.h"
#include <limits>

namespace tbh::testing {
inline calc::BootAssembly bootAssemblyFixture(int id)
{
    using namespace Qt::StringLiterals;
    using calc::BootAssembly;
    BootAssembly a{u"A-E007"_s, u"A-E007"_s, 90, 90, true, false, true, true, true, true, {},
        {{u"H"_s, 20, 12, 16, 15, 0.5, 0}, {u"J"_s, 12, 6, 9, 9, 0.5, 0}}};
    auto &h = a.openings[0];
    auto &j = a.openings[1];
    switch (id) {
    case 2: a.documented = false; break;
    case 3: h.seat = 13; break;
    case 4: j.seat = 6.999; break;
    case 5: j.seat = 8; break;
    case 6: h.obstruction = 19.5; break;
    case 7: h.obstruction = 19.499; break;
    case 8: h.obstruction = 19; h.entryLoss = 0.5; break;
    case 9: h.entryLoss.reset(); break;
    case 10: j.seat.reset(); break;
    case 11: a.orientation = 45; break;
    case 12: a.housing = u"A-E008"_s; break;
    case 13: a.retention = false; break;
    case 14: a.retention.reset(); break;
    case 15: a.latchClearance = false; break;
    case 16: a.verifiedProcess.reset(); break;
    case 17: a.conflict = true; break;
    case 18: a.circular = false; break;
    case 19: a.circular = false; a.corners = false; break;
    case 20: a.orientation = a.selectedOrientation = 70; break;
    case 21: h.seat = std::numeric_limits<double>::quiet_NaN(); break;
    case 22: h.seat = 13.001; j.seat = 8.001; break;
    case 23: h.seat = 14; j.seat = 7.999; break;
    case 24: j.obstruction = 12; j.margin = 0; break;
    }
    return a;
}
} // namespace tbh::testing
