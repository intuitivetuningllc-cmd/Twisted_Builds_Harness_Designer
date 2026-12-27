// SPDX-License-Identifier: GPL-3.0-or-later
#include "../core/SampleHarness.h"
#include "model/HarnessModel.h"
#include "model/Library.h"
#include "io/TbhFile.h"
#include "print/PdfExport.h"
#include "schematic/SchematicItems.h"
#include "schematic/WireRouting.h"

#include <QBuffer>
#include <QFile>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

using namespace tbh;
using namespace tbh::app;
using namespace tbh::testing;

namespace {

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Page objects in the file ("/Type /Page", not "/Type /Pages").
int pageObjects(const QByteArray &pdf)
{
    static const QRegularExpression page(QStringLiteral("/Type\\s*/Page(?![s\\w])"));
    return int(QString::fromLatin1(pdf).count(page));
}

} // namespace

class TestPdfExport : public QObject
{
    Q_OBJECT

private slots:
    void additionalProtectionPrintsEvidencePages()
    {
        QTemporaryDir dir;
        Harness h = bomSample();
        ProtectionLayer layer;
        layer.id = u"test-protection"_s;
        layer.lengthMm = 100;
        layer.measuredUnderlayMm = 8;
        // Synthetic record solely for report pagination and provenance tests.
        const QJsonObject record{{u"schemaVersion"_s, 1}, {u"category"_s, u"sleeving"_s}, {u"type"_s, u"protective-sleeve"_s},
            {u"manufacturer"_s, u"Fixture only"_s}, {u"partNumber"_s, u"TEST"_s}, {u"family"_s, u"Fixture"_s},
            {u"applicationMinMm"_s, 6}, {u"applicationMaxMm"_s, 12}, {u"serviceMaxC"_s, 120},
            {u"temperatureQualifier"_s, QString(1500, u'X')}};
        layer.sleevingId = catalogReference(record);
        h.library.catalogParts.push_back(record);
        h.layoutSegments.front().protectionLayers.push_back(layer);
        HarnessModel model;
        model.reset(h);
        const QString path = dir.filePath(u"protection.pdf"_s);
        QString error;
        const int count = exportBuildPackage(model, path, PdfExportOptions{}, &error);
        QVERIFY2(count > 4, qPrintable(error));
        QCOMPARE(pageObjects(readFile(path)), count);
    }

    void writesEverySheet()
    {
        QTemporaryDir dir;
        HarnessModel model;
        Harness h = bomSample();
        h.info.partNumber = u"TH-100"_s;
        model.reset(h);
        const QString path = dir.filePath(u"package.pdf"_s);
        QString error;
        // Layout, schematic, cut list (5 wires: one sheet), pinouts (4 small tables: one sheet), plus two enlarged drawing details.
        const int sheets = exportBuildPackage(model, path, PdfExportOptions{}, &error);
        QCOMPARE(sheets, 6);
        QVERIFY(error.isEmpty());
        const QByteArray pdf = readFile(path);
        QVERIFY(pdf.startsWith("%PDF"));
        QCOMPARE(pageObjects(pdf), 6);
    }

