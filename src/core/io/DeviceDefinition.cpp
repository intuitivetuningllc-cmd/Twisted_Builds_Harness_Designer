// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/DeviceDefinition.h"
#include "model/DiagnosticCode.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <initializer_list>
#include <utility>

namespace tbh::io {
namespace {

class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::io::DeviceDefinition) };

bool hasFields(const QJsonObject &object, std::initializer_list<QStringView> fields)
{
    if (object.size() != qsizetype(fields.size())) return false;
    for (const auto field : fields)
        if (!object.contains(field)) return false;
    return true;
}

QString requiredText(const QJsonObject &object, QStringView field)
{
    const QString value = object.value(field).toString();
    return value == value.trimmed() ? value : QString{};
}

} // namespace

std::optional<DeviceDefinition> readDeviceDefinition(const QByteArray &json, QString *error)
{
    if (error) error->clear();
    const auto fail = [&](const QString &message) -> std::optional<DeviceDefinition> {
        if (error) *error = message;
        return std::nullopt;
    };

    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return fail(withDiagnostic(DiagnosticCode::DeviceJson, Tr::tr("Invalid device definition JSON: %1").arg(parseError.errorString())));
    const auto root = document.object();
    const int schema = root.value(u"schemaVersion").toInt();
    if (schema != 1 && schema != deviceDefinitionSchemaVersion)
        return fail(withDiagnostic(DiagnosticCode::DeviceSchema, Tr::tr("Unsupported device definition schema version.")));
    auto rootFields = root;
    if (schema == 2) {
        for (const auto field : {u"aliases", u"installationWarning", u"orientationNote", u"documentation", u"coverageNote", u"legacyOnly", u"reviewOnly"})
            rootFields.remove(QString::fromUtf16(field));
    }
    if (!hasFields(rootFields, {u"schemaVersion", u"id", u"definitionVersion", u"manufacturer", u"name", u"source", u"connectors"}))
        return fail(withDiagnostic(DiagnosticCode::DeviceFields, Tr::tr("Unexpected or missing device definition fields.")));

    DeviceDefinition result;
    result.id = requiredText(root, u"id");
    result.definitionVersion = root.value(u"definitionVersion").toInt();
    result.manufacturer = requiredText(root, u"manufacturer");
    result.name = requiredText(root, u"name");
    if (root.contains(u"aliases") && !root.value(u"aliases").isArray())
        return fail(Tr::tr("Invalid device aliases."));
    for (const auto &value : root.value(u"aliases").toArray()) {
        const auto alias=value.toString();
        if(alias.isEmpty()||alias!=alias.trimmed()||result.aliases.contains(alias))
            return fail(Tr::tr("Invalid device aliases."));
        result.aliases << alias;
    }
    if(root.contains(u"documentation")&&!root.value(u"documentation").isArray())
        return fail(Tr::tr("Invalid device documentation."));
    for (const auto &value : root.value(u"documentation").toArray()) {
        const QUrl url(value.toString(), QUrl::StrictMode);
        if (!url.isValid() || url.scheme() != u"https" || url.host().isEmpty())
            return fail(Tr::tr("Invalid device documentation URL."));
        result.documentation << value.toString();
    }
    result.installationWarning = requiredText(root, u"installationWarning");
    result.orientationNote = requiredText(root, u"orientationNote");
    result.coverageNote = requiredText(root,u"coverageNote");
    result.legacyOnly = root.value(u"legacyOnly").toBool();
    if (root.contains(u"reviewOnly") && !root.value(u"reviewOnly").isBool())
        return fail(Tr::tr("Invalid device review state."));
    result.reviewOnly = root.value(u"reviewOnly").toBool();
    if (result.id.isEmpty() || result.definitionVersion < 1 || result.manufacturer.isEmpty() || result.name.isEmpty())
        return fail(withDiagnostic(DiagnosticCode::DeviceIdentity, Tr::tr("Invalid device definition identity or version.")));

    const auto source = root.value(u"source").toObject();
    if (!hasFields(source, {u"title", u"url", u"revision", u"revisionDate", u"sha256", u"housingPage", u"revisionPage"}))
        return fail(withDiagnostic(DiagnosticCode::DeviceSourceFields, Tr::tr("Unexpected or missing device source fields.")));
    const QString date = requiredText(source, u"revisionDate");
    result.source = {requiredText(source, u"title"), QUrl(requiredText(source, u"url"), QUrl::StrictMode),
                     requiredText(source, u"revision"), QDate::fromString(date, Qt::ISODate),
                     requiredText(source, u"sha256"), source.value(u"housingPage").toInt(),
                     source.value(u"revisionPage").toInt()};
    const auto &provenance = result.source;
    const bool undated = schema == 2 && date.isEmpty();
    static const QRegularExpression hashPattern(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    const bool validUrl = provenance.url.isValid() && provenance.url.scheme() == QStringLiteral("https") && !provenance.url.host().isEmpty();
    if (provenance.title.isEmpty() || (!validUrl && !(result.reviewOnly && provenance.url.isEmpty())) || provenance.revision.isEmpty()
        || (!undated && (!provenance.revisionDate.isValid() || provenance.revisionDate.toString(Qt::ISODate) != date))
        || (!hashPattern.match(provenance.sha256).hasMatch() && !(result.reviewOnly && provenance.sha256.isEmpty()))
        || provenance.housingPage < (result.reviewOnly?0:1) || provenance.revisionPage < (result.reviewOnly?0:1))
        return fail(withDiagnostic(DiagnosticCode::DeviceSourceIdentity, Tr::tr("Invalid device source document, revision, checksum or page reference.")));

    const auto connectors = root.value(u"connectors").toArray();
    if (connectors.isEmpty()) return fail(withDiagnostic(DiagnosticCode::DeviceNoHousing, Tr::tr("The device definition has no connectors.")));
    QSet<QString> roles;
    for (const auto &entry : connectors) {
        const auto object = entry.toObject();
        auto fields = object;
        if (schema == 2) {
            for (const auto field : {u"deviceFace", u"matePartNumber", u"wedgePartNumber", u"mateWedgePartNumber", u"providedWithDevice", u"housingSide", u"mateManufacturer", u"orderingDesignation"})
                fields.remove(QString::fromUtf16(field));
            if (result.reviewOnly) {
                fields.remove(QStringLiteral("unlabelledPositions"));
                fields.remove(QStringLiteral("referenceNote"));
            }
        }
        if (schema == 1 ? !hasFields(object, {u"role", u"housing", u"positionCount", u"functionPage", u"pins"})
                        : !hasFields(fields, {u"role", u"housing", u"positionCount", u"functionPage", u"pins", u"batteryStud"}))
            return fail(withDiagnostic(DiagnosticCode::DeviceHousingFields, Tr::tr("Unexpected or missing device connector fields.")));
        DeviceConnectorDefinition connector;
        connector.batteryStud = object.value(u"batteryStud").toBool();
        if(object.contains(u"providedWithDevice")&&!object.value(u"providedWithDevice").isBool())
            return fail(Tr::tr("Invalid device-supplied housing flag."));
        connector.providedWithDevice=object.value(u"providedWithDevice").toBool();
        connector.matePartNumber = requiredText(object, u"matePartNumber");
        connector.housingSide = requiredText(object,u"housingSide");
        connector.mateManufacturer = requiredText(object,u"mateManufacturer");
        connector.orderingDesignation = requiredText(object,u"orderingDesignation");
        connector.wedgePartNumber = requiredText(object, u"wedgePartNumber");
        connector.mateWedgePartNumber = requiredText(object, u"mateWedgePartNumber");
        connector.role = requiredText(object, u"role");
        if (connector.role.isEmpty() || (schema == 1 && (connector.role.size() != 1 || connector.role.front() < u'A' || connector.role.front() > u'Z'))
            || roles.contains(connector.role))
            return fail(withDiagnostic(DiagnosticCode::DeviceRepeatedRole, Tr::tr("Invalid or repeated device connector role: %1").arg(connector.role)));
        roles.insert(connector.role);

        const auto housing = object.value(u"housing").toObject();
        connector.housingManufacturer = requiredText(housing, u"manufacturer");
        connector.housingPartNumber = requiredText(housing, u"partNumber");
        if (!hasFields(housing, {u"manufacturer", u"partNumber"}) || (schema == 1 && (connector.housingManufacturer.isEmpty()
            || connector.housingPartNumber.isEmpty())))
            return fail(withDiagnostic(DiagnosticCode::DeviceHousingIdentity, Tr::tr("Invalid exact housing identity for connector %1.").arg(connector.role)));

        const int count = object.value(u"positionCount").toInt();
        connector.functionPage = object.value(u"functionPage").toInt();
        if (count < 1 || count > 999 || connector.functionPage < (result.reviewOnly?0:1))
            return fail(withDiagnostic(DiagnosticCode::DevicePositionCount, Tr::tr("Invalid position count or function page for connector %1.").arg(connector.role)));
        const auto pins = object.value(u"pins").toArray();
        connector.unlabelledPositions = object.value(u"unlabelledPositions").toInt(-1);
        if (!result.reviewOnly) connector.unlabelledPositions = 0;
        connector.referenceNote = requiredText(object, u"referenceNote");
        if (result.reviewOnly && (connector.unlabelledPositions < 0 || connector.unlabelledPositions > count
            || pins.size() != count - connector.unlabelledPositions))
            return fail(Tr::tr("The labelled and unlabelled device positions do not match the declared count."));
        const int labelledCount = count - connector.unlabelledPositions;
        connector.pins.resize(size_t(labelledCount));
        QSet<QString> labels;
        for (const auto &pinEntry : pins) {
            const auto pin = pinEntry.toObject();
            const int position = pin.value(u"position").toInt();
            auto function = requiredText(pin, u"baseFunction");
            const auto label = requiredText(pin, u"label");
            const auto color = requiredText(pin, u"wireColor");
            if(pin.contains(u"wireColor")&&color.isEmpty())
                return fail(Tr::tr("Invalid device wire color."));
            auto pinFields = pin;
            if (schema == 2) {
                pinFields.remove(QStringLiteral("wireColor"));
                pinFields.remove(QStringLiteral("direction"));
            }
            const auto status = requiredText(pin, u"referenceStatus");
            const auto reference = requiredText(pin, u"referenceText");
            const auto direction = requiredText(pin, u"direction");
            const auto pair = requiredText(pin, u"pairedOutput");
            if (pin.contains(u"direction") && direction != u"input" && direction != u"output" && direction != u"return")
                return fail(Tr::tr("Invalid device pin direction."));
            if (result.reviewOnly) {
                for (const auto field : {u"referenceStatus", u"referenceText", u"direction", u"pairedOutput"})
                    pinFields.remove(QString::fromUtf16(field));
                const QStringList states{QStringLiteral("documented"), QStringLiteral("claim"), QStringLiteral("unknown"),
                    QStringLiteral("conflict"), QStringLiteral("nc"), QStringLiteral("na"), QStringLiteral("nonroutable")};
                if (!states.contains(status) || (status == u"documented") != !function.isEmpty()
                    || (!pair.isEmpty() && (status != u"documented" || direction != u"output")))
                    return fail(Tr::tr("Invalid review-only pin state."));
            }
            if ((schema == 1 ? !hasFields(pin, {u"position", u"baseFunction"})
                             : !hasFields(pinFields, {u"position", u"baseFunction", u"label", u"alternativeFunctions"}))
                || position < 1 || position > labelledCount || (!result.reviewOnly && function.isEmpty()) || (schema == 2 && (label.isEmpty() || labels.contains(label))))
                return fail(withDiagnostic(DiagnosticCode::DevicePinFields, Tr::tr("Invalid pin entry for connector %1.").arg(connector.role)));
            auto &slot = connector.pins[size_t(position - 1)];
            if (slot.position != 0)
                return fail(withDiagnostic(DiagnosticCode::DeviceRepeatedPin, Tr::tr("Repeated device pin %1%2.").arg(connector.role).arg(position)));
            QStringList alternatives;
            if (schema == 2) {
                if (!pin.value(u"alternativeFunctions").isArray())
                    return fail(withDiagnostic(DiagnosticCode::DevicePinFields, Tr::tr("Invalid alternative functions.")));
                for (const auto &value : pin.value(u"alternativeFunctions").toArray()) {
                    if (value.toString().isEmpty() || alternatives.contains(value.toString()))
                        return fail(withDiagnostic(DiagnosticCode::DevicePinFields, Tr::tr("Invalid alternative functions.")));
                    alternatives << value.toString();
                }
                labels.insert(label);
            }
            slot = {position, std::move(function), label, alternatives, color, status, reference, direction, pair};
        }
        for (int i = 0; i < labelledCount; ++i)
            if (connector.pins[size_t(i)].position == 0)
                return fail(withDiagnostic(DiagnosticCode::DeviceMissingPin, Tr::tr("Missing device pin %1%2.").arg(connector.role).arg(i + 1)));
        for (const auto &pin : connector.pins) {
            if (pin.pairedOutput.isEmpty()) continue;
            if (std::count_if(connector.pins.begin(), connector.pins.end(), [&](const auto &other) {
                return other.pairedOutput == pin.pairedOutput;
            }) != 2)
                return fail(Tr::tr("The reviewed paired output must contain both contacts."));
        }
        if (result.reviewOnly && object.contains(u"deviceFace"))
            return fail(Tr::tr("Review-only positions require a logical preview."));
        if (schema == 2 && object.contains(u"deviceFace")) {
            const auto face = object.value(u"deviceFace").toObject();
            const auto positions = face.value(u"positions").toArray();
            if (face.value(u"page").toInt() < 1 || positions.size() != count)
                return fail(Tr::tr("Device face has incomplete geometry."));
            QSet<QString> plotted;
            for (const auto &item : positions) {
                const auto p = item.toObject();
                const auto label = p.value(u"label").toString();
                const double x = p.value(u"x").toDouble(-1), y = p.value(u"y").toDouble(-1);
                if (!labels.contains(label) || plotted.contains(label) || x < 0 || x > 1 || y < 0 || y > 1)
                    return fail(Tr::tr("Device face position or identifier is invalid."));
                plotted.insert(label);
            }
            connector.deviceFace = face;
        }
        result.connectors.push_back(std::move(connector));
    }
    return result;
}

const std::vector<DeviceDefinition> &deviceDefinitions()
{
    static const auto definitions = [] {
        std::vector<DeviceDefinition> result;
        QDir directory(QStringLiteral(":/device-library"));
        for (const auto &name : directory.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
            QFile file(directory.filePath(name));
            if (file.open(QIODevice::ReadOnly)) {
                if (auto definition = readDeviceDefinition(file.readAll())) result.push_back(std::move(*definition));
            }
        }
        return result;
    }();
    return definitions;
}

} // namespace tbh::io
