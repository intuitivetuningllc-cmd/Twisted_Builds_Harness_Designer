// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/CatalogCsv.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include "model/Queries.h"

#include "io/HarnessJson.h"
#include "io/PartsCsv.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonDocument>
#include <QSet>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <utility>

namespace tbh::io::catalog {
using namespace Qt::StringLiterals;
namespace {
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::io::catalog)
};

using V = ValueType;

const Type *typeOf(const QJsonObject &record)
{
    const QString type = record.value(u"type").toString();
    const QString category = record.value(u"category").toString();
    for (const Type &entry : types()) {
        if (type == QLatin1StringView(entry.name) && category == QLatin1StringView(entry.category))
            return &entry;
    }
    return nullptr;
}

QString text(const QJsonObject &object, const char *key)
{
    return object.value(QLatin1StringView(key)).toString();
}

QString jsonType(V type)
{
    switch (type) {
    case V::Number: return u"number"_s;
    case V::Integer: return u"integer"_s;
    case V::Array: return u"array"_s;
    case V::Object: return u"object"_s;
    case V::Boolean: return u"boolean"_s;
    case V::Url: return u"http-or-https-url"_s;
    case V::Text: return u"string"_s;
    }
    return {};
}

bool matches(V type, const QJsonValue &value)
{
    switch (type) {
    case V::Number: return value.isDouble() && std::isfinite(value.toDouble());
    case V::Integer: return matches(V::Number, value) && std::trunc(value.toDouble()) == value.toDouble();
    case V::Array: return value.isArray();
    case V::Object: return value.isObject();
    case V::Boolean: return value.isBool();
    case V::Url: return value.isString() && isWebUrl(value.toString());
    case V::Text: return value.isString();
    }
    return false;
}

QStringList tokens(const char *values)
{
    return QString::fromLatin1(values).split(u' ', Qt::SkipEmptyParts);
}

const Field sourceFields[] = {
    {"title", "Title"}, {"kind", "Kind", V::Text, "", "", "product datasheet drawing application tooling distributor test other"},
    {"authority", "Authority"}, {"documentNumber", "Document number"}, {"revision", "Revision"},
    {"publicationDate", "Publication date"}, {"url", "URL", V::Url}, {"currentUrl", "Current URL", V::Url},
    {"alternateUrls", "Alternate URLs", V::Array}, {"locator", "Page/table or section"},
    {"fields", "Fields supported", V::Array}, {"applicableVariants", "Applicable part numbers", V::Array},
    {"brandAliases", "Brand aliases", V::Array}, {"lastLinkCheck", "Last link check"},
    {"lastTechnicalReview", "Last technical review"},
    {"status", "Source status", V::Text, "", "", "unchecked reachable redirected blocked broken superseded conflict"},
    {"sha256", "SHA-256"}, {"notes", "Notes"}
};

const Field thermalFields[] = {
    {"method", "Test method"}, {"qualifier", "Qualifier"}, {"sourceIndex", "Zero-based source record index", V::Integer},
    {"deltaC", "Reduction (C)", V::Number}, {"bareC", "Unprotected temperature (C)", V::Number},
    {"protectedC", "Protected temperature (C)", V::Number}, {"sourceC", "Radiant source temperature (C)", V::Number},
    {"ambientC", "Ambient (C)", V::Number}, {"distanceMm", "Distance (mm)", V::Number},
    {"fluxWm2", "Radiant flux (W/m2)", V::Number}, {"airflowMs", "Airflow (m/s)", V::Number},
    {"durationS", "Duration (s)", V::Number}, {"loadA", "Powered current (A)", V::Number},
    {"uncertaintyC", "Uncertainty (C)", V::Number}, {"sample", "Sample geometry and stack"},
    {"measurementLocation", "Measurement location"}, {"notes", "Test conditions and limitations"}
};

const Field openingFields[] = {
    {"label", "Opening label"}, {"expandedIdMm", "Expanded ID (mm)", V::Number},
    {"recoveredIdMm", "Recovered ID (mm)", V::Number},
    {"recoveredNominalMm", "Nominal freely recovered opening (mm)", V::Number},
    {"recoveryTolerancePercent", "Nominal recovery tolerance (%)", V::Number},
    {"nominalIdMm", "Molded opening ID (mm)", V::Number},
    {"axis", "Opening axis"}, {"sourceIndex", "Drawing source index", V::Integer}
};

const Field barrelFields[] = {
    {"label", "Barrel label"}, {"wireFrom", "Wire from"}, {"wireTo", "Wire to"},
    {"wireCount", "Wire count", V::Integer}, {"insulationMinMm", "Insulation min (mm)", V::Number},
    {"insulationMaxMm", "Insulation max (mm)", V::Number}
};

const Field bootApplicationFields[] = {
    {"manufacturer", "Connector manufacturer"}, {"connector", "Exact connector"},
    {"mount", "Mounting method", V::Text, "", "", "direct backshell adapter modification unresolved"},
    {"basis", "Application evidence", V::Text, "", "", "manufacturer supplier conflict unresolved"},
    {"hardware", "Required hardware"}, {"notes", "Application conditions"},
    {"sourceIndex", "Application source index", V::Integer}
};

QJsonObject describe(const Field &field)
{
    return {{u"key"_s, QString::fromLatin1(field.key)}, {u"header"_s, QString::fromLatin1(field.header)},
            {u"type"_s, jsonType(field.type)}, {u"categories"_s, QJsonArray::fromStringList(tokens(field.categories))},
            {u"allowedValues"_s, QJsonArray::fromStringList(tokens(field.tokens))},
            {u"required"_s, field.required}, {u"description"_s, QString::fromLatin1(field.description)}};
}

template<size_t N>
QString validateObjects(const QJsonArray &values, const Field (&definitions)[N], const QString &label)
{
    for (qsizetype i = 0; i < values.size(); ++i) {
        if (!values.at(i).isObject())
            return Tr::tr("%1 entry %2 must be an object.").arg(label).arg(i + 1);
        const QJsonObject object = values.at(i).toObject();
        for (const Field &field : definitions) {
            const auto value = object.value(QLatin1StringView(field.key));
            const QStringList allowed = tokens(field.tokens);
            if (!value.isUndefined() && (!matches(field.type, value)
                || (!allowed.isEmpty() && !allowed.contains(value.toString()))))
                return Tr::tr("%1 entry %2 has an invalid %3 value.")
                    .arg(label).arg(i + 1).arg(QLatin1StringView(field.key));
        }
    }
    return {};
}

QString nativeKey(const Type &type, const QJsonObject &object)
{
    const QLatin1StringView array(type.nativeArray);
    if (array == u"wireTypes" || array == u"sleevings")
        return text(object, "id");
    if (array == u"bootParts") {
        const QJsonArray key{text(object, "manufacturer").trimmed().toCaseFolded(),
                             text(object, "partNumber").trimmed().toCaseFolded()};
        return QString::fromUtf8(QJsonDocument(key).toJson(QJsonDocument::Compact));
    }
    return text(object, "partNumber").trimmed();
}

QString nativeDisplay(const QJsonObject &object, const char *name)
{
    const QString value = text(object, name);
    if (!value.isEmpty())
        return value;
    const QLatin1StringView key(name);
    if (key == u"partNumber")
        return text(object, "id");
    if (key == u"description")
        return text(object, "name");
    return {};
}

QString cellText(const QJsonValue &value)
{
    if (value.isObject())
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    if (value.isArray())
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    if (value.isDouble())
        return QString::number(value.toDouble(), 'g', 17);
    if (value.isBool())
        return value.toBool() ? u"true"_s : u"false"_s;
    return value.toString();
}

QJsonValue parseCell(const Field &field, const QString &value)
{
    switch (field.type) {
    case V::Number:
    case V::Integer: {
        bool ok = false;
        const double number = value.toDouble(&ok);
        return ok && std::isfinite(number) ? QJsonValue(number) : QJsonValue();
    }
    case V::Object:
    case V::Array: {
        const QJsonDocument doc = QJsonDocument::fromJson(value.toUtf8());
        if (doc.isObject())
            return doc.object();
        if (doc.isArray())
            return doc.array();
        return {};
    }
    case V::Boolean:
        if (value == u"true")
            return true;
        if (value == u"false")
            return false;
        return {};
    case V::Text:
    case V::Url:
        return value;
    }
    return {};
}
} // namespace

