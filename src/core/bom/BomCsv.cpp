// SPDX-License-Identifier: GPL-3.0-or-later
#include "bom/BomCsv.h"

#include <QCoreApplication>
#include <QLocale>
#include <algorithm>

namespace tbh::bom {

namespace {
// Translation context for this file (picked up by lupdate).
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::bom::BomCsv)
};
} // namespace

namespace {

QString field(const QString &value)
{
    if (value.contains(QLatin1Char(',')) || value.contains(QLatin1Char('"')) || value.contains(QLatin1Char('\n'))
        || value.contains(QLatin1Char('\r'))) {
        QString escaped = value;
        escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QLatin1Char('"') + escaped + QLatin1Char('"');
    }
    return value;
}

QString row(const QStringList &fields)
{
    QStringList escaped;
    for (const QString &f : fields)
        escaped.append(field(f));
    return escaped.join(QLatin1Char(',')) + QStringLiteral("\r\n");
}

QString number(double value, int decimals)
{
    QString text = QLocale::c().toString(value, 'f', decimals);
    if (text.contains(QLatin1Char('.'))) {
        while (text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(QLatin1Char('.')))
            text.chop(1);
    }
    return text;
}

QString length(double mm, Units units)
{
    return number(mmToUnits(mm, units), units == Units::Inches ? 2 : 1);
}

QString gauge(const Gauge &g)
{
    return number(g.value, 3) + (g.system == GaugeSystem::Awg ? QStringLiteral(" AWG") : QStringLiteral(" mm2"));
}

QString partNumberOrNone(const QString &pn)
{
    return pn.isEmpty() ? Tr::tr("(no part number)") : pn;
}

QString categoryName(PartCategory c)
{
    switch (c) {
    case PartCategory::Connector:
        return Tr::tr("Connector");
    case PartCategory::Backshell:
        return Tr::tr("Backshell");
    case PartCategory::Boot:
        return Tr::tr("Connector boot");
    case PartCategory::Terminal:
        return Tr::tr("Terminal");
    case PartCategory::Seal:
        return Tr::tr("Seal");
    case PartCategory::CavityPlug:
        return Tr::tr("Cavity plug");
    case PartCategory::Splice:
        return Tr::tr("Splice");
    case PartCategory::Label:
        return Tr::tr("Label");
    case PartCategory::Tie:
        return Tr::tr("Tie / strain relief");
    }
    return {};
}

QString sectionTitle(CsvSection section)
{
    switch (section) {
    case CsvSection::Wires:
        return Tr::tr("Wire");
    case CsvSection::CutList:
        return Tr::tr("Cut list");
    case CsvSection::Cables:
        return Tr::tr("Cables");
    case CsvSection::Sleeving:
        return Tr::tr("Sleeving");
    case CsvSection::Parts:
        return Tr::tr("Parts");
    case CsvSection::Extras:
        return Tr::tr("Other items");
    case CsvSection::BundleFillers:
        return Tr::tr("Bundle Fillers");
    case CsvSection::FillerPurchases:
        return Tr::tr("Filler stock purchasing totals");
    }
    return {};
}

} // namespace

QString cableKindName(CableLine::Kind kind)
{
    return kind == CableLine::Kind::Cable ? Tr::tr("Cable") : Tr::tr("Shield braid");
}

QString cutLineCableText(const CutLine &line)
{
    if (line.shield && !line.cables.isEmpty())
        return Tr::tr("%1 shield").arg(line.cables.front());
    return line.cables.join(QStringLiteral(", "));
}

QString sectionFileName(CsvSection section)
{
    switch (section) {
    case CsvSection::Wires:
        return QStringLiteral("wires");
    case CsvSection::CutList:
        return QStringLiteral("cut-list");
    case CsvSection::Cables:
        return QStringLiteral("cables");
    case CsvSection::Sleeving:
        return QStringLiteral("sleeving");
    case CsvSection::Parts:
        return QStringLiteral("parts");
    case CsvSection::Extras:
        return QStringLiteral("other-items");
    case CsvSection::BundleFillers:
        return QStringLiteral("bundle-fillers");
    case CsvSection::FillerPurchases:
        return QStringLiteral("filler-purchases");
    }
    return {};
}

