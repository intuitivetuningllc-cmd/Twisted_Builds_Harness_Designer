// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/DeviceDefinition.h"

#include "io/CatalogCsv.h"
#include "io/HarnessJson.h"
#include "io/TbhFile.h"
#include "model/ConnectorCatalog.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <array>

using namespace Qt::StringLiterals;
using namespace tbh;

namespace {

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

QString expectedLabel(const QString &token)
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

template<typename Edit>
QJsonObject editConnector(QJsonObject root, int index, Edit edit)
{
    auto connectors = root.value(u"connectors").toArray();
    auto c = connectors.at(index).toObject();
    edit(c);
    connectors.replace(index, c);
    root[u"connectors"] = connectors;
    return root;
}

QStringList referenceDifferences(const io::DeviceDefinition &definition)
{
    if (definition.connectors.size() != references.size()) return {u"connectors"_s};
    QStringList errors;
    for (size_t i = 0; i < references.size(); ++i) {
        const auto &expected = references[i];
        const auto &actual = definition.connectors[i];
        if (actual.role != expected.role || actual.housingManufacturer != u"TE Connectivity"
            || actual.housingPartNumber != expected.partNumber || actual.functionPage != expected.page
            || actual.pins.size() != size_t(expected.count)) {
            errors << expected.role.toString();
            continue;
        }
        const auto tokens = expected.signalsByPosition.toString().split(u' ');
        for (int row = 0; row < expected.count; ++row) {
            const auto &pin = actual.pins[size_t(row)];
            if (pin.position != row + 1 || pin.baseFunction != expectedLabel(tokens.value(row)))
                errors << expected.role.toString() + QString::number(row + 1);
        }
    }
    return errors;
}

} // namespace

class TestDeviceDefinition : public QObject {
    Q_OBJECT

    QByteArray m_json;
    std::optional<io::DeviceDefinition> m_definition;

private slots:
    void initTestCase()
    {
        QFile resource(u":/device-library/ecumaster-emu-pro-8-v1.json"_s);
        QVERIFY2(resource.open(QIODevice::ReadOnly), qPrintable(resource.errorString()));
        m_json = resource.readAll();
        QString error;
        m_definition = io::readDeviceDefinition(m_json, &error);
        QVERIFY2(m_definition.has_value(), qPrintable(error));
    }

    void identityAndProvenance()
    {
        QCOMPARE(m_definition->id, u"ecumaster.emu-pro-8"_s);
        QCOMPARE(m_definition->definitionVersion, 1);
        QCOMPARE(m_definition->manufacturer, u"ECUMaster"_s);
        QCOMPARE(m_definition->name, u"EMU PRO 8"_s);
        QCOMPARE(m_definition->source.title, u"EMU PRO 8 Pinout v1.0"_s);
        QCOMPARE(m_definition->source.url, QUrl(u"https://ecumaster.com/files/EMU_PRO/EMU_PRO_8_Pinout_v1.0.pdf"_s));
        QCOMPARE(m_definition->source.revision, u"1.0"_s);
        QCOMPARE(m_definition->source.revisionDate, QDate(2023, 2, 24));
        QCOMPARE(m_definition->source.sha256, u"3478b243d33b7b301c78369b87c896867645b994dc5cc0fbbb23e085f2fe98fd"_s);
        QCOMPARE(m_definition->source.housingPage, 1);
        QCOMPARE(m_definition->source.revisionPage, 7);
        QCOMPARE(m_definition->connectors.size(), size_t(3));
        QVERIFY2(referenceDifferences(*m_definition).isEmpty(), qPrintable(referenceDifferences(*m_definition).join(u", "_s)));
    }

    void exactFunction_data()
    {
        QTest::addColumn<int>("connector");
        QTest::addColumn<int>("position");
        QTest::addColumn<QString>("function");
        int total = 0;
        for (size_t i = 0; i < references.size(); ++i) {
            const auto &reference = references[i];
            const auto tokens = reference.signalsByPosition.toString().split(u' ');
            QCOMPARE(tokens.size(), reference.count);
            for (int position = 1; position <= reference.count; ++position) {
                const auto name = reference.role.toString() + QString::number(position);
                const auto function = expectedLabel(tokens.at(position - 1));
                QVERIFY2(!function.isEmpty(), qPrintable(name));
                QTest::newRow(qPrintable(name)) << int(i) << position << function;
                ++total;
            }
        }
        QCOMPARE(total, 94);
    }

    void exactFunction()
    {
        QFETCH(int, connector);
        QFETCH(int, position);
        QFETCH(QString, function);
        QVERIFY(size_t(connector) < m_definition->connectors.size());
        const auto &pins = m_definition->connectors[size_t(connector)].pins;
        QVERIFY(size_t(position) <= pins.size());
        QCOMPARE(pins[size_t(position - 1)].position, position);
        QCOMPARE(pins[size_t(position - 1)].baseFunction, function);
    }