const std::vector<Type> &types()
{
    static const std::vector<Type> result{
        {"wires-cables", "wire"}, {"wires-cables", "cable"}, {"wires-cables", "wire-type", "wireTypes"},
        {"connectors", "connector"}, {"connectors", "header"}, {"connectors", "housing", "connectorParts"},
        {"contacts-seals-plugs", "contact"}, {"contacts-seals-plugs", "connector-seal"}, {"contacts-seals-plugs", "cavity-plug"},
        {"contacts-seals-plugs", "secondary-lock"},
        {"contacts-seals-plugs", "terminal", "pinParts", "terminal"}, {"contacts-seals-plugs", "seal", "pinParts", "seal"},
        {"contacts-seals-plugs", "plug", "pinParts", "plug"},
        {"sleeving", "tubular-sleeve"}, {"sleeving", "expandable-sleeve"}, {"sleeving", "self-wrap-sleeve"},
        {"sleeving", "protective-sleeve"}, {"sleeving", "sleeving-size", "sleevings"},
        {"boots-backshells", "connector-boot"}, {"boots-backshells", "breakout-boot"}, {"boots-backshells", "backshell"},
        {"boots-backshells", "boot", "bootParts"}, {"boots-backshells", "terminal-cover"},
        {"heat-shrink", "shrink-tubing"},
        {"labels-markers", "continuous-label"}, {"labels-markers", "fixed-label"}, {"labels-markers", "marker"},
        {"tape-wrap", "tape"}, {"tape-wrap", "wrap"},
        {"lacing-ties", "lacing"}, {"lacing-ties", "tie"},
        {"crimp-terminations", "ring"}, {"crimp-terminations", "fork"}, {"crimp-terminations", "ferrule"},
        {"crimp-terminations", "crimp-splice"},
        {"splices-shield-terminations", "splice"}, {"splices-shield-terminations", "solder-splice"},
        {"splices-shield-terminations", "solder-sleeve"}, {"splices-shield-terminations", "shield-termination"},
        {"adhesives", "adhesive"}, {"mounting-hardware", "clamp"}, {"mounting-hardware", "mount"},
        {"mounting-hardware", "hardware"}, {"mounting-hardware", "tool"}, {"mounting-hardware", "consumable"}
    };
    return result;
}

const std::vector<Field> &fields()
{
    static const std::vector<Field> result{
        {"schemaVersion", "Schema version", V::Integer, "", "Current contract version is 1.", "", true},
        {"category", "Category", V::Text, "", "See the type registry.", "", true},
        {"type", "Type", V::Text, "", "Exact type token from the type registry.", "", true},
        {"manufacturer", "Manufacturer", V::Text, "", "Required for professional records."},
        {"partNumber", "Part number", V::Text, "", "Required for professional records. Preserve as text, including leading zeros."},
        {"family", "Family"}, {"description", "Description"}, {"material", "Material"}, {"color", "Color"},
        {"userLabel", "User label"}, {"applicationAliases", "Application aliases JSON", V::Array},
        {"manufacturerAliases", "Manufacturer aliases JSON", V::Array},
        {"verification", "Verification status", V::Text, "", "External imports cannot grant local verification.", "unreviewed source-backed reviewed conflict"},
        {"lifecycle", "Lifecycle status", V::Text, "", "", "active obsolete superseded unknown"},
        {"packVersion", "Catalog pack version"},
        {"locked", "Locked", V::Boolean}, {"purchaseUnit", "Purchase unit"},
        {"packageQuantity", "Package quantity", V::Number}, {"packageLengthMm", "Package length (mm)", V::Number},
        {"serviceMinC", "Minimum service temperature (C)", V::Number}, {"serviceMaxC", "Maximum service temperature (C)", V::Number},
        {"temperatureQualifier", "Temperature qualifier", V::Text, "", "Qualify continuous, transient or typical evidence in source terms."},
        {"installationC", "Installation temperature (C)", V::Number},
        {"weightG", "Weight (g per each)", V::Number}, {"linearWeightGm", "Linear weight (g per m)", V::Number},
        {"weightQualifier", "Weight qualifier", V::Text, "", "", "nominal maximum minimum typical"},
        {"nominalDiameterMm", "Nominal diameter (mm)", V::Number},
        {"applicationMinMm", "Application min OD (mm)", V::Number}, {"applicationMaxMm", "Application max OD (mm)", V::Number},
        {"expandedMm", "Expanded ID min (mm)", V::Number}, {"recoveredMm", "Recovered ID max (mm)", V::Number},
        {"wallMm", "Wall thickness (mm)", V::Number}, {"lengthMm", "Overall length (mm)", V::Number},
        {"widthMm", "Overall width (mm)", V::Number}, {"heightMm", "Overall height (mm)", V::Number},
        {"wireFrom", "Wire from"}, {"wireTo", "Wire to"},
        {"insulationMinMm", "Insulation min (mm)", V::Number}, {"insulationMaxMm", "Insulation max (mm)", V::Number},
        {"contacts", "Contacts", V::Text, "connectors", "", "male female none"},
        {"cavityCount", "Documented cavity count", V::Integer, "connectors", "Position count; does not establish exact cavity labels."},
        {"keyCode", "Manufacturer key code", V::Text, "connectors", "Exact documented key code; unlettered if the ordering table has no lettered key. Do not infer a default."},
        {"cavities", "Cavities", V::Array, "connectors"}, {"terminals", "Terminals", V::Array, "connectors"},
        {"seals", "Seals", V::Array, "connectors"}, {"plugs", "Plugs", V::Array, "connectors"},
        {"compatibleMates", "Compatible mating parts JSON", V::Array, "connectors",
            "Exact manufacturer, partNumber, kind (connector or header), sourceIndex and optional notes."},
        {"physicalFaces", "Documented physical faces JSON", V::Array, "connectors",
            "Drawing-derived normalized outline, insert, keying and labeled cavity coordinates; view and sourceIndex required."},
        {"bootKind", "Boot kind", V::Text, "boots-backshells", "", "straight 45-degree 70-degree 90-degree t-breakout y-breakout multi-leg inline-transition"},
        {"compatibleConnectors", "Compatible connectors", V::Array, "boots-backshells contacts-seals-plugs"},
        {"openings", "Openings", V::Array, "boots-backshells", "Objects with label, expandedIdMm and recoveredIdMm; diameters in mm."},
        {"adhesive", "Adhesive type"}, {"construction", "Construction"},
        {"optical", "Optical property", V::Text, "heat-shrink", "", "clear opaque translucent"},
        {"walls", "Wall count", V::Integer, "heat-shrink"},
        {"axialChange", "Axial length change (%)", V::Number, "heat-shrink sleeving"},
        {"conductorCount", "Conductor count", V::Integer, "wires-cables"},
        {"shieldType", "Shield type", V::Text, "wires-cables splices-shield-terminations"},
        {"jacketMm", "Cable jacket OD (mm)", V::Number, "wires-cables splices-shield-terminations"},
        {"shieldMm", "Exposed shield OD (mm)", V::Number, "wires-cables splices-shield-terminations"},
        {"tapeWidthMm", "Tape width (mm)", V::Number, "tape-wrap lacing-ties"},
        {"tapeThicknessMm", "Tape thickness (mm)", V::Number, "tape-wrap"},
        {"overlapPercent", "Overlap (%)", V::Number, "tape-wrap"},
        {"breakStrengthN", "Break strength (N)", V::Number, "lacing-ties"},
        {"finish", "Finish"}, {"spacingMm", "Suggested spacing (mm)", V::Number, "lacing-ties"},
        {"studMm", "Stud hole diameter (mm)", V::Number, "crimp-terminations mounting-hardware"},
        {"barrel", "Barrel construction", V::Text, "crimp-terminations contacts-seals-plugs", "", "open closed"},
        {"barrels", "Barrels JSON", V::Array, "crimp-terminations", "Per-barrel conductor size range, wire count and insulation range."},
        {"wireCount", "Wire count", V::Integer, "crimp-terminations splices-shield-terminations"},
        {"insulated", "Insulated", V::Boolean, "crimp-terminations"}, {"plating", "Plating"},
        {"stripMm", "Strip length (mm)", V::Number, "crimp-terminations contacts-seals-plugs"},
        {"tooling", "Crimp tool and die", V::Array, "crimp-terminations contacts-seals-plugs"},
        {"applicationSpec", "Application specification"},
        {"printableWidthMm", "Printable width (mm)", V::Number, "labels-markers"},
        {"printableLengthMm", "Printable length (mm)", V::Number, "labels-markers"},
        {"printers", "Printer compatibility", V::Array, "labels-markers"},
        {"ribbons", "Ribbon compatibility", V::Array, "labels-markers"},
        {"resistance", "Heat and chemical resistance"},
        {"productUrl", "Manufacturer product URL", V::Url}, {"datasheetUrl", "Datasheet URL", V::Url},
        {"drawingNumber", "Drawing number"}, {"revision", "Document revision"}, {"sourceLocator", "Source locator"},
        {"sources", "Source records JSON", V::Array}, {"thermalTests", "Thermal tests JSON", V::Array},
        {"details", "Type details JSON", V::Object, "", "Extensible JSON object for additional documented fields."},
        {"notes", "Notes"},
        {"native", "Native record JSON", V::Object, "", "Required only for native types. Preserve IDs and unknown fields."}
    };
    return result;
}

