// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QRegularExpression>
#include <array>

namespace tbh::testing::pro8 {

using namespace Qt::StringLiterals;

// Independent oracle, transcribed from the checked compact reference in master
// §39.78, not generated from the JSON under test. Expansion supplies the exact
// factual signal names confirmed against the manufacturer Name column.
struct Reference {
    QStringView role;
    QStringView partNumber;
    int count;
    int page;
    QStringView signalsByPosition;
};

constexpr std::array references{
    Reference{u"A", u"4-1437290-1", 34, 4,
              u"IGN8 INJ1 INJ2 INJ3 INJ4 INJ5 INJ6 INJ7 INJ8 IGN7 "
              u"PGND 5VA D2 D4 D8 D6/turbo PGND IGN6 PGND DGND "
              u"D1/crank D3 D7 D5/turbo AUX9 IGN5 IGN4 IGN3 IGN2 IGN1 CAN1H/PC CAN1L/PC CAN2H CAN2L"},
    Reference{u"B", u"1473416-1", 26, 5,
              u"AUX1/heater AUX2/heater AUX3/heater AUX4/heater AUX5 AUX6 AUX7 12V DGND/flash USB-/flash "
              u"USB+/flash 5VA/flash AUX8 12V 12VSW K1 K2 W2VGND PGND W1IP W1VS W1RCAL W1VGND W2IP W2VS W2RCAL"},
    Reference{u"C", u"4-1437290-0", 34, 6,
              u"AUX10 AUX11 AUX12 AN7 AN10/2k2 HB1A HB2B HB3A HB2A AN1/MAP "
              u"AN3 AN5 AN8 AN11/2k2 AN13/1k AN15/330R HB3B AN2 AN4 AN6 "
              u"AN9/2k2 AN12/2k2 AN14/1k AN16/100R HB1B LIN 5VB 5VB AGND PGND PA1 PA2 PA3 PA4"},
};

inline QString expectedLabel(const QString &token)
{
    const auto key = token.section(u'/', 0, 0);
    const auto qualifier = token.section(u'/', 1, 1);
    static const QHash<QString, QString> named{
        {u"PGND"_s, u"Power GND"_s}, {u"DGND"_s, u"Digital GND"_s}, {u"AGND"_s, u"Analog GND"_s},
        {u"5VA"_s, u"+5V source A"_s}, {u"5VB"_s, u"+5V source B"_s},
        {u"12V"_s, u"+12V supply"_s}, {u"12VSW"_s, u"+12V switched"_s},
        {u"CAN1H"_s, u"CAN 1 high"_s}, {u"CAN1L"_s, u"CAN 1 low"_s},
        {u"CAN2H"_s, u"CAN 2 high"_s}, {u"CAN2L"_s, u"CAN 2 low"_s},
        {u"USB-"_s, u"USB D-"_s}, {u"USB+"_s, u"USB D+"_s}, {u"LIN"_s, u"LIN"_s},
    };
    static const QHash<QString, QString> stems{
        {u"IGN"_s, u"Ignition"_s}, {u"INJ"_s, u"Injector"_s}, {u"D"_s, u"Digital"_s},
        {u"AUX"_s, u"Auxiliary"_s}, {u"K"_s, u"Knock sensor"_s}, {u"AN"_s, u"Analog"_s},
        {u"HB"_s, u"H-bridge"_s}, {u"PA"_s, u"Precision analog"_s},
    };
    static const QHash<QString, QString> qualifiers{
        {u"turbo"_s, u"turbo"_s}, {u"crank"_s, u"crank"_s}, {u"PC"_s, u"PC comm"_s},
        {u"heater"_s, u"WBO heater"_s}, {u"flash"_s, u"flash drive"_s}, {u"MAP"_s, u"MAP"_s},
        {u"2k2"_s, u"2k2 pull"_s}, {u"1k"_s, u"1k pull"_s}, {u"330R"_s, u"330R pull"_s},
        {u"100R"_s, u"100R pull"_s},
    };
    static const QRegularExpression wideband(u"^W([12])(IP|VS|VGND|RCAL)$"_s);
    static const QRegularExpression channel(u"^([A-Z]+)([0-9]+[AB]?)$"_s);
    QString label = named.value(key);
    if (const auto match = wideband.match(key); match.hasMatch())
        label = u"WBO %1 %2 (LSU 4.9)"_s.arg(match.captured(1), match.captured(2));
    else if (const auto numbered = channel.match(key); label.isEmpty() && numbered.hasMatch()
             && stems.contains(numbered.captured(1)))
        label = stems.value(numbered.captured(1)) + u' ' + numbered.captured(2);
    if (label.isEmpty() || (!qualifier.isEmpty() && !qualifiers.contains(qualifier))) return {};
    if (!qualifier.isEmpty()) label += u" (%1)"_s.arg(qualifiers.value(qualifier));
    return label;
}

} // namespace tbh::testing::pro8