QString sectionToCsv(const Bom &bom, CsvSection section, Units units, CsvFormat format)
{
    const QString u = unitsSymbol(units);
    const bool detailed = format == CsvFormat::Detailed;
    const auto cutHeader = (detailed ? Tr::tr("Cut length (%1)") : Tr::tr("Length (%1)")).arg(u);
    const auto purchaseHeader = (detailed ? Tr::tr("Purchase length incl. waste (%1)") : Tr::tr("Length with waste (%1)")).arg(u);
    QString csv;
    switch (section) {
    case CsvSection::Wires: {
        QStringList header{Tr::tr("Color"), Tr::tr("Stripe"), Tr::tr("Gauge"), Tr::tr("Wire type"), Tr::tr("Pieces"),
            cutHeader, purchaseHeader, Tr::tr("Pieces without length")};
        if (detailed) header << Tr::tr("Purchase waste (%1)").arg(u);
        csv += row(header);
        for (const WireLine &w : bom.wires) {
            QStringList values{w.baseColor, w.stripeColor, gauge(w.gauge), w.wireTypeName.isEmpty() ? w.wireTypeId : w.wireTypeName,
                QString::number(w.pieces), length(w.lengthMm, units), length(w.lengthWithWasteMm, units), QString::number(w.piecesWithoutLength)};
            if (detailed) values << length(w.lengthWithWasteMm - w.lengthMm, units);
            csv += row(values);
        }
        break;
    }
    case CsvSection::CutList: {
        QStringList header{Tr::tr("Circuit ID"), Tr::tr("Wire"), Tr::tr("End A"), Tr::tr("End B"), Tr::tr("Color"), Tr::tr("Stripe"),
            Tr::tr("Gauge"), Tr::tr("Wire type"), Tr::tr("Cable"), Tr::tr("Cut length (%1)").arg(u), Tr::tr("Note")};
        if (detailed) header << Tr::tr("Base (%1)").arg(u) << Tr::tr("End allowances (%1)").arg(u)
            << Tr::tr("Service loop (%1)").arg(u) << Tr::tr("Cut adder (%1)").arg(u) << Tr::tr("Twist (%1)").arg(u)
            << Tr::tr("Rounding (%1)").arg(u);
        csv += row(header);
        for (const CutLine &c : bom.cutList) {
            const auto component = [&](double mm) { return c.cutMm && !c.overridden ? length(mm, units) : QString(); };
            QString note = !c.cutMm ? Tr::tr("not routed") : (c.overridden ? Tr::tr("manual length") : QString());
            if (detailed && c.cutMm && !c.overridden) {
                if (c.geometricLayUsed) note = Tr::tr("geometric take-up");
                if (c.layFallback) note += (note.isEmpty() ? QString() : QStringLiteral(", ")) + Tr::tr("flat twist fallback");
            }
            QStringList values{c.circuitId, c.name, c.endA, c.endB, c.baseColor, c.stripeColor, gauge(c.gauge), c.wireTypeName,
                cutLineCableText(c), c.cutMm ? length(*c.cutMm, units) : QString(),note};
            if (detailed) values << component(c.baseMm) << component(c.endAllowanceMm) << component(c.serviceLoopMm)
                << component(c.cutAdderMm) << component(c.twistMm) << component(c.roundingMm);
            csv += row(values);
        }
        break;
    }
    case CsvSection::Cables:
        csv += row({Tr::tr("Kind"), Tr::tr("Part number"), Tr::tr("Pieces"), cutHeader, purchaseHeader, Tr::tr("Pieces without length"), Tr::tr("Used at")});
        for (const CableLine &c : bom.cables)
            csv += row({cableKindName(c.kind), partNumberOrNone(c.partNumber), QString::number(c.pieces),
                        length(c.lengthMm, units), length(c.lengthWithWasteMm, units),
                        QString::number(c.piecesWithoutLength), c.references.join(QStringLiteral("; "))});
        break;
    case CsvSection::Sleeving:
        csv += row({Tr::tr("Type"), Tr::tr("Size"), Tr::tr("Pieces"), cutHeader, purchaseHeader});
        for (const SleevingLine &s : bom.sleeving) {
            QString size = s.known ? s.sizeLabel : Tr::tr("(not in library)");
            if (s.rolls) size += s.rollsEstimated ? Tr::tr(" — %1 roll(s) estimated").arg(*s.rolls) : Tr::tr(" — %1 roll(s)").arg(*s.rolls);
            if (s.piecesWithoutLength) size += Tr::tr(" — %1 unresolved quantity(s); partial totals").arg(s.piecesWithoutLength);
            csv += row({s.family, size, QString::number(s.pieces), length(s.lengthMm, units), length(s.lengthWithWasteMm, units)});
        }
        break;
    case CsvSection::Parts:
        csv += row({Tr::tr("Category"), Tr::tr("Part number"), Tr::tr("Description"), Tr::tr("Quantity"), Tr::tr("Used at")});
        for (const PartLine &p : bom.parts)
            csv += row({categoryName(p.category), partNumberOrNone(p.partNumber), p.description,
                        QString::number(p.quantity), p.references.join(QStringLiteral("; "))});
        break;
    case CsvSection::BundleFillers:
        csv += row({Tr::tr("Branch"),Tr::tr("Part number"),Tr::tr("Ordering designation"),Tr::tr("Color"),Tr::tr("Gauge"),
            Tr::tr("Insulated OD (%1)").arg(u),Tr::tr("Layer"),Tr::tr("Quantity"),Tr::tr("Individual cut (%1)").arg(u),
            Tr::tr("Total (%1)").arg(u),Tr::tr("Cost"),Tr::tr("Filler IDs / slots")});
        for(const auto &line:bom.fillers) {
            const auto &m=line.material;const auto &e=m.element;
            csv+=row({line.branch,e.partNumber,e.article.value(u"orderingDesignation").toString(),e.color,e.article.value(u"gauge").toString(),
                number(mmToUnits(e.odMm,units),4),QString::number(m.layer),QString::number(m.quantity),
                number(mmToUnits(m.cutMm,units),4),number(mmToUnits(m.totalMm,units),4),
                e.costPerMetre?number(m.totalMm/1000 * *e.costPerMetre,2):QString(),m.locations.join(QStringLiteral(", "))});
        }
        break;
    case CsvSection::FillerPurchases:
        csv+=row({Tr::tr("Exact part number"),Tr::tr("Manufacturer"),Tr::tr("Electrical with waste (%1)").arg(u),
            Tr::tr("Filler including trim (%1)").arg(u),Tr::tr("Combined purchasing (%1)").arg(u),
            Tr::tr("Available (%1)").arg(u),Tr::tr("Shortage (%1)").arg(u),Tr::tr("Known cost")});
        for(const auto &purchase:bom.fillerPurchases) {
            const double total=purchase.electricalMm+purchase.fillerMm;
            csv+=row({purchase.partNumber,purchase.manufacturer,number(mmToUnits(purchase.electricalMm,units),4),
                number(mmToUnits(purchase.fillerMm,units),4),number(mmToUnits(total,units),4),
                purchase.availableMm?number(mmToUnits(*purchase.availableMm,units),4):QString(),
                purchase.availableMm?number(mmToUnits(std::max(0.0,total-*purchase.availableMm),units),4):QString(),
                purchase.costPerMetre?number(total/1000 * *purchase.costPerMetre,2):QString()});
        }
        break;
    case CsvSection::Extras:
        csv += row({Tr::tr("Part number"), Tr::tr("Description"), Tr::tr("Quantity"), Tr::tr("Unit"), Tr::tr("Notes")});
        for (const BomExtra &e : bom.extras)
            csv += row({e.partNumber, e.description, number(e.quantity, 3), e.unit, e.notes});
        break;
    }
    return csv;
}

QString bomToCsv(const Bom &bom, Units units, CsvFormat format)
{
    QString csv;
    for (CsvSection section : kCsvSections) {
        if (!csv.isEmpty())
            csv += QStringLiteral("\r\n");
        csv += row({sectionTitle(section)});
        csv += sectionToCsv(bom, section, units, format);
    }
    return csv;
}

} // namespace tbh::bom