bool applies(const Field &field, const QString &category)
{
    return category.isEmpty() || !*field.categories || tokens(field.categories).contains(category);
}

bool isWebUrl(const QString &text)
{
    const QUrl url(text, QUrl::StrictMode);
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty()
           && (url.scheme() == u"https" || url.scheme() == u"http");
}

QString fieldText(const QJsonValue &value) { return cellText(value); }
QJsonValue fieldValue(const Field &field, const QString &value) { return parseCell(field, value); }

QString recordError(const QJsonObject &record)
{
    const Type *type = typeOf(record);
    if (!type)
        return Tr::tr("Unknown category or type.");
    if (record.value(u"schemaVersion").toDouble() != schemaVersion)
        return Tr::tr("Unsupported catalog schema version.");
    for (auto it = record.constBegin(); it != record.constEnd(); ++it) {
        const auto &definitions = fields();
        const auto field = std::find_if(definitions.begin(), definitions.end(), [&](const Field &definition) {
            return it.key() == QLatin1StringView(definition.key);
        });
        if (field == definitions.end())
            return Tr::tr("Unsupported field %1. Move new attributes to Type details JSON.").arg(it.key());
        if (!applies(*field, text(record, "category")) || !matches(field->type, it.value()))
            return Tr::tr("Invalid value for %1.").arg(QLatin1StringView(field->header));
        if (it.value().isString() && it.value().toString().isEmpty())
            return Tr::tr("Omit empty values for %1.").arg(QLatin1StringView(field->header));
        const QStringList allowed = tokens(field->tokens);
        if (!allowed.isEmpty() && !allowed.contains(it.value().toString()))
            return Tr::tr("Invalid token for %1.").arg(QLatin1StringView(field->header));
        if ((field->type == V::Number || field->type == V::Integer) && it.value().toDouble() < 0
            && it.key() != u"serviceMinC" && it.key() != u"serviceMaxC" && it.key() != u"installationC"
            && it.key() != u"axialChange")
            return Tr::tr("%1 cannot be negative.").arg(QLatin1StringView(field->header));
    }
    if (!type->nativeArray) {
        if (text(record, "manufacturer").trimmed().isEmpty() || text(record, "partNumber").trimmed().isEmpty())
            return Tr::tr("Manufacturer and part number are required.");
        if (record.contains(u"native"))
            return Tr::tr("Native record JSON is only for native library types.");
    } else {
        const QJsonObject native = record.value(u"native").toObject();
        if (native.isEmpty() || nativeKey(*type, native).isEmpty()
            || (type->nativeKind && text(native, "kind") != QLatin1StringView(type->nativeKind)))
            return Tr::tr("The native record is missing its identity or has the wrong type.");
        for (auto it = record.constBegin(); it != record.constEnd(); ++it) {
            static const QSet<QString> nativeColumns{u"schemaVersion"_s, u"category"_s, u"type"_s,
                u"native"_s, u"manufacturer"_s, u"partNumber"_s, u"family"_s, u"description"_s, u"userLabel"_s};
            if (!nativeColumns.contains(it.key()))
                return Tr::tr("Store native changes in Native record JSON; the other columns are for professional records.");
        }
        for (const char *key : {"manufacturer", "partNumber", "family", "description"}) {
            if (record.contains(QLatin1StringView(key)) && text(record, key) != nativeDisplay(native, key))
                return Tr::tr("Native display columns must match Native record JSON. Clear the display cell or update both values.");
        }
        QString error;
        if (!deserializeLibrary(QJsonDocument(QJsonObject{{QString::fromLatin1(type->nativeArray), QJsonArray{native}}}).toJson(), &error))
            return error;
    }
    for (const auto &[low, high] : {std::pair{u"serviceMinC"_s, u"serviceMaxC"_s},
                                   std::pair{u"applicationMinMm"_s, u"applicationMaxMm"_s},
                                   std::pair{u"insulationMinMm"_s, u"insulationMaxMm"_s},
                                   std::pair{u"recoveredMm"_s, u"expandedMm"_s}}) {
        if (record.contains(low) && record.contains(high) && record.value(low).toDouble() > record.value(high).toDouble())
            return Tr::tr("%1 must be at or below %2.").arg(low, high);
    }
    if (record.value(u"keyCode").toString().contains(u"default"_s, Qt::CaseInsensitive))
        return Tr::tr("Use the exact manufacturer key code, without a default designation.");
    if (record.contains(u"cavityCount")) {
        const int count = record.value(u"cavityCount").toInt();
        const auto cavities = record.value(u"cavities").toArray();
        if (count < 1 || count > 999 || (!cavities.isEmpty() && cavities.size() != count))
            return Tr::tr("Documented cavity count must be 1–999 and agree with any cavity labels.");
    }
    const QJsonArray sources = record.value(u"sources").toArray();
    const QString sourceError = validateObjects(sources, sourceFields, Tr::tr("Source records"));
    if (!sourceError.isEmpty())
        return sourceError;
    for (const QJsonValue &source : sources) {
        for (const QJsonValue &url : source.toObject().value(u"alternateUrls").toArray()) {
            if (!url.isString() || !isWebUrl(url.toString()))
                return Tr::tr("Alternate source URLs must use HTTP or HTTPS.");
        }
    }
    const auto details = record.value(u"details").toObject();
    const auto backshells = details.value(u"requiredBackshells");
    if (!backshells.isUndefined()) {
        const auto ids = backshells.toArray();
        QSet<QString> used;
        if (record.value(u"type").toString() != u"connector-boot" || ids.isEmpty())
            return Tr::tr("Required backshells must name at least one exact catalog identity on a connector boot.");
        for (const auto &value : ids) {
            const auto id = value.toString();
            if (id.isEmpty() || used.contains(id))
                return Tr::tr("Required backshell identities must be nonempty and unique.");
            used.insert(id);
        }
    }
    const auto imageLinks = details.value(u"imageLinks");
    if (!imageLinks.isUndefined()) {
        if (!imageLinks.isArray() || imageLinks.toArray().size() > 32)
            return Tr::tr("Product image references must be an array of up to 32 links.");
        for (const auto &entry : imageLinks.toArray()) {
            const auto link = entry.toObject();
            const auto url = link.value(u"url").toString();
            const auto kind = link.value(u"kind").toString();
            const auto assurance = link.value(u"evidence").toString();
            const auto source = link.value(u"sourceIndex").toDouble(-1);
            const bool supportedKind = assurance == u"exact"
                && (kind == u"product-page" || kind == u"photo" || kind == u"drawing" || kind == u"cad");
            if (link.value(u"version").toDouble() != 1 || !isWebUrl(url) || !url.startsWith(u"https://")
                || (!supportedKind && !(assurance == u"representative" && kind == u"illustrative"))
                || source < 0 || source >= sources.size() || std::floor(source) != source)
                return Tr::tr("Product image references need a supported kind, an HTTPS URL and a valid evidence source.");
            const auto evidence = sources.at(int(source)).toObject();
            const auto scope = evidence.value(u"applicableVariants").toArray();
            if (!scope.contains(record.value(u"partNumber")))
                return Tr::tr("Product image evidence must name this exact manufacturer part number.");
            const auto status = evidence.value(u"status").toString();
            if (status == u"blocked" || status == u"broken" || status == u"conflict" || status == u"superseded")
                return Tr::tr("Product image references cannot use a blocked, conflicting or superseded source.");
        }
    }
    const QJsonArray tests = record.value(u"thermalTests").toArray();
    const QString thermalError = validateObjects(tests, thermalFields, Tr::tr("Thermal tests"));
    if (!thermalError.isEmpty())
        return thermalError;
    for (const QJsonValue &test : tests) {
        const QJsonValue index = test.toObject().value(u"sourceIndex");
        if (!index.isUndefined() && (index.toDouble() < 0 || index.toDouble() >= double(sources.size())))
            return Tr::tr("Thermal test source index is out of range.");
    }
    const auto openings = record.value(u"openings").toArray();
    const auto applications = details.value(u"bootApplications");
    if (!applications.isUndefined()) {
        if (text(record, "type") != u"connector-boot" || !applications.isArray())
            return Tr::tr("Boot applications must be an array on a connector boot.");
        if (const auto error = validateObjects(applications.toArray(), bootApplicationFields, Tr::tr("Boot applications"));
            !error.isEmpty())
            return error;
        for (const auto &entry : applications.toArray()) {
            const auto application = entry.toObject();
            const int source = application.value(u"sourceIndex").toInt(-1);
            if (source < 0 || source >= sources.size() || application.value(u"manufacturer").toString().trimmed().isEmpty()
                || application.value(u"connector").toString().trimmed().isEmpty()
                || application.value(u"mount").toString().isEmpty() || application.value(u"basis").toString().isEmpty())
                return Tr::tr("Each boot application requires an exact housing, method, evidence level and source.");
        }
    }
    if (const QString error = validateObjects(openings, openingFields, Tr::tr("Openings")); !error.isEmpty())
        return error;
    QSet<QString> labels;
    for (const auto &value : openings) {
        const QJsonObject opening = value.toObject();
        const QString label = opening.value(u"label").toString().trimmed().toCaseFolded();
        const auto expanded = opening.value(u"expandedIdMm");
        const auto recovered = opening.value(u"recoveredIdMm");
        const auto recoveredNominal = opening.value(u"recoveredNominalMm");
        const auto recoveryTolerance = opening.value(u"recoveryTolerancePercent");
        const auto nominal = opening.value(u"nominalIdMm");
        const auto source = opening.value(u"sourceIndex");
        if (label.isEmpty() || labels.contains(label)
            || (expanded.isDouble() && expanded.toDouble() <= 0)
            || (recovered.isDouble() && recovered.toDouble() <= 0)
            || (recoveredNominal.isDouble() && (recoveredNominal.toDouble() <= 0 || recovered.isDouble()))
            || (recoveryTolerance.isDouble() && (!recoveredNominal.isDouble() || recoveryTolerance.toDouble() < 0))
            || (nominal.isDouble() && nominal.toDouble() <= 0)
            || (nominal.isDouble() && (expanded.isDouble() || recovered.isDouble() || recoveredNominal.isDouble()))
            || (source.isDouble() && (source.toDouble() < 0 || source.toDouble() >= double(sources.size())))
            || (recovered.isDouble() && expanded.isDouble() && recovered.toDouble() > expanded.toDouble()))
            return Tr::tr("Opening labels must be distinct and diameters must be positive, with recovered no larger than expanded.");
        labels.insert(label);
    }
    if (const QString error = validateObjects(record.value(u"barrels").toArray(), barrelFields, Tr::tr("Barrels"));
        !error.isEmpty())
        return error;
    if (const QString error = connectorCatalogError(record); !error.isEmpty())
        return error;
    if (record.value(u"verification").toString() == u"reviewed" && sources.isEmpty()
        && !record.contains(u"productUrl") && !record.contains(u"datasheetUrl") && !record.contains(u"drawingNumber"))
        return Tr::tr("A reviewed record needs a technical source.");
    return {};
}