    void rejectsMalformedDefinitions()
    {
        const auto root = QJsonDocument::fromJson(m_json).object();
        const auto withPins = [&](auto edit) {
            return editConnector(root, 0, [&](QJsonObject &c) {
                auto pins = c.value(u"pins").toArray();
                edit(pins);
                c[u"pins"] = pins;
            });
        };
        const auto check = [](const QJsonObject &candidate, const QString &diagnostic) {
            QString error;
            return !io::readDeviceDefinition(QJsonDocument(candidate).toJson(), &error) && error.contains(diagnostic);
        };
        QVERIFY(check(withPins([](QJsonArray &pins) { pins.removeAt(20); }), u"Missing device pin A21"_s));
        QVERIFY(check(withPins([](QJsonArray &pins) { pins.replace(20, pins.at(19)); }), u"Repeated device pin A20"_s));
        QVERIFY(check(withPins([](QJsonArray &pins) {
            auto pin = pins.at(0).toObject(); pin[u"position"] = 1.5; pins.replace(0, pin);
        }), u"Invalid pin entry"_s));
        for (const auto &field : {u"circuitText"_s, u"wiredTo"_s, u"cavity"_s})
            QVERIFY(check(withPins([&](QJsonArray &pins) {
                auto pin = pins.at(0).toObject(); pin[field] = u"invented"_s; pins.replace(0, pin);
            }), u"Invalid pin entry"_s));
        QVERIFY(check(editConnector(root, 1, [](QJsonObject &c) { c[u"role"] = u"A"_s; }), u"repeated device connector role"_s));
        auto future = root;
        future[u"schemaVersion"] = io::deviceDefinitionSchemaVersion + 1;
        QVERIFY(check(future, u"Unsupported device definition schema version"_s));
    }

    void independentReferenceDetectsSemanticChanges()
    {
        // Structurally valid changes must fail the independent factual gate,
        // rather than teaching a generic library reader the PRO 8 wiring table.
        const auto root = QJsonDocument::fromJson(m_json).object();
        const auto withFunction = [&](int connector, int position, const QString &function) {
            return editConnector(root, connector, [&](QJsonObject &c) {
                auto pins = c.value(u"pins").toArray();
                auto pin = pins.at(position - 1).toObject();
                pin[u"baseFunction"] = function;
                pins.replace(position - 1, pin);
                c[u"pins"] = pins;
            });
        };
        struct Mutation { QJsonObject json; QStringList expectedErrors; };
        const auto connectors = root.value(u"connectors").toArray();
        auto swapped = editConnector(root, 0, [&](QJsonObject &c) { c[u"housing"] = connectors.at(2).toObject().value(u"housing"); });
        swapped = editConnector(swapped, 2, [&](QJsonObject &c) { c[u"housing"] = connectors.at(0).toObject().value(u"housing"); });
        for (const auto &mutation : {
                 Mutation{withFunction(0, 21, u"Digital 2 (crank)"_s), {u"A21"_s}},
                 Mutation{withFunction(1, 18, u"WBO 1 VGND (LSU 4.9)"_s), {u"B18"_s}},
                 Mutation{withFunction(0, 31, u"CAN 1 low (PC comm)"_s), {u"A31"_s}},
                 Mutation{withFunction(1, 10, u"USB D+ (flash drive)"_s), {u"B10"_s}},
                 Mutation{withFunction(2, 7, u"H-bridge 2A"_s), {u"C7"_s}},
                 Mutation{withFunction(2, 27, u"+5V source A"_s), {u"C27"_s}},
                 Mutation{withFunction(2, 29, u"Power GND"_s), {u"C29"_s}},
                 Mutation{withFunction(2, 16, u"Analog 15"_s), {u"C16"_s}},
                 Mutation{swapped, {u"A"_s, u"C"_s}},
             }) {
            const auto parsed = io::readDeviceDefinition(QJsonDocument(mutation.json).toJson());
            QVERIFY(parsed);
            QCOMPARE(referenceDifferences(*parsed), mutation.expectedErrors);
        }
    }

    void standalonePartsAndExistingProjectRemainIndependent()
    {
        QFile hardware(QFINDTESTDATA("../../resources/catalog/te-connectors-2026-12.json"));
        QVERIFY2(hardware.open(QIODevice::ReadOnly), qPrintable(hardware.errorString()));
        const auto baseline = io::catalog::previewPack(hardware.readAll(), {});
        QVERIFY2(baseline.error.isEmpty(), qPrintable(baseline.error));
        const Library library = io::catalog::apply({}, baseline);
        const auto wrongImporter = io::catalog::previewPack(m_json, library);
        QVERIFY(!wrongImporter.error.isEmpty());
        QVERIFY(io::catalog::apply(library, wrongImporter) == library);
        for (const auto &connector : m_definition->connectors) {
            const auto *part = documentedConnector(library, connector.housingManufacturer, connector.housingPartNumber);
            QVERIFY(part);
            QCOMPARE(part->value(u"cavityCount").toInt(), int(connector.pins.size()));
            QVERIFY(!part->contains(u"baseFunction") && !part->contains(u"physicalFaces"));
        }

        // Open a real pre-existing repository fixture and save only a temporary
        // copy. No schema or active-project/library state is touched by the reader.
        QString error;
        const auto project = io::readTbhFile(QFINDTESTDATA("../../example_harness/S10_harness_design.tbh"), &error);
        QVERIFY2(project, qPrintable(error));
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto path = temp.filePath(u"existing-project-copy.tbh"_s);
        QVERIFY2(io::writeTbhFile(path, *project, &error), qPrintable(error));
        const auto reopened = io::readTbhFile(path, &error);
        QVERIFY2(reopened, qPrintable(error));
        QVERIFY(reopened->connectors == project->connectors);
        QVERIFY(reopened->wires == project->wires);
        QVERIFY(reopened->library == project->library);
    }
};

QTEST_GUILESS_MAIN(TestDeviceDefinition)
#include "tst_devicedefinition.moc"
