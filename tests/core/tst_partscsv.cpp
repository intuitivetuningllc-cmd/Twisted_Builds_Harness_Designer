// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/PartsCsv.h"
#include "io/HarnessJson.h"
#include "io/TbhFile.h"
#include "model/Library.h"

#include <QTemporaryDir>
#include <QTest>

using namespace tbh;
using namespace tbh::io;
using namespace Qt::StringLiterals;

class TestPartsCsv : public QObject
{
    Q_OBJECT

private slots:
    void unclosedQuotesRejectWholeImport()
    {
        const QByteArray csv = "Type,Part number,Description\r\n"
                               "seal,VALID,\"two lines\r\nwith \"\"quotes\"\"\"\r\n"
                               "seal,BROKEN,\"unclosed\r\n"
                               "seal,AFTER,another record\r\n";
        const PartsCsv result = readPartsCsv(csv);
        QVERIFY(result.connectorParts.empty());
        QVERIFY(result.pinParts.empty());
        QVERIFY(result.bootParts.empty());
        QCOMPARE(result.problems.size(), 1);
        QVERIFY(result.problems.front().startsWith(u"Line 4:"_s));

        const PartsCsv valid = readPartsCsv("Type,Part number,Description\r\n"
                                            "seal,VALID,\"two lines\nwith \"\"quotes\"\"\"\r\n"
                                            "seal,AFTER,another record\r\n");
        QVERIFY(valid.problems.isEmpty());
        QCOMPARE(valid.pinParts.size(), size_t(2));
        QCOMPARE(valid.pinParts.front().description, u"two lines\nwith \"quotes\""_s);
    }

    void bootCatalogRoundTrip()
    {
        BootPart part;
        part.manufacturer = u"Test manufacturer"_s;
        part.partNumber = u"TEST-01"_s;
        part.family = u"Test family"_s;
        part.description = u"Example, with \"quotes\"\nand a second line"_s;
        part.material = u"Test material"_s;
        part.adhesive = u"Test adhesive"_s;
        part.minTemperatureC = -40;
        part.maxTemperatureC = 125;
        part.lengthMm = 23.456789012345;
        part.widthMm = 12;
        part.heightMm = 10;
        part.datasheets = {u"Test drawing, revision A"_s};
        part.compatibleConnectors = {u"H-1"_s, u"H-2"_s};
        part.verified = true;
        Library library;
        for (BootKind kind : {BootKind::Straight, BootKind::Angle45, BootKind::Angle90, BootKind::TBreakout,
                              BootKind::YBreakout, BootKind::MultiLeg, BootKind::InlineTransition}) {
            part.kind = kind;
            part.partNumber = u"TEST-%1"_s.arg(int(kind));
            part.openings = {{u"A"_s, 15.0, 10.0, {}}, {u"B"_s, 8.0, std::nullopt, {}}};
            if (kind == BootKind::TBreakout || kind == BootKind::YBreakout || kind == BootKind::MultiLeg)
                part.openings.push_back({u"C"_s, 6.0, 2.0, {}});
            if (kind == BootKind::MultiLeg)
                part.openings.push_back({u"D"_s, std::nullopt, std::nullopt, {}});
            library.bootParts.push_back(part);
        }

        const PartsCsv imported = readPartsCsv(writeBootPartsCsv(library.bootParts));
        QVERIFY2(imported.problems.isEmpty(), qPrintable(imported.problems.join(u'\n')));
        QVERIFY(imported.bootParts == library.bootParts);

        library.bootParts.front().extra[u"drawingRevision"] = u"A"_s;
        library.bootParts.front().openings.front().extra[u"openingNote"] = u"test"_s;
        QString error;
        const auto loaded = deserializeLibrary(serializeLibrary(library), &error);
        QVERIFY2(loaded, qPrintable(error));
        QVERIFY(*loaded == library);
        QVERIFY(!library.isEmpty());
        QVERIFY(usedLibraryEntries(Harness{}, library).bootParts.empty());
    }