QString identity(const QJsonObject &record)
{
    QJsonArray key{text(record, "category"), text(record, "type")};
    const Type *type = typeOf(record);
    if (type && type->nativeArray) {
        key.append(nativeKey(*type, record.value(u"native").toObject()));
    } else {
        key.append(text(record, "manufacturer").trimmed().toCaseFolded());
        key.append(text(record, "partNumber").trimmed().toCaseFolded());
    }
    return QString::fromUtf8(QJsonDocument(key).toJson(QJsonDocument::Compact));
}

VerificationStatus verificationStatus(const QJsonObject &record)
{
    const auto status = record.value(u"verification").toString(u"unreviewed"_s);
    if (status == u"source-backed") return VerificationStatus::SourceBacked;
    if (status == u"reviewed") return VerificationStatus::LegacyReviewed;
    if (status == u"conflict") return VerificationStatus::Conflict;
    if (status == u"unreviewed") return VerificationStatus::Unreviewed;
    return VerificationStatus::Unknown;
}

std::vector<SourceProvenance> sourceProvenance(const QJsonObject &record)
{
    std::vector<SourceProvenance> sources;
    for (const auto &entry : record.value(u"sources").toArray()) {
        if (!entry.isObject()) continue;
        const auto doc = entry.toObject();
        SourceProvenance source{doc.value(u"title").toString(),doc.value(u"authority").toString(),
            doc.value(u"kind").toString(),doc.value(u"documentNumber").toString(),doc.value(u"revision").toString(),
            doc.value(u"publicationDate").toString(),doc.value(u"locator").toString(),doc.value(u"status").toString(),
            doc.value(u"lastTechnicalReview").toString(),doc.value(u"currentUrl").toString(),doc.value(u"url").toString(),{}, {}};
        for (const auto &field : doc.value(u"fields").toArray()) if (field.isString()) source.fields << field.toString();
        for (const auto &url : doc.value(u"alternateUrls").toArray()) if (url.isString()) source.alternateUrls << url.toString();
        sources.push_back(std::move(source));
    }
    return sources;
}

QJsonObject withUserLabel(const Library &library, QJsonObject record)
{
    const auto names = library.libraryExtra.value(u"catalogUserLabels").toObject();
    if (!names.isEmpty()) {
        const auto label = names.value(catalogReference(record));
        if (label.isString()) {
            if (label.toString().isEmpty()) record.remove(u"userLabel");
            else record[u"userLabel"] = label;
        }
    }
    return record;
}

void setUserLabel(Library &library, const QJsonObject &record, const QString &label)
{
    auto names = library.libraryExtra.value(u"catalogUserLabels").toObject();
    names[catalogReference(record)] = label;
    library.libraryExtra[u"catalogUserLabels"] = names;
}

QByteArray csvTemplate(const QString &category)
{
    QStringList headers;
    for (const Field &field : fields()) {
        if (applies(field, category))
            headers << QString::fromLatin1(field.header);
    }
    return writeCsvRow(headers);
}

QByteArray dataDictionary(const QString &category)
{
    QJsonArray typeList, fieldList, sources, thermal, openings, barrels;
    for (const Type &type : types()) {
        if (!category.isEmpty() && category != QLatin1StringView(type.category))
            continue;
        QJsonArray required{u"schemaVersion"_s, u"category"_s, u"type"_s};
        if (type.nativeArray) {
            required.append(u"native"_s);
        } else {
            required.append(u"manufacturer"_s);
            required.append(u"partNumber"_s);
        }
        typeList.append(QJsonObject{{u"category"_s, QString::fromLatin1(type.category)},
                                   {u"type"_s, QString::fromLatin1(type.name)},
                                   {u"nativeArray"_s, type.nativeArray ? QString::fromLatin1(type.nativeArray) : QString()},
                                   {u"requiredKeys"_s, required}});
    }
    for (const Field &field : fields()) {
        if (applies(field, category))
            fieldList.append(describe(field));
    }
    for (const Field &field : sourceFields)
        sources.append(describe(field));
    for (const Field &field : thermalFields)
        thermal.append(describe(field));
    for (const Field &field : openingFields)
        openings.append(describe(field));
    for (const Field &field : barrelFields)
        barrels.append(describe(field));
    return QJsonDocument(QJsonObject{{u"version"_s, schemaVersion}, {u"types"_s, typeList}, {u"fields"_s, fieldList},
                                     {u"sourceRecordFields"_s, sources}, {u"thermalTestFields"_s, thermal},
                                     {u"openingFields"_s, openings}, {u"barrelFields"_s, barrels}})
        .toJson(QJsonDocument::Indented);
}

