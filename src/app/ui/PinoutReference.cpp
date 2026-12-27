// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/PinoutReference.h"
#include "model/ConnectorCatalog.h"
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QSet>

namespace tbh::app {
namespace {
class Tr {
    Q_DECLARE_TR_FUNCTIONS(tbh::app::PinoutReference)
};

const QJsonObject &references()
{
    static const auto entries = [] {
        QFile file(QStringLiteral(":/catalog/pinout-references.json"));
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject{};
        return QJsonDocument::fromJson(file.readAll()).object();
    }();
    return entries;
}

bool validPoints(const QJsonArray &points, qsizetype minimum)
{
    if (points.size() < minimum || points.size() > 999) return false;
    for (const auto &p : points) {
        const double x = p.toObject().value(u"x").toDouble(-1);
        const double y = p.toObject().value(u"y").toDouble(-1);
        if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1)) return false;
    }
    return true;
}

bool validMap(const QJsonObject &face, const QJsonArray &labels)
{
    const auto points = face.value(u"cavities").toArray();
    const auto direction = face.value(u"view").toString();
    if (points.size() != labels.size() || !validPoints(points, 1)
        || (direction != u"wire-entry" && direction != u"mating")
        || face.value(u"keying").toString().trimmed().isEmpty()) return false;
    for (const auto field : {u"outline", u"insertOutline", u"keyOutline"})
        if (face.contains(field) && !validPoints(face.value(field).toArray(), 3)) return false;
    QSet<QString> seen;
    for (const auto &point : points) {
        const auto label = point.toObject().value(u"label").toString();
        if (label.isEmpty() || !labels.contains(label) || seen.contains(label)) return false;
        seen.insert(label);
    }
    return true;
}

QJsonObject withContactProfile(QJsonObject face, const QJsonObject &profile, const QJsonObject &part)
{
    const auto byLabel = profile.value(u"classesByLabel").toObject();
    const auto classes = profile.value(u"classes").toObject();
    const auto source = profile.value(u"source").toString();
    if (byLabel.isEmpty() || !source.startsWith(u"https://")) return face;

    QJsonArray plotted;
    QHash<QString, int> counts;
    const auto points = face.value(u"cavities").toArray();
    for (const auto &point : points) {
        auto cavity = point.toObject();
        const auto size = byLabel.value(cavity.value(u"label").toString()).toString();
        const auto contact = classes.value(size).toObject();
        const double diameter = contact.value(u"diameterMaxMm").toDouble();
        const double relativeRadius = contact.value(u"displayRadius").toDouble(diameter / 2);
        if (size.isEmpty() || !(relativeRadius > 0 && relativeRadius < 100)) return face;
        cavity[u"contactSize"] = size;
        cavity[u"contactType"] = contact.value(u"type");
        const auto gender = part.value(u"contacts").toString(contact.value(u"gender").toString());
        if (!gender.isEmpty()) cavity[u"contactGender"] = gender;
        cavity[u"contactDiameterMaxMm"] = contact.value(u"diameterMaxMm");
        cavity[u"contactWidthMm"] = contact.value(u"widthMm");
        cavity[u"contactMaxA"] = contact.value(u"individualMaxA");
        cavity[u"contactEvidenceUrl"] = source;
        cavity[u"displayRadius"] = relativeRadius;
        cavity[u"contactSymbol"] = QStringLiteral("proportional");
        plotted.append(cavity);
        ++counts[size];
    }
    const auto details = part.value(u"details").toObject();
    auto declared = details.value(u"publishedCountsByContactSize").toObject();
    if (declared.isEmpty()) declared = details.value(u"contactSizeCounts").toObject();
    for (auto it = declared.constBegin(); it != declared.constEnd(); ++it)
        if (counts.value(it.key().section(u' ', 0, 0)) != it.value().toInt()) return face;
    auto enriched = face;
    enriched[u"cavities"] = plotted;
    if (!pinoutContactClassesMatch(enriched, byLabel)) return face;
    enriched[u"contactSizingSource"] = source;
    return enriched;
}
} // namespace

bool pinoutContactClassesMatch(const QJsonObject &face, const QJsonObject &classesByLabel)
{
    const auto cavities = face.value(u"cavities").toArray();
    if (cavities.isEmpty() || cavities.size() != classesByLabel.size()) return false;
    QSet<QString> seen;
    for (const auto &value : cavities) {
        const auto point = value.toObject();
        const auto label = point.value(u"label").toString();
        const auto size = point.value(u"contactSize").toString();
        if (seen.contains(label) || size.isEmpty() || classesByLabel.value(label) != size) return false;
        seen.insert(label);
    }
    return true;
}