    void bootValidationAndIdentity()
    {
        const QByteArray header = "Type;Manufacturer part number;Manufacturer;Boot kind;Verified;Openings;Description\n";
        const QByteArray two = "\"[{\"\"label\"\":\"\"A\"\"},{\"\"label\"\":\"\"B\"\"}]\"";
        const PartsCsv imported = readPartsCsv(header
            + "boot;B1;Maker 1;straight;;" + two + ";old\n"
            + "boot;b1;maker 1;90-degree;;" + two + ";replacement\n"
            + "boot;B1;Maker 2;inline-transition;;" + two + ";distinct manufacturer\n"
            + "boot;B2;Maker 1;straight;true;" + two + ";missing reference\n"
            + "boot;B3;Maker 1;t-breakout;;" + two + ";missing opening\n"
            + "boot;B4;Maker 1;unknown;;" + two + ";unknown kind\n"
            + "boot;B5;Maker 1;straight;;invalid;malformed openings\n");
        QCOMPARE(imported.problems.size(), 4);
        QVERIFY(imported.problems.first().startsWith(u"Line 5:"_s));
        QCOMPARE(imported.bootParts.size(), size_t(2));
        QCOMPARE(imported.bootParts.front().kind, BootKind::Angle90);
        QVERIFY(!imported.bootParts.front().verified);

        BootPart old = imported.bootParts.front();
        old.manufacturer = u"Maker 1"_s;
        old.partNumber = u"B1"_s;
        old.description = u"local"_s;
        Library local;
        local.bootParts = {old};
        Library embedded;
        embedded.bootParts = imported.bootParts;
        const Library merged = mergeLibraries(local, embedded);
        QCOMPARE(merged.bootParts.size(), size_t(2));
        QCOMPARE(merged.bootPart(u"maker 1"_s, u" b1 "_s)->description, u"local"_s);
        int added = 0, replaced = 0;
        mergeImportedParts(local, imported, &added, &replaced);
        QCOMPARE(added, 1);
        QCOMPARE(replaced, 1);
        QCOMPARE(local.bootParts.front().description, u"replacement"_s);

        old.openings.front().expandedIdMm = 5;
        old.openings.front().recoveredIdMm = 8;
        QVERIFY(!bootPartError(old).isEmpty());
        old.openings.front().recoveredIdMm = 4;
        old.minTemperatureC = 100;
        old.maxTemperatureC = 20;
        QVERIFY(!bootPartError(old).isEmpty());
        old.minTemperatureC = -20;
        QVERIFY(bootPartError(old).isEmpty());

        const auto legacy = deserializeLibrary(R"({"wireTypes":[{"id":"legacy","name":"Old wire"}]})", nullptr);
        QVERIFY(legacy);
        QCOMPARE(legacy->wireTypes.size(), size_t(1));
        QVERIFY(legacy->bootParts.empty());
        QVERIFY(!serializeLibrary(*legacy).contains("bootParts"));
        Library duplicate = local;
        duplicate.bootParts.push_back(old);
        QVERIFY(!deserializeLibrary(serializeLibrary(duplicate), nullptr));
    }