    // Cables add a table under the cut list (same sheet for a small harness).
    void cablesPrintUnderTheCutList()
    {
        QTemporaryDir dir;
        HarnessModel model;
        Harness h = bomSample();
        Cable pair = cable(u"tp"_s, u"CAN"_s, {u"w1"_s, u"w4"_s});
        pair.shieldWireId = u"w2"_s;
        pair.layLengthMm = 25.4;
        h.cables = {pair};
        model.reset(h);
        const QString path = dir.filePath(u"cables.pdf"_s);
        QCOMPARE(exportBuildPackage(model, path, PdfExportOptions{}, nullptr), 6);
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            QFile::remove(out + u"/cables.pdf"_s);
            QFile::copy(path, out + u"/cables.pdf"_s);
        }
    }

    void pdfSeparatesDistantCableLeadClips()
    {
        // The Windows PDF reader can stall during shutdown on a single clip with
        // disjoint contours. Both ends must still print, including the stripe.
        Wire wire;
        wire.baseColor = u"RED"_s;
        wire.stripeColor = u"WHT"_s;
        WireItem item(wire);
        const Anchor start{QPointF(40, 60), 1};
        const Anchor end{QPointF(280, 60), -1};
        SchematicRoute route;
        route.path.moveTo(start.point);
        route.path.lineTo(80, 60);
        route.path.lineTo(80, 100);
        route.path.lineTo(260, 100);
        route.path.lineTo(260, 60);
        route.path.lineTo(296, 60);
        route.path.lineTo(end.point);
        item.setRoute(start, end, route);
        // The far lead is the return leg. Stop at its bend to avoid a retraced stroke.
        item.setVisibleLeads(18, 16);
        QVERIFY(item.shape().contains(QPointF(44, 60)));
        QVERIFY(item.shape().contains(QPointF(284, 60)));
        QVERIFY(!item.shape().contains(QPointF(180, 100)));

        QByteArray pdf;
        QBuffer buffer(&pdf);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        {
            QPdfWriter writer(&buffer);
            writer.setResolution(72);
            QPainter painter(&writer);
            QVERIFY(painter.isActive());
            item.paint(&painter, nullptr, nullptr);
            QVERIFY(!painter.hasClipping());
            QVERIFY(painter.end());
        }
        QCOMPARE(pageObjects(pdf), 1);
        // Inspect the page stream, excluding the PDF header and object IDs.
        // Qt writes an XML metadata stream before the page's content stream.
        const QRegularExpression reference(u"/Contents\\s+(\\d+) 0 R"_s);
        const auto match = reference.match(QString::fromLatin1(pdf));
        QVERIFY(match.hasMatch());
        const auto object = pdf.indexOf("\n" + match.captured(1).toLatin1() + " 0 obj\n");
        QVERIFY(object >= 0);
        const auto begin = pdf.indexOf("stream\n", object);
        const auto endStream = pdf.indexOf("\nendstream", begin);
        QVERIFY(begin > object && endStream > begin);
        QByteArray content = pdf.mid(begin + 7, endStream - begin - 7);
        if (pdf.mid(object, begin - object).contains("/FlateDecode")) {
            // qUncompress expects the uncompressed size before the zlib stream.
            QByteArray header(4, Qt::Uninitialized);
            qToBigEndian<quint32>(65536, header.data());
            content = qUncompress(header + content);
        }
        QVERIFY(!content.isEmpty());
        QCOMPARE(content.count("W n") + content.count("W* n"), 2);
        QVERIFY(content.count(" S\n") + content.count("\nS\n") >= 6);
    }

    void factoryHarnessPrintsLayoutTwice()
    {
        QTemporaryDir dir;
        HarnessModel model;
        Harness h = bomSample();
        h.wires[2].factory = true; // w3 is the only wire in seg4 (splice - flying lead)
        model.reset(h);
        const QString path = dir.filePath(u"factory.pdf"_s);
        // Layout with the factory harness, layout of the add-on only, schematic, cut list,
        // pinouts: 5.
        QCOMPARE(exportBuildPackage(model, path, PdfExportOptions{}, nullptr), 7);
        QCOMPARE(pageObjects(readFile(path)), 7);
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            QFile::remove(out + u"/factory.pdf"_s); // copy() does not overwrite
            QFile::copy(path, out + u"/factory.pdf"_s);
        }
    }

    void severalSchematicSheets()
    {
        QTemporaryDir dir;
        HarnessModel model;
        Harness h = bomSample();
        h.schematic.sheets = {SchematicSheet{u"engine"_s, u"Engine"_s, {}}, SchematicSheet{u"dash"_s, {}, {}},
                              SchematicSheet{u"empty"_s, {}, {}}};
        h.schematic.placements[u"lamp"_s] = SchematicPlacement{QPointF(0, 0), false, 0, u"dash"_s, {}};
        model.reset(h);
        const QString path = dir.filePath(u"sheets.pdf"_s);
        // Layout, all sheets side by side, one page per sheet (3, the empty one too),
        // cut list, pinouts: 1 + 1 + 3 + 1 + 1 = 7.
        QCOMPARE(exportBuildPackage(model, path, PdfExportOptions{}, nullptr), 9);
        QCOMPARE(pageObjects(readFile(path)), 9);
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            QFile::remove(out + u"/sheets.pdf"_s); // copy() does not overwrite
            QFile::copy(path, out + u"/sheets.pdf"_s);
        }
    }

    void longCutListContinues()
    {
        // 60 wires between flying leads: no connectors or splices, so no pinout sheet.
        // Letter landscape is 8.5 in = 612 pt tall; minus 10 mm margins (2 x 28.35 pt) = 555.3.
        // Table room: 555.3 - frame inset 2 x 10 - heading 26 - title block (26 + 3 x 20 = 86)
        // - gap 8 = 415.3 pt. Header row 14 pt leaves 401.3 pt = 28 rows of 14 pt per sheet
        // -> 28 + 28 + 4 = 3 sheets.
        // Total: layout + schematic + 3 cut lists + 22 enlarged detail sheets = 27.
        Harness h;
        for (int i = 0; i < 60; ++i) {
            const QString a = u"a%1"_s.arg(i);
            const QString b = u"b%1"_s.arg(i);
            h.freeEnds.push_back(FreeEnd{a, FreeEndKind::FlyingLead, {}, {}, {}});
            h.freeEnds.push_back(FreeEnd{b, FreeEndKind::FlyingLead, {}, {}, {}});
            h.wires.push_back(wire(u"w%1"_s.arg(i), FreeEndRef{a}, FreeEndRef{b}));
        }
        HarnessModel model;
        model.reset(h);
        QTemporaryDir dir;
        const QString path = dir.filePath(u"long.pdf"_s);
        QCOMPARE(exportBuildPackage(model, path, PdfExportOptions{}, nullptr), 27);
        QCOMPARE(pageObjects(readFile(path)), 27);
    }

    void emptyHarnessStillPrints()
    {
        // Layout and schematic sheets with a "nothing placed" note, and an empty cut list.
        HarnessModel model;
        QTemporaryDir dir;
        QCOMPARE(exportBuildPackage(model, dir.filePath(u"empty.pdf"_s), PdfExportOptions{}, nullptr), 3);
    }

    // Visual check, skipped unless TBH_SCREENSHOT_DIR is set. TBH_PDF_INPUT may name a .tbh
    // file to export instead of the sample harness.
    void screenshots()
    {
        const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR");
        if (out.isEmpty())
            QSKIP("TBH_SCREENSHOT_DIR not set");
        HarnessModel model;
        Harness h = bomSample();
        if (const QString input = qEnvironmentVariable("TBH_PDF_INPUT"); !input.isEmpty()) {
            QString error;
            const auto read = io::readTbhFile(input, &error);
            QVERIFY2(read, qPrintable(error));
            h = *read;
        }
        model.reset(h);
        QVERIFY(exportBuildPackage(model, out + u"/m7-build-package.pdf"_s, PdfExportOptions{}, nullptr) > 0);
        PdfExportOptions tabloid;
        tabloid.pageSize = QPageSize(QPageSize::Tabloid);
        QVERIFY(exportBuildPackage(model, out + u"/m7-build-package-tabloid.pdf"_s, tabloid, nullptr) > 0);
    }

    void unwritablePathFails()
    {
        HarnessModel model;
        QTemporaryDir dir;
        QString error;
        QCOMPARE(exportBuildPackage(model, dir.filePath(u"missing/dir/out.pdf"_s), PdfExportOptions{}, &error), 0);
        QVERIFY(!error.isEmpty());
    }
};

QTEST_MAIN(TestPdfExport)
#include "tst_pdfexport.moc"