PinoutReference pinoutReference(const QJsonObject &part)
{
    const auto verification = part.value(u"verification").toString();
    if (part.value(u"category").toString() != u"connectors"
        || (verification != u"source-backed" && verification != u"reviewed")
        || !connectorCatalogError(part).isEmpty()) return {};
    PinoutReference ref;
    const auto saved = part.value(u"physicalFaces").toArray();
    const auto labels = part.value(u"cavities").toArray();
    const int count = part.value(u"cavityCount").toInt(int(labels.size()));
    if (count < 1 || (part.contains(u"cavityCount") && !part.value(u"cavityCount").isDouble())
        || (part.contains(u"physicalFaces") && !part.value(u"physicalFaces").isArray())
        || (part.contains(u"cavities") && !part.value(u"cavities").isArray())) return {};
    if (!saved.isEmpty()) {
        if (count != labels.size()) return {};
        for (const auto &entry : saved) {
            const auto face = entry.toObject();
            const auto drawing = part.value(u"sources").toArray().at(face.value(u"sourceIndex").toInt()).toObject();
            if (!validMap(face, labels) || drawing.value(u"status").toString() == u"superseded"
                || drawing.value(u"authority").toString() != u"manufacturer") return {};
        }
        ref.kind = PinoutKind::Physical;
        ref.views = saved;
        ref.labels = labels;
        ref.source = part.value(u"sources").toArray().at(saved.first().toObject().value(u"sourceIndex").toInt()).toObject();
        return ref;
    }

    // A local definition always wins. No prefix, punctuation stripping, alias,
    // mate, shell-size or count fallback when looking up a reviewed reference.
    const auto &data = references();
    const auto pn = part.value(u"partNumber").toString();
    const auto item = data.value(u"parts").toObject().value(pn).toObject();
    if (item.isEmpty() || item.value(u"cavityCount").toInt() != count) return {};
    for (const auto key : {u"manufacturer", u"family", u"type", u"contacts", u"keyCode"})
        if (part.value(key) != item.value(key)) return {};

    const auto scope = item.value(u"scope").toObject();
    const auto details = part.value(u"details").toObject();
    for (auto it = scope.constBegin(); it != scope.constEnd(); ++it)
        if (details.value(it.key()) != it.value()) return {};
    const auto mode = item.value(u"mode").toString();
    if (mode == u"pole") {
        const auto termination = details.value(u"termination").toString();
        if (count != 1 || !details.value(u"integralContact").toBool()
            || termination != item.value(u"termination").toString()
            || details.value(u"gecPartNumber") != item.value(u"gecPartNumber")
            || poleTerminationLabel(termination).isEmpty()) return {};
        for (const auto &v : part.value(u"sources").toArray()) {
            const auto drawing = v.toObject();
            if (drawing.value(u"kind").toString() != u"drawing"
                || drawing.value(u"authority").toString() != u"manufacturer"
                || drawing.value(u"url") != item.value(u"url")
                || (!drawing.value(u"currentUrl").toString().isEmpty()
                    && drawing.value(u"currentUrl") != item.value(u"url"))
                || drawing.value(u"revision") != item.value(u"revision")
                || !drawing.value(u"status").toString().isEmpty()) continue;
            ref.kind = PinoutKind::Pole;
            ref.source = drawing;
            ref.termination = termination;
            return ref;
        }
        return {};
    }

    ref.source = item.value(u"source").toObject();
    ref.labels = item.value(u"labels").toArray();
    if (ref.labels.size() != count || (!labels.isEmpty() && labels != ref.labels)
        || !ref.source.value(u"url").toString().startsWith(u"https://")
        || ref.source.value(u"locator").toString().isEmpty()) return {};
    if (mode == u"labels") {
        ref.kind = PinoutKind::Labels;
        return ref;
    }
    const auto face = data.value(u"maps").toObject().value(item.value(u"map").toString()).toObject();
    if (!validMap(face, ref.labels)) return {};
    if (mode == u"face") {
        // Reuse the core's source, geometry, key and label checks on a temporary
        // object. The user's catalog and saved connector are never rewritten.
        auto view = face;
        view[QStringLiteral("sourceIndex")] = 0;
        const QJsonObject validation{{QStringLiteral("cavities"), ref.labels},
            {QStringLiteral("physicalFaces"), QJsonArray{view}},
            {QStringLiteral("sources"), QJsonArray{ref.source}}};
        if (!connectorCatalogError(validation).isEmpty()) return {};
        ref.kind = PinoutKind::Physical;
    } else if (mode == u"insert") {
        ref.kind = PinoutKind::Insert;
    } else return {};
    const auto profile = data.value(u"contactProfiles").toObject().value(item.value(u"contactProfile").toString()).toObject();
    const auto enriched = withContactProfile(face, profile, part);
    const auto sizeSource = enriched.value(u"contactSizingSource").toString();
    if (!sizeSource.isEmpty()) {
        auto supports = ref.source.value(u"corroboratingSources").toArray();
        supports.append(QJsonObject{{QStringLiteral("url"), sizeSource}});
        ref.source[u"corroboratingSources"] = supports;
    }
    ref.views.append(enriched);
    return ref;
}

QString pinoutFilterLabel(PinoutKind kind)
{
    switch (kind) {
    case PinoutKind::Physical: return Tr::tr("Verified face");
    case PinoutKind::Insert: return Tr::tr("Insert only");
    case PinoutKind::Pole: return Tr::tr("Single pole");
    case PinoutKind::Labels: return Tr::tr("Labels only");
    case PinoutKind::Logical: return Tr::tr("Logical positions");
    case PinoutKind::Device: return Tr::tr("Device-side reference");
    default: return Tr::tr("Unverified");
    }
}

QString pinoutActionLabel(PinoutKind kind)
{
    switch (kind) {
    case PinoutKind::Physical: return Tr::tr("Enlarge verified pinout");
    case PinoutKind::Insert: return Tr::tr("Enlarge insert reference");
    case PinoutKind::Pole: return Tr::tr("Enlarge single-pole diagram");
    case PinoutKind::Labels: return Tr::tr("Show documented labels");
    case PinoutKind::Logical: return Tr::tr("Show logical pin list");
    case PinoutKind::Device: return Tr::tr("Enlarge device view");
    default: return {};
    }
}

QString poleTerminationLabel(const QString &t)
{
    if (t == u"Pin-to-pin") return Tr::tr("Pin");
    if (t == u"Pin-to-thread" || t == u"Threaded") return Tr::tr("Threaded stud");
    if (t == u"Pin-to-lug") return Tr::tr("Lug");
    if (t == u"Tubular lug") return Tr::tr("Tubular lug");
    if (t == u"Stamped lug") return Tr::tr("Stamped lug");
    return {};
}
} // namespace tbh::app