QByteArray researchInstructions(const QString &category)
{
    return Tr::tr(
        "Populate the accompanying blank UTF-8 CSV using its exact headers and order. Return a CSV file, not Markdown.\n"
        "Any example under examples/ is fictional and is present only to demonstrate formatting.\n"
        "Schema version is %1. The accompanying JSON dictionary defines exact category and type tokens, columns and units.\n"
        "Create one row per exact orderable manufacturer and part number; preserve leading zeros and variant suffixes.\n"
        "Use primary manufacturer sources. Cite the exact SKU, document number, revision, page/table and URL when known.\n"
        "Leave unknown optional cells blank. Do not guess, infer ratings from raw materials, or extrapolate measured results.\n"
        "Separate service and installation temperatures and keep measured thermal protection with the test conditions.\n"
        "Use source-backed or unreviewed; only a human reviewer can mark an entry reviewed.\n"
        "Use decimal points and the stated units. JSON cells must contain valid JSON. Double quotes within quoted CSV cells.\n"
        "Use Text for part-number columns when opening in spreadsheet software. Preserve identifiers and multiline values.\n"
        "Use professional types for research. Native record JSON and native types are for existing application records.\n"
        "Template category: %2\n").arg(schemaVersion).arg(category.isEmpty() ? Tr::tr("All categories") : category).toUtf8();
}

std::optional<QByteArray> templateArchive(QString *error)
{
    ZipEntries entries;
    auto add = [&](const QString &name, const QString &category) {
        entries[name + u".csv"_s] = csvTemplate(category);
        entries[name + u"-schema.json"_s] = dataDictionary(category);
        entries[name + u"-ai-instructions.txt"_s] = researchInstructions(category);
    };
    add(u"master"_s, {});
    QSet<QString> categories;
    for (const Type &type : types()) {
        const QString category = QString::fromLatin1(type.category);
        if (!categories.contains(category)) {
            categories.insert(category);
            add(category, category);
        }
    }
    Library fixture;
    fixture.catalogParts.push_back({{u"schemaVersion"_s, schemaVersion}, {u"category"_s, u"sleeving"_s},
        {u"type"_s, u"protective-sleeve"_s}, {u"manufacturer"_s, u"Fictional test fixture"_s},
        {u"partNumber"_s, u"0001"_s}, {u"notes"_s, u"Test example only; do not use in a design."_s}});
    entries[u"examples/test-only.csv"_s] = exportCsv(fixture);
    return writeZip(entries, error);
}

std::vector<QJsonObject> records(const Library &library)
{
    std::vector<QJsonObject> result = library.catalogParts;
    const QJsonObject root = QJsonDocument::fromJson(serializeLibrary(library)).object();
    QSet<QString> seen;
    for (const Type &type : types()) {
        if (!type.nativeArray)
            continue;
        const QString name = QString::fromLatin1(type.nativeArray);
        if (seen.contains(name))
            continue;
        seen.insert(name);
        const auto entries = root.value(name).toArray();
        for (const QJsonValue &value : entries) {
            const QJsonObject native = value.toObject();
            const auto match = std::find_if(types().begin(), types().end(), [&](const Type &entry) {
                return entry.nativeArray && name == QLatin1StringView(entry.nativeArray)
                       && (!entry.nativeKind || text(native, "kind") == QLatin1StringView(entry.nativeKind));
            });
            if (match == types().end())
                continue;
            QJsonObject entry{{u"schemaVersion"_s, schemaVersion}, {u"category"_s, QString::fromLatin1(match->category)},
                              {u"type"_s, QString::fromLatin1(match->name)}, {u"native"_s, native}};
            for (const char *key : {"manufacturer", "partNumber", "family", "description"}) {
                const QString field = nativeDisplay(native, key);
                if (!field.isEmpty())
                    entry[QLatin1StringView(key)] = field;
            }
            result.push_back(std::move(entry));
        }
    }
    for (auto &record : result) record = withUserLabel(library, std::move(record));
    return result;
}

CatalogPresentation presentation(const Library &library)
{
    CatalogPresentation result;
    QMultiHash<QString, const QJsonObject *> byNumber;
    const auto key = [](const QJsonObject &part) {
        QString kind = text(part, "type");
        // The native connector library names cable-side housings "housing".
        // Keep headers separate; only the exact connector article is equivalent.
        if (kind == u"housing") kind = u"connector"_s;
        if (kind == u"terminal") kind = u"contact"_s;
        if (kind == u"seal") kind = u"connector-seal"_s;
        if (kind == u"plug") kind = u"cavity-plug"_s;
        return text(part, "category") + u'/' + kind + u'/'
            + text(part, "partNumber").trimmed().toCaseFolded();
    };
    for (const auto &part : library.catalogParts) byNumber.insert(key(part), &part);
    for (auto part : records(library)) {
        const QJsonObject *match = nullptr;
        if (part.contains(u"native") && !text(part, "partNumber").isEmpty() && !text(part, "manufacturer").isEmpty()) {
            for (const auto *candidate : byNumber.values(key(part))) {
                if (!catalogManufacturerMatches(*candidate, text(part, "manufacturer"))) continue;
                if (match) { match = nullptr; break; } // ambiguous exact article: preserve separate rows
                match = candidate;
            }
        }
        if (match) {
            result.nativeAlternatives[catalogReference(*match)].append(part);
        } else {
            result.rows.push_back(std::move(part));
        }
    }
    return result;
}

QByteArray exportCsv(const Library &library, const QString &category)
{
    QByteArray data = csvTemplate(category);
    for (const QJsonObject &record : records(library)) {
        if (!category.isEmpty() && text(record, "category") != category)
            continue;
        QStringList cells;
        for (const Field &field : fields()) {
            if (applies(field, category))
                cells << cellText(record.value(QLatin1StringView(field.key)));
        }
        data += writeCsvRow(cells);
    }
    return data;
}

