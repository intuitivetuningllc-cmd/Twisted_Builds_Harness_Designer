// SPDX-License-Identifier: GPL-3.0-or-later
#include "Pro8Reference.h"
#include "io/DeviceDefinition.h"

#include "io/CatalogCsv.h"
#include "io/HarnessJson.h"
#include "io/TbhFile.h"
#include "model/ConnectorCatalog.h"

#include <QFile>
#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <array>
#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tbh;

namespace {

using namespace tbh::testing::pro8;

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

    void registryContainsReviewedDevices()
    {
        const QDir directory(u":/device-library"_s);
        QStringList invalid;
        for(const auto &name:directory.entryList({u"*.json"_s},QDir::Files)){
            QFile file(directory.filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QString error;
            if(!io::readDeviceDefinition(file.readAll(),&error))invalid<<name+u": "_s+error;
        }
        QVERIFY2(invalid.isEmpty(),qPrintable(invalid.join(u'\n')));
        const auto &definitions = io::deviceDefinitions();
        QCOMPARE(definitions.size(), size_t(94));
        const auto find = [&](QStringView id) -> const io::DeviceDefinition * {
            for (const auto &definition : definitions) if (definition.id == id) return &definition;
            return nullptr;
        };
        const auto *pmu = find(u"ecumaster.pmu-24-dl");
        QVERIFY(pmu);
        QCOMPARE(pmu->connectors.size(), size_t(2));
        QCOMPARE(pmu->connectors[0].pins.size(), size_t(39));
        QVERIFY(pmu->connectors[0].housingPartNumber.isEmpty());
        QCOMPARE(pmu->connectors[0].pins[5].alternativeFunctions, (QStringList{u"Input A9"_s, u"Output O17"_s}));
        QCOMPARE(std::count_if(pmu->connectors[0].pins.begin(), pmu->connectors[0].pins.end(),
            [](const auto &pin) { return pin.alternativeFunctions.size() == 2; }), 8);
        QVERIFY(pmu->connectors[1].batteryStud);
        QCOMPARE(pmu->connectors[1].pins[0].label, u"+"_s);
        const auto *pro16 = find(u"ecumaster.emu-pro-16-rev-f");
        QVERIFY(pro16);
        QCOMPARE(pro16->connectors.size(), size_t(4));
        QCOMPARE(pro16->connectors[3].housingPartNumber, u"3-1437290-7"_s);
        QCOMPARE(pro16->connectors[3].pins[25].baseFunction, u"Auxiliary 15"_s);
        QCOMPARE(pro16->connectors[0].pins.size()+pro16->connectors[1].pins.size()+pro16->connectors[2].pins.size()+pro16->connectors[3].pins.size(), size_t(120));
        const auto *gdi = find(u"ecumaster.gdi-driver");
        QVERIFY(gdi);
        QCOMPARE(gdi->connectors.size(), size_t(2));
        QCOMPARE(gdi->connectors[0].pins.size()+gdi->connectors[1].pins.size(), size_t(52));
        QCOMPARE(gdi->connectors[1].pins[23].baseFunction, u"CAN high"_s);
        const auto *lambda1 = find(u"ecumaster.lambda-to-can-rev-1"), *lambda2 = find(u"ecumaster.lambda-to-can-rev-2");
        QVERIFY(lambda1 && lambda2);
        QCOMPARE(lambda1->connectors[0].pins[2].baseFunction, u"Analog output 1"_s);
        QCOMPARE(lambda1->connectors[0].pins[3].baseFunction, u"Analog output 2"_s);
        QCOMPARE(lambda2->connectors[0].pins[2].baseFunction, u"Analog output"_s);
        QCOMPARE(lambda2->connectors[0].pins[3].baseFunction, u"Analog ground"_s);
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
