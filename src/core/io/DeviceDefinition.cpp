// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/DeviceDefinition.h"
#include "model/DiagnosticCode.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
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
    if (root.value(u"schemaVersion").toInt() != deviceDefinitionSchemaVersion)
        return fail(withDiagnostic(DiagnosticCode::DeviceSchema, Tr::tr("Unsupported device definition schema version.")));
    if (!hasFields(root, {u"schemaVersion", u"id", u"definitionVersion", u"manufacturer", u"name", u"source", u"connectors"}))
        return fail(withDiagnostic(DiagnosticCode::DeviceFields, Tr::tr("Unexpected or missing device definition fields.")));

    DeviceDefinition result;
    result.id = requiredText(root, u"id");
    result.definitionVersion = root.value(u"definitionVersion").toInt();
    result.manufacturer = requiredText(root, u"manufacturer");
    result.name = requiredText(root, u"name");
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
    static const QRegularExpression hashPattern(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    if (provenance.title.isEmpty() || !provenance.url.isValid() || provenance.url.scheme() != QStringLiteral("https")
        || provenance.url.host().isEmpty() || provenance.revision.isEmpty() || !provenance.revisionDate.isValid()
        || provenance.revisionDate.toString(Qt::ISODate) != date || !hashPattern.match(provenance.sha256).hasMatch()
        || provenance.housingPage < 1 || provenance.revisionPage < 1)
        return fail(withDiagnostic(DiagnosticCode::DeviceSourceIdentity, Tr::tr("Invalid device source document, revision, checksum or page reference.")));

    const auto connectors = root.value(u"connectors").toArray();
    if (connectors.isEmpty()) return fail(withDiagnostic(DiagnosticCode::DeviceNoHousing, Tr::tr("The device definition has no connectors.")));
    QSet<QString> roles;
    for (const auto &entry : connectors) {
        const auto object = entry.toObject();
        if (!hasFields(object, {u"role", u"housing", u"positionCount", u"functionPage", u"pins"}))
            return fail(withDiagnostic(DiagnosticCode::DeviceHousingFields, Tr::tr("Unexpected or missing device connector fields.")));
        DeviceConnectorDefinition connector;
        connector.role = requiredText(object, u"role");
        if (connector.role.size() != 1 || connector.role.front() < u'A' || connector.role.front() > u'Z'
            || roles.contains(connector.role))
            return fail(withDiagnostic(DiagnosticCode::DeviceRepeatedRole, Tr::tr("Invalid or repeated device connector role: %1").arg(connector.role)));
        roles.insert(connector.role);

        const auto housing = object.value(u"housing").toObject();
        connector.housingManufacturer = requiredText(housing, u"manufacturer");
        connector.housingPartNumber = requiredText(housing, u"partNumber");
        if (!hasFields(housing, {u"manufacturer", u"partNumber"}) || connector.housingManufacturer.isEmpty()
            || connector.housingPartNumber.isEmpty())
            return fail(withDiagnostic(DiagnosticCode::DeviceHousingIdentity, Tr::tr("Invalid exact housing identity for connector %1.").arg(connector.role)));

        const int count = object.value(u"positionCount").toInt();
        connector.functionPage = object.value(u"functionPage").toInt();
        if (count < 1 || count > 999 || connector.functionPage < 1)
            return fail(withDiagnostic(DiagnosticCode::DevicePositionCount, Tr::tr("Invalid position count or function page for connector %1.").arg(connector.role)));
        const auto pins = object.value(u"pins").toArray();
        connector.pins.resize(size_t(count));
        for (const auto &pinEntry : pins) {
            const auto pin = pinEntry.toObject();
            const int position = pin.value(u"position").toInt();
            auto function = requiredText(pin, u"baseFunction");
            if (!hasFields(pin, {u"position", u"baseFunction"}) || position < 1 || position > count || function.isEmpty())
                return fail(withDiagnostic(DiagnosticCode::DevicePinFields, Tr::tr("Invalid pin entry for connector %1.").arg(connector.role)));
            auto &slot = connector.pins[size_t(position - 1)];
            if (slot.position != 0)
                return fail(withDiagnostic(DiagnosticCode::DeviceRepeatedPin, Tr::tr("Repeated device pin %1%2.").arg(connector.role).arg(position)));
            slot = {position, std::move(function)};
        }
        for (int i = 0; i < count; ++i)
            if (connector.pins[size_t(i)].position == 0)
                return fail(withDiagnostic(DiagnosticCode::DeviceMissingPin, Tr::tr("Missing device pin %1%2.").arg(connector.role).arg(i + 1)));
        result.connectors.push_back(std::move(connector));
    }
    return result;
}

} // namespace tbh::io