std::optional<int> searchRelevance(const QJsonObject &record, const QString &query)
{
    const auto compact = [](QStringView value) {
        QString result;
        for (QChar c : value) {
            if (c.isLetterOrNumber())
                result += c;
        }
        return result.toCaseFolded();
    };
    QString needle = query.toCaseFolded();
    needle.replace(u',', u' ');
    needle = needle.simplified();
    if (needle.isEmpty())
        return 0;
    const QString key = compact(needle);
    const QString part = record.value(u"partNumber").toString().toCaseFolded();
    const QString family = record.value(u"family").toString().toCaseFolded();
    const QString number = compact(part);
    const QString make = record.value(u"manufacturer").toString().toCaseFolded();
    if (part == needle)
        return 0;
    if (record.value(u"category") == u"boots-backshells"_s) {
        const auto order = record.value(u"details").toObject().value(u"orderingDesignation").toString();
        if (!order.isEmpty() && compact(order) == key)
            return 1;
    }
    const auto wireDetails = record.value(u"details").toObject();
    // Published ordering cross-references identify an article without
    // changing its order number, variant or inventory identity.
    auto searchAliases = wireDetails.value(u"orderingAliases").toArray();
    // Older installed rows recorded published search names in applicationAliases.
    // Search both fields without promoting an owner label to an ordering number.
    const bool connector = record.value(u"category").toString() == u"connectors";
    if (connector) {
        for (const auto &alias : record.value(u"applicationAliases").toArray())
            if (!searchAliases.contains(alias)) searchAliases.append(alias);
    }
    for (const auto &alias : searchAliases) {
        const auto order = alias.toString().trimmed().toCaseFolded();
        // Match a complete connector alias before splitting a spaced ordering
        // number into a prefix and extra terms. Wire standards use their own rules.
        if (!order.isEmpty() && (order == needle
            || (connector && !key.isEmpty() && compact(order) == key))) return 1;
    }
    const bool wire = record.value(u"type").toString() == u"wire";
    const auto designation = wire ? wireOrderingDesignation(record).toCaseFolded() : QString();
    static const QRegularExpression standardWire(u"^(?:as|m)22759(?:/?(18|32)(?:-?[0-9]{2}(?:-?[0-9]{1,2})?)?)?$"_s);
    static const QRegularExpression gaugeTerm(u"(?:^| )([0-9]{1,2}) *(?:awg|ga)(?= |$)"_s);
    static const QRegularExpression shortNumber(u"^[0-9]{1,2}$"_s);
    static const QStringList wireColors{u"black"_s, u"brown"_s, u"red"_s, u"orange"_s, u"yellow"_s,
        u"green"_s, u"blue"_s, u"violet"_s, u"gray"_s, u"white"_s};
    auto wireTerms = needle.split(u' ', Qt::SkipEmptyParts);
    auto standardTerm = std::find_if(wireTerms.begin(), wireTerms.end(), [](const QString &term) {
        return standardWire.match(term).hasMatch();
    });
    int wireRank = 7;
    const bool standardQuery = standardTerm != wireTerms.end();
    if (standardQuery) {
        QString code = compact(*standardTerm);
        code.replace(0, code.startsWith(u"as") ? 2 : 1, u"m"_s);
        const QString orderCode = compact(designation);
        const bool familyOnly = code.size() <= 8;
        if (!wire || (!orderCode.startsWith(code) && !(familyOnly && compact(family) == code)))
            return std::nullopt;
        wireRank = orderCode == code ? 0 : familyOnly ? 3 : 4;
        wireTerms.erase(standardTerm);
    }
    const auto gaugeMatch = gaugeTerm.match(needle);
    if (gaugeMatch.hasMatch()) {
        const auto expected = parseGauge(gaugeMatch.captured(1));
        if (parseGauge(wireDetails.value(u"gauge").toString()) != expected)
            return std::nullopt;
        const auto gaugeWords = gaugeMatch.captured().simplified().split(u' ');
        for (const auto &word : gaugeWords)
            wireTerms.removeOne(word);
    }
    const auto stripeWord = wireTerms.indexOf(u"stripe"_s);
    const bool wireContext = wire && (standardQuery || gaugeMatch.hasMatch() || stripeWord >= 0
        || std::any_of(wireTerms.cbegin(), wireTerms.cend(), [](const QString &term) {
            return wireColors.contains(term) || term == u"tefzel" || term == u"etfe";
        }));
    if (wireContext) {
        const auto baseColor = wireDetails.value(u"primaryColor").toString(record.value(u"color").toString()).toCaseFolded();
        const auto stripe = wireDetails.value(u"stripeColor").toString().toCaseFolded();
        if (stripeWord >= 0) {
            const auto before = wireTerms.value(stripeWord - 1);
            const auto after = wireTerms.value(stripeWord + 1);
            const auto stripeColor = wireColors.contains(before) ? before : wireColors.contains(after) ? after : QString();
            if (stripe.isEmpty() || (!stripeColor.isEmpty() && stripeColor != stripe))
                return std::nullopt;
            wireTerms.removeAt(stripeWord);
            wireTerms.removeOne(stripeColor);
            wireTerms.removeAll(u"with"_s);
            for (const auto &term : wireTerms)
                if (wireColors.contains(term) && term != baseColor)
                    return std::nullopt;
        }
        QStringList fields{part, family, make, record.value(u"userLabel").toString(),
            record.value(u"description").toString(), record.value(u"material").toString(), designation};
        for (const auto &alias : record.value(u"applicationAliases").toArray())
            fields << alias.toString();
        for (const auto &term : wireTerms) {
            if (shortNumber.match(term).hasMatch()) {
                if (parseGauge(wireDetails.value(u"gauge").toString()) != parseGauge(term))
                    return std::nullopt;
            } else if (wireColors.contains(term) && (!baseColor.isEmpty() || !stripe.isEmpty())) {
                if (term != baseColor && term != stripe)
                    return std::nullopt;
            } else if (!std::any_of(fields.cbegin(), fields.cend(), [&](const QString &field) {
                return field.contains(term, Qt::CaseInsensitive);
            })) {
                return std::nullopt;
            }
        }
        return wireRank;
    }
    if (gaugeMatch.hasMatch() && wireTerms.isEmpty())
        return 7;
    // Interpret explicit keyed family searches before free-text matching so a
    // source note mentioning other keys cannot accidentally satisfy the filter.
    static const QRegularExpression sku(u"^(dtm|dtp|dt)(04|06)(0?[0-9]{1,2})([ps])([abcd])?(c015)?$"_s);
    const auto skuQuery = sku.match(key);
    if (skuQuery.hasMatch()) {
        const auto recordSku = sku.match(number);
        if (number == key) return 1;
        if (connector && recordSku.hasMatch()
            && recordSku.captured(1) == skuQuery.captured(1)
            && recordSku.captured(2) == skuQuery.captured(2)
            && recordSku.captured(3).toInt() == skuQuery.captured(3).toInt()
            && recordSku.captured(4) == skuQuery.captured(4))
            return 4; // related documented keys/modifications, after exact SKU
        return std::nullopt;
    }
    // A compact key filter is valid for one-letter/number keys and
    // "unlettered". Longer ordinary words such as keypad and keyboard
    // must continue through the application's alias search.
    static const QRegularExpression keyFilter(u"(?:^| )key(?: +|(?=unlettered(?: |$)|[a-z0-9](?: |$)))(unlettered|[a-z0-9]+)(?: |$)"_s);
    const auto explicitKey = keyFilter.match(needle);
    QString familyQuery = needle;
    if (explicitKey.hasMatch()) {
        if (!connector || record.value(u"keyCode").toString().toCaseFolded() != explicitKey.captured(1))
            return std::nullopt;
        familyQuery.replace(explicitKey.capturedStart(), explicitKey.capturedLength(), u" "_s);
    }
    const auto matchesIdentityTerms = [&](const QStringList &terms) {
        QStringList fields{make, family, part, record.value(u"userLabel").toString()};
        for (const auto field : {QStringView(u"manufacturerAliases"), QStringView(u"applicationAliases")})
            for (const auto &alias : record.value(field).toArray()) fields << alias.toString();
        return std::all_of(terms.begin(), terms.end(), [&](const QString &term) {
            const auto normalized = compact(term);
            return !normalized.isEmpty() && std::any_of(fields.begin(), fields.end(), [&](const QString &field) {
                return compact(field).contains(normalized);
            });
        });
    };
    // A contiguous family followed by zero starts an ordering number.
    // Keep the hyphen when supplied and accept optional manufacturer terms.
    // A spaced query such as "DTM 4" continues to select by cavity count.
    static const QRegularExpression orderingPrefix(u"^(dtm|dtp|dt)0[0-9a-z-]*$"_s);
    auto prefixTerms = familyQuery.simplified().split(u' ', Qt::SkipEmptyParts);
    const auto prefixTerm = std::find_if(prefixTerms.begin(), prefixTerms.end(),
        [&](const QString &term) { return orderingPrefix.match(term).hasMatch(); });
    if (prefixTerm != prefixTerms.end()) {
        const QString prefix = *prefixTerm;
        prefixTerms.erase(prefixTerm);
        const bool aliasMatches = std::any_of(searchAliases.cbegin(), searchAliases.cend(), [&](const auto &entry) {
            const auto order = entry.toString().trimmed().toCaseFolded();
            return !order.isEmpty() && (prefix.contains(u'-') ? order == prefix : compact(order) == prefix);
        });
        const bool ownNumberMatches = aliasMatches || (prefix.contains(u'-') ? part.startsWith(prefix) : number.startsWith(prefix));
        return ownNumberMatches && matchesIdentityTerms(prefixTerms) ? std::optional(2) : std::nullopt;
    }
    const auto native = record.value(u"native").toObject();
    auto cavities = record.value(u"cavities").toArray();
    if (cavities.isEmpty()) cavities = native.value(u"cavityLabels").toArray();
    const int count = record.value(u"cavityCount").toInt(int(cavities.size()));
    const QString contacts = record.value(u"contacts").toString(native.value(u"gender").toString());
    const QString contactCode = contacts == u"male" ? u"p"_s : contacts == u"female" ? u"s"_s : QString();
    const QString normalizedFamilyQuery = compact(familyQuery);
    static const QRegularExpression familyCount(u"^(dtm|dtp|dt)([0-9]{1,2})([ps])?$"_s);
    static const QRegularExpression reverseFamilyCount(u"^([0-9]{1,2})([ps]?)(dtm|dtp|dt)$"_s);
    auto forward = familyCount.match(normalizedFamilyQuery);
    auto reverse = reverseFamilyCount.match(normalizedFamilyQuery);
    QStringList extraTerms;
    if (!forward.hasMatch() && !reverse.hasMatch()) {
        // Also accept maker/alias terms alongside a compact or separated family/count.
        const auto terms = familyQuery.simplified().split(u' ', Qt::SkipEmptyParts);
        for (qsizetype i = 0; i < terms.size(); ++i) {
            const auto term = compact(terms[i]);
            forward = familyCount.match(term);
            reverse = reverseFamilyCount.match(term);
            if (forward.hasMatch() || reverse.hasMatch()) {
                extraTerms = terms;
                extraTerms.removeAt(i);
                break;
            }
            if (term != u"dt" && term != u"dtm" && term != u"dtp") continue;
            for (qsizetype j = 0; j < terms.size(); ++j) {
                if (j == i) continue;
                forward = familyCount.match(term + compact(terms[j]));
                if (!forward.hasMatch()) continue;
                extraTerms = terms;
                extraTerms.removeAt(std::max(i,j));
                extraTerms.removeAt(std::min(i,j));
                break;
            }
            if (forward.hasMatch()) break;
        }
    }
    if (forward.hasMatch() || reverse.hasMatch()) {
        const QString name = forward.hasMatch() ? forward.captured(1) : reverse.captured(3);
        const int wanted = (forward.hasMatch() ? forward.captured(2) : reverse.captured(1)).toInt();
        const QString contact = forward.hasMatch() ? forward.captured(3) : reverse.captured(2);
        if (connector && family.split(u' ', Qt::SkipEmptyParts).contains(name)
            && count == wanted && (contact.isEmpty() || contact == contactCode) && matchesIdentityTerms(extraTerms)) return 3;
        return std::nullopt;
    }
    if (explicitKey.hasMatch()) {
        if (normalizedFamilyQuery.isEmpty()) return 3;
        return compact(family).contains(normalizedFamilyQuery) || number.contains(normalizedFamilyQuery)
            ? std::optional(3) : std::nullopt;
    }
    if (!key.isEmpty()) {
        if (number == key)
            return 1;
        if (number.startsWith(key))
            return 2;
        if (compact(family) == key)
            return 3;
        for (const QString &word : family.simplified().split(u' ')) {
            if (compact(word).startsWith(key))
                return 4;
        }
        if (compact(family).contains(key))
            return 5;
        if (number.contains(key))
            return 6;
    }
    // Search vocabulary only. Do not change saved records or selector eligibility.
    const auto category = record.value(u"category").toString();
    const bool termination = category == u"crimp-terminations";
    const bool ring = termination && record.value(u"type").toString() == u"ring";
    const bool ringPhrase = key == u"ringterminal" || key == u"ringterminals"
        || key == u"terminalring" || key == u"terminalsring"
        || key == u"ringlug" || key == u"ringlugs" || key == u"lugring" || key == u"lugsring";
    if (ring && (ringPhrase || key == u"ring" || key == u"rings" || key == u"eyelet" || key == u"eyelets"))
        return 3;
    if (termination && (key == u"crimpterminal" || key == u"crimpterminals"))
        return 3;
    const auto matchesTerms = [&](const QString &value) {
        const QString folded = value.toCaseFolded();
        if (folded.contains(needle))
            return true;
        const auto terms = needle.split(u' ', Qt::SkipEmptyParts);
        return terms.size() > 1 && std::all_of(terms.begin(), terms.end(),
            [&](const QString &term) { return folded.contains(term); });
    };
    const QString identityText = make + u' ' + family + u' ' + part;
    if (matchesTerms(identityText))
        return 7;
    QStringList strong{make, family, part, record.value(u"userLabel").toString()};
    if (termination) {
        strong << u"crimp terminals"_s << record.value(u"description").toString()
               << record.value(u"details").toObject().value(u"studSize").toString();
        if (ring)
            strong << u"ring terminals"_s << u"ring lugs"_s << u"eyelets"_s << u"ring tongue"_s;
    }
    if (category == u"heat-shrink") {
        strong << record.value(u"construction").toString();
        // Only a documented lined article gets glue aliases. Two walls alone do not prove it.
        if (make == u"te connectivity" && part == u"nb12034001" && family == u"raychem atum"
            && record.value(u"description").toString().contains(u"adhesive-lined"_s, Qt::CaseInsensitive))
            strong << u"glueline"_s << u"glue lined"_s << u"adhesive lined"_s;
    }
    if (category == u"labels-markers" || category == u"heat-shrink") {
        const auto details=record.value(u"details").toObject();
        strong<<record.value(u"description").toString()<<record.value(u"color").toString()
              <<details.value(u"nominalSize").toString()<<details.value(u"teDescription").toString();
        if(details.value(u"nominalStockWidthMm").isDouble())
            strong<<QString::number(details.value(u"nominalStockWidthMm").toDouble())+QStringLiteral(" mm");
        // User shorthand (not an ordering code): apply to all exact family
        // records, including older/pinned snapshots without the alias.
        if(compact(family).contains(u"rt375"))strong<<QStringLiteral("SH RT-375");
    }
    for (const auto key : {QStringView(u"applicationAliases"), QStringView(u"manufacturerAliases")}) {
        for (const auto &alias : record.value(key).toArray())
            strong << alias.toString();
    }
    const auto terms = needle.split(u' ', Qt::SkipEmptyParts);
    if (std::all_of(terms.begin(), terms.end(), [&](const QString &term) {
            const QString normalized = compact(term);
            return !normalized.isEmpty() && std::any_of(strong.begin(), strong.end(), [&](const QString &field) {
                return compact(field).contains(normalized);
            });
        }))
        return 7;
    QString metadata = identityText;
    for (auto it = record.begin(); it != record.end(); ++it) {
        if (it.key() == u"packVersion") continue;
        if (it.value().isString())
            metadata += u' ' + it.value().toString();
        else if (it.value().isArray() || it.value().isObject())
            metadata += u' ' + fieldText(it.value());
    }
    // A source containing "wiring" and "terminals" is not a ring-terminal match.
    // Explicit part numbers, user labels and application aliases were considered above.
    if (ringPhrase) {
        static const QRegularExpression phrase(
            uR"(\b(?:ring\W+(?:terminals?|lugs?)|(?:terminals?|lugs?)\W+ring)\b)"_s,
            QRegularExpression::CaseInsensitiveOption);
        if (!metadata.contains(phrase))
            return std::nullopt;
    }
    return matchesTerms(metadata) ? std::optional(8) : std::nullopt;
}

