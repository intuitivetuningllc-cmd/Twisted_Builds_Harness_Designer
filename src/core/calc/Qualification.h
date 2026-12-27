// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonObject>
#include <QStringList>
#include <optional>
#include <vector>

namespace tbh::calc {

enum class CheckState { Pass, Warning, Unknown, Fail };
struct Qualification {
    QStringList failed, pending, warnings;
    void check(const QString &name, std::optional<bool> condition);
    CheckState state() const;
    QString description() const;
};

struct BootOutlet;
// An exact drawing record and the installed outlet ranges are separate inputs.
Qualification qualifyInstallation(const QJsonObject &boot, const QJsonObject &drawing,
                                  const std::vector<BootOutlet> &outlets, double marginPercent);

} // namespace tbh::calc
