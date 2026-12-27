// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"
#include <QStringList>

namespace tbh::calc {

// A documented station limit is a screening constraint. The result never
// establishes an installed circuit rating or authorizes grouped outputs.
enum class CurrentScreen { Unknown, ReviewPair, ReviewSeparateDriver, CheckStarting, CheckCircuit };
CurrentScreen screenOperatingCurrent(std::optional<double> runningA, std::optional<double> limitA,
    int freeSameType, bool groupingDocumented, std::optional<double> startingA);

struct CurrentFinding {
    QString wireId;
    QString station;
    QString message;
    QString source;
    bool overload = false;
};

std::vector<CurrentFinding> reviewOperatingCurrent(const Harness &harness, const Library *library = nullptr);

} // namespace tbh::calc