Preview previewCsv(const QByteArray &data, const Library &library, bool personalNames)
{
    Preview preview;
    const auto table = readCsvRecords(data, &preview.error);
    if (table.empty()) {
        if (preview.error.isEmpty())
            preview.error = Tr::tr("The CSV has no header.");
        return preview;
    }
    std::vector<const Field *> columns;
    QSet<QString> headers;
    for (const QString &header : table.front().cells) {
        const QString name = header.trimmed();
        const auto &definitions = fields();
        const auto field = std::find_if(definitions.begin(), definitions.end(), [&](const Field &definition) {
            return name == QLatin1StringView(definition.header);
        });
        if (field == definitions.end() || headers.contains(name)) {
            preview.error = Tr::tr("Unsupported or duplicate column “%1”. No rows were imported.").arg(name);
            return preview;
        }
        columns.push_back(&*field);
        headers.insert(name);
    }
    for (const Field &f : fields()) {
        if (f.required && !headers.contains(QString::fromLatin1(f.header))) {
            preview.error = Tr::tr("Required column “%1” is missing.").arg(QLatin1StringView(f.header));
            return preview;
        }
    }
    QHash<QString, QJsonObject> existing;
    for (const QJsonObject &record : records(library))
        existing.insert(identity(record), record);
    QHash<QString, size_t> seen;
    for (size_t i = 1; i < table.size(); ++i) {
        const CsvRecord &source = table[i];
        Row row{source.line, Change::Invalid, {}, {}, {}};
        if (size_t(source.cells.size()) > columns.size()) {
            row.message = Tr::tr("Too many cells for the header.");
        } else {
            for (qsizetype j = 0; j < source.cells.size(); ++j) {
                const Field &field = *columns[size_t(j)];
                const QString &value = source.cells[j];
                if (!value.isEmpty())
                    row.incoming[QLatin1StringView(field.key)] = parseCell(field, value);
            }
            row.message = recordError(row.incoming);
        }
        if (row.message.isEmpty()) {
            const QString key = identity(row.incoming);
            row.existing = existing.value(key);
            // Factory and offline pack reviews carry technical revisions.
            // Preserve locally added search aliases on the same exact identity,
            // just as personal names are preserved. Ordinary CSV imports still
            // allow an explicit edit or removal of an alias.
            if(!personalNames&&!row.existing.isEmpty()&&!row.incoming.contains(u"native")) {
                for(const auto field:{u"applicationAliases"_s,u"manufacturerAliases"_s}) {
                    auto aliases=row.incoming.value(field).toArray();
                    for(const auto &alias:row.existing.value(field).toArray())
                        if(!aliases.contains(alias))aliases.append(alias);
                    if(!aliases.isEmpty())row.incoming[field]=aliases;
                }
            }
            const auto previous = seen.constFind(key);
            if (previous != seen.constEnd()) {
                Row &first = preview.rows[*previous];
                if (first.incoming == row.incoming && first.change != Change::Invalid) {
                    row.change = Change::Duplicate;
                    row.message = Tr::tr("Repeated identity and values in this file.");
                } else {
                    first.change = Change::Invalid;
                    first.message = Tr::tr("Different values for this identity appear in the same file. Resolve them before importing.");
                    row.message = first.message;
                }
            } else if (row.existing.isEmpty()) {
                row.change = Change::Add;
            } else {
                auto technicalIncoming = row.incoming;
                technicalIncoming.remove(u"userLabel");
                auto technicalExisting = row.existing;
                technicalExisting.remove(u"userLabel");
                const bool technicalMatch = technicalIncoming == technicalExisting
                    || (row.incoming.contains(u"native") && row.incoming.value(u"native") == row.existing.value(u"native"));
                row.replaceUserLabel = personalNames && headers.contains(u"User label"_s)
                    && row.incoming.value(u"userLabel").toString() != row.existing.value(u"userLabel").toString();
                row.userLabelOnly = technicalMatch && row.replaceUserLabel;
                if (technicalMatch && !row.replaceUserLabel) row.change = Change::Duplicate;
                else if (!row.userLabelOnly && row.existing.value(u"locked").toBool()) row.change = Change::Locked;
                else row.change = Change::Conflict;
                if (!personalNames) row.existing.remove(u"userLabel");
            }
            if (previous == seen.constEnd())
                seen.insert(key, preview.rows.size());
        }
        preview.rows.push_back(std::move(row));
    }
    return preview;
}