    void catalogDoesNotChangeHarnessFile()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Harness harness;
        Connector connector;
        connector.id = u"c1"_s;
        connector.label = u"C1"_s;
        connector.backshellPartNumber = u"EXISTING-BACKSHELL"_s;
        Pin pin;
        pin.id = u"p1"_s;
        pin.label = u"1"_s;
        connector.pins = {pin};
        harness.connectors = {connector};
        WireType wireType;
        wireType.id = u"legacy"_s;
        wireType.name = u"Legacy wire"_s;
        harness.library.wireTypes = {wireType};
        const QString path = directory.filePath(u"existing.tbh"_s);
        QString error;
        QVERIFY2(writeTbhFile(path, harness, &error), qPrintable(error));
        const auto loaded = readTbhFile(path, &error);
        QVERIFY2(loaded, qPrintable(error));
        QVERIFY(loaded->library == harness.library);
        QCOMPARE(loaded->connectors.front().backshellPartNumber, connector.backshellPartNumber);
    }

    void readsAllTypes()
    {
        // Columns in another order, an extra column, a quoted list with commas, a quoted
        // description with a comma and a doubled quote, CRLF line ends and a byte order mark.
        const QByteArray csv = "\xEF\xBB\xBF"
                               "Part Number,Type,Notes,Cavities,Contacts,Terminals,Plugs,Wire from,Wire to,"
                               "Insulation min (mm),Insulation max (mm),Description\r\n"
                               "DT06-2S,Housing,ignored,1-2,sockets,\"T16, T14\",114017,,,,,\r\n"
                               "T16,terminal,,,,,,20 AWG,16,1.35,3.05,\"Socket, size 16 \"\"solid\"\"\"\r\n"
                               "\r\n"
                               "114017,plug,,,,,,,,,,\r\n";
        const PartsCsv parts = readPartsCsv(csv);
        QVERIFY2(parts.problems.isEmpty(), qPrintable(parts.problems.join(u'\n')));
        QCOMPARE(parts.connectorParts.size(), size_t(1));
        const ConnectorPart &housing = parts.connectorParts[0];
        QCOMPARE(housing.partNumber, u"DT06-2S"_s);
        QCOMPARE(housing.gender, Gender::Female);
        QCOMPARE(housing.cavityLabels, (QStringList{u"1"_s, u"2"_s}));
        QCOMPARE(housing.terminals, (QStringList{u"T16"_s, u"T14"_s}));
        QCOMPARE(housing.plugs, QStringList{u"114017"_s});
        QVERIFY(!housing.approximate);
        QCOMPARE(parts.pinParts.size(), size_t(2));
        const PinPart &terminal = parts.pinParts[0];
        QCOMPARE(terminal.kind, PinPartKind::Terminal);
        QCOMPARE(terminal.description, u"Socket, size 16 \"solid\""_s);
        QCOMPARE(terminal.wireMin, std::optional<Gauge>(Gauge{20, GaugeSystem::Awg}));
        QCOMPARE(terminal.wireMax, std::optional<Gauge>(Gauge{16, GaugeSystem::Awg})); // no unit: AWG
        QCOMPARE(terminal.insulationMinMm, std::optional<double>(1.35));
        QCOMPARE(terminal.insulationMaxMm, std::optional<double>(3.05));
        QCOMPARE(parts.pinParts[1].kind, PinPartKind::Plug);
    }

    void semicolonsAndProblems()
    {
        // Semicolon separated (European Excel); bad rows are reported with their line and
        // skipped; a repeated part number keeps its last row.
        const QByteArray csv = "Type;Part number;Cavities;Wire from;Insulation min\n"
                               "housing;H1;A1-B3;;\n"       // line 2: mixed prefix
                               "terminal;T1;;thick;\n"      // line 3: bad wire size
                               "seal;S1;;;-2\n"             // line 4: bad diameter
                               "relay;R1;;;\n"              // line 5: unknown type
                               ";;1-2;;\n"                  // line 6: no part number
                               "seal;S2;;;1.5\n"
                               "seal;S2;;;1.7\n";
        const PartsCsv parts = readPartsCsv(csv);
        QCOMPARE(parts.problems.size(), 5);
        for (int i = 0; i < 5; ++i)
            QVERIFY2(parts.problems[i].startsWith(u"Line %1:"_s.arg(i + 2)), qPrintable(parts.problems[i]));
        QVERIFY(parts.connectorParts.empty());
        QCOMPARE(parts.pinParts.size(), size_t(1));
        QCOMPARE(parts.pinParts[0].insulationMinMm, std::optional<double>(1.7));
    }

    void missingHeader()
    {
        QCOMPARE(readPartsCsv("").problems.size(), 1);
        const PartsCsv parts = readPartsCsv("Part,Kind\nX,seal\n");
        QCOMPARE(parts.problems.size(), 1);
        QVERIFY(parts.pinParts.empty());
    }

    void templateReadsBack()
    {
        const PartsCsv parts = readPartsCsv(partsCsvTemplate());
        QVERIFY2(parts.problems.isEmpty(), qPrintable(parts.problems.join(u'\n')));
        QCOMPARE(parts.connectorParts.size(), size_t(1));
        QCOMPARE(parts.connectorParts[0].cavityLabels.size(), 4);
        QCOMPARE(parts.connectorParts[0].terminals, (QStringList{u"EXAMPLE-T1"_s, u"EXAMPLE-T2"_s}));
        QCOMPARE(parts.pinParts.size(), size_t(4));
        QCOMPARE(parts.pinParts[1].wireMax, std::optional<Gauge>(Gauge{1.5, GaugeSystem::Mm2}));
    }

    void mergeReplacesByPartNumber()
    {
        Library library;
        ConnectorPart old;
        old.partNumber = u"H1"_s;
        old.description = u"old"_s;
        old.approximate = true;
        library.connectorParts = {old};
        PinPart seal;
        seal.kind = PinPartKind::Seal;
        seal.partNumber = u"X1"_s;
        library.pinParts = {seal};

        PartsCsv imported;
        ConnectorPart updated = old;
        updated.description = u"new"_s;
        updated.approximate = false;
        imported.connectorParts = {updated};
        PinPart terminal;
        terminal.partNumber = u"X1"_s; // same number, other kind: added
        imported.pinParts = {terminal};
        int added = 0, replaced = 0;
        mergeImportedParts(library, imported, &added, &replaced);
        QCOMPARE(added, 1);
        QCOMPARE(replaced, 1);
        QCOMPARE(library.connectorParts.size(), size_t(1));
        QCOMPARE(library.connectorPart(u"H1"_s)->description, u"new"_s);
        QVERIFY(!library.connectorPart(u"H1"_s)->approximate);
        QCOMPARE(library.pinParts.size(), size_t(2));
    }
};

QTEST_GUILESS_MAIN(TestPartsCsv)
#include "tst_partscsv.moc"