Preview previewPack(const QByteArray &data, const Library &library)
{
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    const QJsonObject root = doc.object();
    const QString version = root.value(u"catalogPackVersion").toString().trimmed();
    if (version.isEmpty() || !root.value(u"catalogParts").isArray())
        return {Tr::tr("A catalog pack needs catalogPackVersion and catalogParts."), {}, {}};
    for (const Type &type : types()) {
        if (type.nativeArray && root.contains(QLatin1StringView(type.nativeArray)))
            return {Tr::tr("Catalog packs cannot contain native library arrays."), {}, {}};
    }
    // Validate before converting to CSV so unknown JSON fields are never lost.
    for (const QJsonValue &value : root.value(u"catalogParts").toArray()) {
        if (!value.isObject() || value.toObject().contains(u"native"))
            return {Tr::tr("Catalog packs accept professional records only."), {}, {}};
        const QString error = recordError(value.toObject());
        if (!error.isEmpty())
            return {error, {}, {}};
    }
    auto incoming = deserializeLibrary(data, nullptr);
    if (!incoming)
        return {Tr::tr("The pack could not be read. Check its records and duplicate identities."), {}, {}};
    for (auto &part : incoming->catalogParts)
        part[u"packVersion"] = version;
    Preview preview = previewCsv(exportCsv(*incoming), library, false);
    preview.packVersion = version;
    return preview;
}

Library apply(const Library &library, const Preview &preview, const QList<int> &replaceLines)
{
    if (!preview.error.isEmpty())
        return library;
    Library nativeLibrary = library;
    nativeLibrary.catalogParts.clear();
    QJsonObject root = QJsonDocument::fromJson(serializeLibrary(nativeLibrary)).object();
    auto parts = library.catalogParts;
    QHash<QString, size_t> positions;
    positions.reserve(qsizetype(parts.size() + preview.rows.size()));
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto key = identity(parts[i]);
        if (!positions.contains(key)) positions.insert(key, i);
    }
    auto versions = library.catalogVersions;
    bool changed = false;
    for (const Row &row : preview.rows) {
        if (row.change != Change::Add && (row.change != Change::Conflict || !replaceLines.contains(row.line)))
            continue;
        QJsonObject input = row.incoming;
        const Type *type = typeOf(input);
        if (!type)
            continue;
        const QString key = identity(input);
        const auto at = positions.constFind(key);
        if (row.replaceUserLabel || (type->nativeArray && input.contains(u"userLabel"))) {
            setUserLabel(nativeLibrary, input, input.value(u"userLabel").toString());
            root[u"catalogUserLabels"] = nativeLibrary.libraryExtra.value(u"catalogUserLabels");
        }
        if (row.userLabelOnly) {
            changed = true;
            continue;
        }
        if (type->nativeArray) {
            const QString arrayName = QString::fromLatin1(type->nativeArray);
            QJsonArray entries = root.value(arrayName).toArray();
            const QJsonObject native = input.value(u"native").toObject();
            const QString id = nativeKey(*type, native);
            auto entry = std::find_if(entries.begin(), entries.end(), [&](const QJsonValue &v) {
                const QJsonObject previous = v.toObject();
                return (!type->nativeKind || text(previous, "kind") == QLatin1StringView(type->nativeKind))
                       && id == nativeKey(*type, previous);
            });
            if (entry == entries.end())
                entries.append(native);
            else
                *entry = native;
            root[arrayName] = entries;
        } else {
            const QString version = input.value(u"packVersion").toString();
            const QString predecessor = input.value(u"details").toObject().value(u"priorFactoryPackVersion").toString();
            if (!predecessor.isEmpty() && !versions.contains(predecessor)) versions.append(predecessor);
            if (!version.isEmpty() && !versions.contains(version)) versions.append(version);
            if (input.value(u"verification").toString() == u"reviewed")
                input[u"verification"] = u"source-backed"_s;
            if (at == positions.constEnd()) {
                positions.insert(key, parts.size());
                parts.push_back(std::move(input));
            } else {
                // Technical revisions cannot erase an existing legacy personal name.
                if (!row.replaceUserLabel && parts[*at].contains(u"userLabel"))
                    input[u"userLabel"] = parts[*at].value(u"userLabel");
                parts[*at] = std::move(input);
            }
        }
        changed = true;
    }
    if (!changed)
        return library;
    root.remove(u"catalogParts");
    auto updated = deserializeLibrary(QJsonDocument(root).toJson(), nullptr);
    if (!updated)
        return library;
    updated->catalogParts = std::move(parts);
    updated->catalogVersions = std::move(versions);
    if (!preview.packVersion.isEmpty() && !updated->catalogVersions.contains(preview.packVersion))
        updated->catalogVersions.append(preview.packVersion);
    return *updated;
}

} // namespace tbh::io::catalog
