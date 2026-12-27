// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"

void TestBootLibrary::catalogImagesAndCategoryHeaderPersistence()
{
#ifdef Q_OS_WIN
    // Render evidence using the actual native Qt Windows font engine,
    // not offscreen's runner-dependent missing font fallback.
    if (!qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR").isEmpty())
        QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 9));
#endif
    const auto baseline = libraryStore::defaultLibrary();
    QCOMPARE(baseline.catalogParts.size(), size_t(currentStockCount));
    const QSet<QString> mapped{u"DTM04-4P"_s, u"DTM06-12SD"_s, u"4-1437290-1"_s, u"4-1437290-0"_s,
        u"DTM04-12PD"_s, u"DTM06-4S"_s, u"2298287-1"_s, u"DTM06-4S-E007"_s,
        u"DT06-2S"_s, u"DT06-2S-E008"_s, u"DT06-4S"_s, u"DT06-4S-E008"_s, u"DTM06-2S-E007"_s, u"AT06-4S"_s,
        u"AT04-4P"_s,u"ATM04-6P"_s,u"ATM06-6S"_s,u"DT04-4P"_s,u"DTM04-6P"_s,u"DTM06-6S"_s,
        u"39-01-3069"_s,u"39-01-2065"_s,u"TB-REF-UTC-DE9-PORT"_s,u"TB-REF-UTC-DE9-PLUG"_s};
    QSet<QString> faces;
    for (const auto &record : baseline.catalogParts) {
        const auto image = catalogConnectorFaceIllustration(record);
        if (image.isNull()) continue;
        faces.insert(record.value(u"partNumber").toString());
        QVERIFY(image.width() > 100 && image.height() > 100);
    }
    QCOMPARE(faces, mapped);
    {
        LibraryDialog dialog(baseline);
        dialog.resize(1250,800);
        dialog.show();
        auto *page = dialog.findChild<CatalogPage *>();
        auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
        auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
        auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
        QVERIFY(table && search && details);
        const QString screenshots = qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
        const auto snapshot = [&](const QString &name) {
            if (screenshots.isEmpty()) return;
            QVERIFY(QDir().mkpath(screenshots));
            QTest::qWait(30);
            QVERIFY(dialog.grab().save(QDir(screenshots).filePath(name)));
        };
        QVERIFY(!table->isColumnHidden(7));
        table->setColumnWidth(2, 215);
        table->setColumnWidth(7, 195);
        const auto selectCategory = [&](const QString &label) {
            auto *button = named<QPushButton>(dialog,label);
            QVERIFY(button);
            button->click();
        };
        selectCategory(u"Connectors"_s);
        QVERIFY(!table->isColumnHidden(7));
        search->setText(u"DTM04-4P"_s);
        table->selectRow(0);
        QVERIFY(details->toPlainText().contains(u"Mates with"_s));
        QVERIFY(details->toPlainText().contains(u"Product page · ProWire USA"_s));
        const auto enlarge = details->document()->find(u"Enlarge verified pinout"_s);
        QVERIFY(!enlarge.isNull());
        QCOMPARE(enlarge.charFormat().anchorHref(), u"tbh:catalog-pinout"_s);
        snapshot(u"exact-dtm04-4p.png"_s);
        // Enter the actual catalog link's handler, inspect the live scene in
        // the modal detail window, and close without altering the library.
        bool opened = false, orientation = false, source = false, resizes = false, snapshotSaved = screenshots.isEmpty();
        QMap<QString, QPointF> callouts;
        QMap<QString, int> fontSizes;
        QTimer::singleShot(0, &dialog, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!modal || modal == &dialog) return;
            opened = modal->windowTitle().contains(u"DTM04-4P"_s);
            auto *label = modal->findChild<QLabel *>(u"catalogPinoutOrientation"_s);
            orientation = label && label->text().contains(u"Wire-entry view (not mating face)"_s)
                && label->text().contains(u"Latch / retainer at top"_s);
            auto *links = modal->findChild<QLabel *>(u"catalogPinoutSources"_s);
            source = links && links->text().contains(u"DTM04-4P"_s) && links->text().contains(u"revision A"_s)
                && links->text().contains(u"https://www.te.com/"_s) && links->text().contains(u"https://conectoresdeutsch.com.br/"_s)
                && links->text().contains(u"not a dimensional drawing"_s);
            auto *view = named<QGraphicsView>(*modal, u"Documented bare-housing pinout"_s);
            if (view) {
                for (auto *item : view->scene()->items()) {
                    if (auto *number = qgraphicsitem_cast<QGraphicsSimpleTextItem *>(item)) {
                        callouts.insert(number->text(), number->sceneBoundingRect().center());
                        fontSizes.insert(number->text(), number->font().pixelSize());
                    }
                }
                modal->resize(610, 460);
                QTest::qWait(30);
                const qreal small = view->transform().m11();
                modal->resize(860, 690);
                QTest::qWait(30);
                resizes = view->transform().m11() > small
                    && qFuzzyCompare(view->transform().m11(), view->transform().m22());
                if (!screenshots.isEmpty())
                    snapshotSaved = modal->grab().save(QDir(screenshots).filePath(u"enlarged-dtm04-4p.png"_s));
            }
            modal->reject();
        });
        QVERIFY(QMetaObject::invokeMethod(details, "anchorClicked", Qt::DirectConnection, Q_ARG(QUrl, QUrl(u"tbh:catalog-pinout"_s))));
        QVERIFY(opened && orientation && source && resizes && snapshotSaved);
        QCOMPARE(callouts.size(), 4);
        // The exact rev A wire-entry arrangement: 1 / 4 above 2 / 3.
        // Callouts stay outside the normalized housing (x = 0..280).
        QVERIFY(callouts.value(u"1"_s).x() < 0 && callouts.value(u"2"_s).x() < 0);
        QVERIFY(callouts.value(u"4"_s).x() > 280 && callouts.value(u"3"_s).x() > 280);
        QVERIFY(callouts.value(u"1"_s).y() < callouts.value(u"2"_s).y());
        QVERIFY(callouts.value(u"4"_s).y() < callouts.value(u"3"_s).y());
        QCOMPARE(fontSizes.value(u"1"_s), 26);
        QCOMPARE(fontSizes.value(u"4"_s), 26);
        search->setText(u"DTM04-12PD"_s);
        table->selectRow(0);
        QVERIFY(!details->document()->find(u"Enlarge verified pinout"_s).isNull());
        QVERIFY(details->toPlainText().contains(u"Technical documentation"_s));
        QVERIFY(dialog.library() == baseline);
        search->clear();
        selectCategory(u"Heat Shrink"_s);
        QVERIFY(table->isColumnHidden(7));
        QCOMPARE(table->columnWidth(2), 215);
        search->setText(u"DR-25"_s);
        QCOMPARE(table->rowCount(),11);
        search->setText(u"5039264026"_s);QCOMPARE(table->rowCount(),1);
        table->selectRow(0);
        QVERIFY(details->toPlainText().contains(u"Product images"_s));
        QVERIFY(details->toPlainText().contains(u"Technical documentation"_s));
        QVERIFY(details->document()->find(u"View technical reference illustration"_s).isNull());
        auto *pinoutPane = named<QWidget>(*page, u"Pinout pane"_s);
        QVERIFY(pinoutPane && pinoutPane->isHidden());
        QVERIFY(!named<QLabel>(*page, u"Product photo status"_s));
        snapshot(u"130-dr25-text-references.png"_s);
        search->clear();
        selectCategory(u"Tape & Wrap"_s);
        QVERIFY(table->isColumnHidden(7) && table->isColumnHidden(8));
        table->selectRow(0);
        QVERIFY(pinoutPane->isHidden());
        // Persist a resized width with the unrelated key column hidden.
        table->setColumnWidth(2, 217);
    }
    LibraryDialog reopened(baseline);
    auto *page = reopened.findChild<CatalogPage *>();
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    QVERIFY(table && !table->isColumnHidden(7));
    QCOMPARE(table->columnWidth(2), 217);
    QCOMPARE(table->columnWidth(7), 195);
    page->restrictToCategory(u"sleeving"_s);
    QVERIFY(table->isColumnHidden(7));
    page->restrictToCategory(u"connectors"_s);
    QVERIFY(!table->isColumnHidden(7));
    QCOMPARE(table->columnWidth(7), 195);
}


void TestBootLibrary::drawingLabelsRequireAnExplicitChoice()
{
    Document doc;
    doc.model()->setUserLibrary(libraryStore::defaultLibrary());
    Harness h;
    auto c = testing::connector(u"c"_s, 3);
    c.pins[0].label = u"custom"_s;
    h.connectors = {c, testing::connector(u"d"_s, 1)};
    h.wires = {testing::wire(u"wire"_s, PinRef{c.id, c.pins[0].id},
                             PinRef{h.connectors[1].id, h.connectors[1].pins[0].id})};
    doc.model()->reset(h);
    ConnectorPanel panel(&doc);
    panel.setConnector(c.id);
    auto *pn = named<QLineEdit>(panel, u"Connector part number"_s);
    QVERIFY(pn);
    const auto choose = [&](const QString &action) {
        QTimer mapper;
        if (action == u"Use drawing labels"_s) {
            connect(&mapper,&QTimer::timeout,&panel,[&] {
                auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if(!dialog || dialog->windowTitle()!=u"Review cavity mapping"_s) return;
                mapper.stop();
                auto *table=dialog->findChild<QTableWidget *>();
                if(!table){dialog->reject();return;}
                for(int i=0;i<table->rowCount();++i) {
                    auto *combo=qobject_cast<QComboBox *>(table->cellWidget(i,2));
                    if(!combo){dialog->reject();return;}
                    combo->setCurrentIndex(combo->findData(i));
                }
                dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
            });
            mapper.start(10);
        }
        QTimer::singleShot(0, &panel, [action] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(box);
            for (auto *button : box->buttons()) {
                if (button->text() == action) { button->click(); return; }
            }
            box->reject();
            QFAIL("Expected label action missing");
        });
        QVERIFY(chooseHousingField(pn, u"DT06-3S"_s));
        mapper.stop();
    };
    choose(u"Use schematic positions"_s);
    QCOMPARE(doc.model()->find<Connector>(c.id)->pins.front().label, u"custom"_s);
    QVERIFY(doc.model()->find<Connector>(c.id)->extra.value(u"cavityLabelsUnverified").toBool());
    const auto logical = *doc.model()->find<Connector>(c.id);
    choose(u"Use drawing labels"_s);
    const auto *used = doc.model()->find<Connector>(c.id);
    QVERIFY(!used->extra.value(u"cavityLabelsUnverified").toBool());
    QCOMPARE(used->pins.at(0).label, u"A"_s);
    QCOMPARE(used->pins.at(1).label, u"B"_s);
    QCOMPARE(used->pins.at(2).label, u"C"_s);
    QCOMPARE(used->pins.at(0).id, c.pins.at(0).id);
    QCOMPARE(doc.model()->harness().wires, h.wires);
    const auto preview = connectorPreviewTooltip(&doc, c.id);
    QVERIFY(preview.contains(u"data:image/png;base64"));
    QVERIFY(preview.contains(u"href='show-face'"));
    QVERIFY(!preview.contains(u"Reference only"));
    doc.undoStack()->undo();
    QCOMPARE(*doc.model()->find<Connector>(c.id), logical);
    QVERIFY(connectorPreviewTooltip(&doc, c.id).contains(u"Reference only"));
    doc.undoStack()->undo();
    QCOMPARE(*doc.model()->find<Connector>(c.id), c);
    doc.undoStack()->redo();
    doc.undoStack()->redo();
    QCOMPARE(doc.model()->find<Connector>(c.id)->pins.front().label, u"A"_s);
    QCOMPARE(doc.model()->harness().wires, h.wires);
}


void TestBootLibrary::catalogReview133MixedContactRendering()
{
    const auto stock = libraryStore::defaultLibrary();
    const auto *part = documentedConnector(stock, u"Eaton"_s, u"8STA61620PN"_s);
    QVERIFY(part);
    const auto ref = pinoutReference(*part);
    QCOMPARE(ref.kind, PinoutKind::Physical);
    const auto face = ref.views.first().toObject();
    QCOMPARE(face.value(u"view").toString(), u"mating"_s);
    QVERIFY(face.value(u"contactSizingSource").toString().contains(u"page=48"_s));
    const auto points = face.value(u"cavities").toArray();
    QJsonObject expected;
    for (int i = 1; i <= 16; ++i) expected[QString::number(i)] = u"22D"_s;
    for (const auto label : u"ABCD"_s) expected[QString(label)] = u"12"_s;
    QVERIFY(pinoutContactClassesMatch(face, expected));

    QMap<QString, QPointF> centers;
    QJsonArray swapped;
    for (const auto &point : points) {
        auto cavity = point.toObject();
        const auto label = cavity.value(u"label").toString();
        const bool large = expected.value(label).toString() == u"12";
        centers[label] = {cavity.value(u"x").toDouble(), cavity.value(u"y").toDouble()};
        QCOMPARE(cavity.value(u"contactDiameterMaxMm").toDouble(), large ? 2.40 : 0.76);
        QCOMPARE(cavity.value(u"contactMaxA").toDouble(), large ? 23.0 : 5.0);
        QCOMPARE(cavity.value(u"contactGender").toString(), u"male"_s);
        if (label == u"1" || label == u"A") {
            cavity[u"contactSize"] = large ? u"22D"_s : u"12"_s;
            cavity[u"displayRadius"] = large ? 0.38 : 1.20;
        }
        swapped.append(cavity);
    }
    QVERIFY(centers[u"A"_s].y() < centers[u"B"_s].y());
    QVERIFY(centers[u"B"_s].x() > centers[u"A"_s].x());
    QVERIFY(centers[u"C"_s].y() > centers[u"D"_s].y());
    QVERIFY(centers[u"D"_s].x() < centers[u"C"_s].x());
    auto wrong = face;
    wrong[u"cavities"] = swapped;
    QVERIFY(!pinoutContactClassesMatch(wrong, expected));

    QMap<QString, double> renderedWidths;
    QString renderedCaption;
    const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
    bool captured = out.isEmpty();
    QTimer::singleShot(0, [&] {
        auto *viewer = QApplication::activeModalWidget();
        if (!viewer) return;
        const auto close = qScopeGuard([&] { if (auto *modal = qobject_cast<QDialog *>(viewer)) modal->reject(); });
        auto *graphics = viewer->findChild<QGraphicsView *>();
        if (!graphics || !graphics->scene()) return;
        if (const auto *caption = viewer->findChild<QLabel *>(u"catalogPinoutOrientation"_s))
            renderedCaption = caption->text();
        for (auto *item : graphics->scene()->items()) {
            const auto *ellipse = qgraphicsitem_cast<QGraphicsEllipseItem *>(item);
            if (ellipse && !item->data(0).toString().isEmpty())
                renderedWidths[item->data(0).toString()] = ellipse->rect().width();
        }
        if (!out.isEmpty()) captured = viewer->grab().save(QDir(out).filePath(u"133-eaton-8sta61620pn.png"_s));
    });
    showCatalogConnectorFace(*part, nullptr);
    QVERIFY(captured);
    QVERIFY(renderedCaption.contains(u"Proportional to published contact diameters"));
    QCOMPARE(renderedWidths.size(), expected.size());
    const double small = renderedWidths.value(u"1"_s);
    QVERIFY(small > 0);
    for (auto it = expected.constBegin(); it != expected.constEnd(); ++it) {
        const double ratio = it.value().toString() == u"12" ? 2.40 / 0.76 : 1.0;
        QVERIFY2(std::abs(renderedWidths.value(it.key()) / small - ratio) < 0.001, qPrintable(it.key()));
    }
}


void TestBootLibrary::catalogReview132PinoutCoverage()
{
    const Library stock = beforeCatalogReview133();
    QMap<PinoutKind, int> counts;
    int records = 0;
    for (const auto &part : stock.catalogParts) {
        const auto ref = pinoutReference(part);
        if (part.value(u"category").toString() != u"connectors") {
            QVERIFY(ref.kind == PinoutKind::Unverified);
            continue;
        }
        ++records;
        ++counts[ref.kind];
        if (ref.kind == PinoutKind::Unverified) continue;
        const auto pn = part.value(u"partNumber").toString();
        QVERIFY2(isCatalogPublicLink(ref.source.value(u"url").toString()), qPrintable(pn));
        if (ref.kind == PinoutKind::Pole) {
            QCOMPARE(part.value(u"family").toString(), u"RADLOK"_s);
            QVERIFY(ref.labels.isEmpty() && ref.views.isEmpty());
            QCOMPARE(part.value(u"cavityCount").toInt(), 1);
            continue;
        }
        QCOMPARE(ref.labels.size(), part.value(u"cavityCount").toInt());
        if (ref.kind == PinoutKind::Labels) continue;
        QVERIFY2(!ref.views.isEmpty(), qPrintable(pn));
        const auto face = ref.views.first().toObject();
        QVERIFY2(!face.value(u"keying").toString().isEmpty(), qPrintable(pn));
        const auto points = face.value(u"cavities").toArray();
        QCOMPARE(points.size(), ref.labels.size());
        QSet<QString> labels;
        for (qsizetype i = 0; i < points.size(); ++i) {
            const auto a = points.at(i).toObject();
            labels.insert(a.value(u"label").toString());
            for (qsizetype j = 0; j < i; ++j) {
                const auto b = points.at(j).toObject();
                QVERIFY2(a.value(u"x") != b.value(u"x") || a.value(u"y") != b.value(u"y"), qPrintable(pn));
            }
        }
        QCOMPARE(labels.size(), points.size());
        if (ref.kind == PinoutKind::Insert) {
            QVERIFY2(part.value(u"physicalFaces").toArray().isEmpty(), qPrintable(pn));
            QVERIFY(catalogPinoutCaption(part).startsWith(u"Insert only"));
        }
    }
    QCOMPARE(records, 458);
    QCOMPARE(counts[PinoutKind::Pole], 125);
    QCOMPARE(counts[PinoutKind::Physical], 128);
    QCOMPARE(counts[PinoutKind::Insert], 166);
    QCOMPARE(counts[PinoutKind::Labels], 4);
    QCOMPARE(counts[PinoutKind::Unverified], 35);
    const auto get = [&](const QString &number) {
        const auto *p = documentedConnector(stock, u"TE Connectivity"_s, number);
        return p ? *p : QJsonObject{};
    };
    const auto checkReference = [&](const QString &pn, PinoutKind kind, int count, const QString &view = {}) {
        const auto part = get(pn);
        const auto ref = pinoutReference(part);
        QVERIFY2(ref.kind == kind, qPrintable(pn));
        QVERIFY2(part.value(u"physicalFaces").toArray().isEmpty(), qPrintable(pn));
        QJsonArray expected;
        for (int i = 1; i <= count; ++i) expected.append(QString::number(i));
        QCOMPARE(ref.labels, expected);
        if (kind == PinoutKind::Labels) {
            QVERIFY2(ref.views.isEmpty(), qPrintable(pn));
        } else {
            QCOMPARE(ref.views.size(), 1);
            const auto face = ref.views.first().toObject();
            QCOMPARE(face.value(u"view").toString(), view);
            QJsonArray positions;
            for (const auto &p : face.value(u"cavities").toArray())
                positions.append(p.toObject().value(u"label"));
            QCOMPARE(positions, expected);
        }
    };
    checkReference(u"DTM04-2P"_s, PinoutKind::Insert, 2, u"mating"_s);
    checkReference(u"DTM06-3S"_s, PinoutKind::Insert, 3, u"wire-entry"_s);
    checkReference(u"6473418-1"_s, PinoutKind::Insert, 26, u"mating"_s);
    checkReference(u"6437288-2"_s, PinoutKind::Insert, 34, u"mating"_s);
    checkReference(u"2-6447232-3"_s, PinoutKind::Insert, 34, u"mating"_s);
    checkReference(u"6437288-1"_s, PinoutKind::Labels, 34);
    checkReference(u"6437288-6"_s, PinoutKind::Labels, 26);
    checkReference(u"9-6437287-8"_s, PinoutKind::Labels, 26);
    checkReference(u"9-6437287-9"_s, PinoutKind::Labels, 26);
    checkReference(u"AS610-35SN"_s, PinoutKind::Insert, 13, u"mating"_s);
    checkReference(u"AS612-35SN"_s, PinoutKind::Insert, 22, u"mating"_s);
    for (const auto &number : {u"AS610-98SN"_s, u"AS612-98SN"_s, u"AS614-97SN"_s}) {
        const auto ref = pinoutReference(get(number));
        QCOMPARE(ref.kind, PinoutKind::Insert);
        const auto cavities = ref.views.first().toObject().value(u"cavities").toArray();
        const auto left = cavities.at(1).toObject();
        QCOMPARE(left.value(u"label").toString(), u"B"_s);
        QVERIFY(left.value(u"x").toDouble() < 0.5);
        if (number == u"AS614-97SN") {
            QSet<QString> large;
            for (const auto &cavity : cavities)
                if (cavity.toObject().value(u"contactSize").toString() == u"16")
                    large.insert(cavity.toObject().value(u"label").toString());
            QCOMPARE(large, (QSet<QString>{u"C"_s, u"G"_s, u"L"_s, u"M"_s}));
        }
    }
    const auto current = libraryStore::defaultLibrary();
    const auto *exactHermetic = documentedConnector(current, u"TE Connectivity"_s, u"AS07PT14-97PN"_s);
    QVERIFY(exactHermetic);
    const auto hermetic = pinoutReference(*exactHermetic);
    QCOMPARE(hermetic.kind, PinoutKind::Insert);
    QCOMPARE(hermetic.labels.size(), 12);
    const auto maleCavities = hermetic.views.first().toObject().value(u"cavities").toArray();
    const auto femaleCavities = pinoutReference(get(u"AS614-97SN"_s)).views.first().toObject().value(u"cavities").toArray();
    for (qsizetype i = 0; i < maleCavities.size(); ++i) {
        const auto male = maleCavities.at(i).toObject();
        const auto female = femaleCavities.at(i).toObject();
        QCOMPARE(male.value(u"label"), female.value(u"label"));
        QVERIFY(std::abs(male.value(u"x").toDouble() + female.value(u"x").toDouble() - 1) < 1e-6);
        QCOMPARE(male.value(u"y"), female.value(u"y"));
    }
    const auto *eaton = documentedConnector(stock, u"Eaton"_s, u"8STA62039PN"_s);
    QVERIFY(eaton);
    const auto eatonRef = pinoutReference(*eaton);
    QCOMPARE(eatonRef.kind, PinoutKind::Insert);
    const auto eatonPoints = eatonRef.views.first().toObject().value(u"cavities").toArray();
    QSet<QString> large;
    for (const auto &cavity : eatonPoints)
        if (cavity.toObject().value(u"contactSize").toString() == u"16")
            large.insert(cavity.toObject().value(u"label").toString());
    QCOMPARE(large, (QSet<QString>{u"m"_s, u"r"_s}));
    const auto *sicma = documentedConnector(stock, u"FCI"_s, u"211PC249S8033"_s);
    QVERIFY(sicma);
    const auto sicmaFace = pinoutReference(*sicma).views.first().toObject();
    QCOMPARE(sicmaFace.value(u"view").toString(), u"wire-entry"_s);
    const QSet<QString> largeSicma{u"1"_s, u"8"_s, u"9"_s, u"16"_s, u"17"_s, u"24"_s};
    const auto sicmaCavities = sicmaFace.value(u"cavities").toArray();
    QCOMPARE(sicmaCavities.size(), 24);
    for (const auto &point : sicmaCavities) {
        const auto cavity = point.toObject();
        const bool largeTerminal = largeSicma.contains(cavity.value(u"label").toString());
        QCOMPARE(cavity.value(u"contactWidthMm").toDouble(), largeTerminal ? 2.8 : 1.5);
        QVERIFY(cavity.value(u"contactDiameterMaxMm").isUndefined());
    }
    // In mating views, the socket has B on the left. The pin insert has B on the right.
    const QJsonArray letters{u"A"_s, u"B"_s, u"C"_s, u"D"_s};
    for (const auto &pn : {u"AS012-04PN"_s, u"AS112-04PN"_s, u"AS212-04PN"_s, u"AS612-04SN"_s}) {
        const auto part = get(pn);
        const auto ref = pinoutReference(part);
        QVERIFY2(ref.kind == PinoutKind::Insert, qPrintable(pn));
        QCOMPARE(ref.labels, letters);
        QCOMPARE(ref.views.size(), 1);
        const auto face = ref.views.first().toObject();
        QCOMPARE(face.value(u"view").toString(), u"mating"_s);
        const auto points = face.value(u"cavities").toArray();
        QCOMPARE(points.size(), 4);
        const bool socket = pn == u"AS612-04SN";
        QCOMPARE(part.value(u"contacts").toString(), socket ? u"female"_s : u"male"_s);
        const double x[] = {0.5, socket ? 0.2664 : 0.7336, 0.5, socket ? 0.7336 : 0.2664};
        const double y[] = {0.26, 0.444, 0.6328, 0.444};
        for (int i = 0; i < 4; ++i) {
            const auto p = points.at(i).toObject();
            QCOMPARE(p.value(u"label"), letters.at(i));
            QCOMPARE(p.value(u"x").toDouble(), x[i]);
            QCOMPARE(p.value(u"y").toDouble(), y[i]);
        }
    }
    auto mixed = get(u"HDP26-24-9SN"_s);
    QVERIFY(pinoutReference(mixed).kind == PinoutKind::Insert);
    mixed[u"partNumber"] = u"HDP26-24-91SN-P064"_s;
    QVERIFY(pinoutReference(mixed).kind == PinoutKind::Unverified);
    auto previous = get(u"DTM04-4P"_s);
    QVERIFY(pinoutReference(previous).kind == PinoutKind::Physical);
    auto sources = previous.value(u"sources").toArray();
    const int index = previous.value(u"physicalFaces").toArray().first().toObject().value(u"sourceIndex").toInt();
    auto drawing = sources.at(index).toObject();
    drawing[u"status"] = u"superseded"_s;
    sources[index] = drawing;
    previous[u"sources"] = sources;
    QVERIFY(pinoutReference(previous).kind == PinoutKind::Unverified);
    const auto topLeft = [&](const QString &pn) {
        const auto ref = pinoutReference(get(pn));
        return ref.views.at(0).toObject().value(u"cavities").toArray().at(0).toObject().value(u"label").toString();
    };
    QCOMPARE(topLeft(u"DT04-3P"_s), u"A"_s);
    QCOMPARE(topLeft(u"DT06-3S"_s), u"B"_s);
    // TE DTM06-08SX A2, sheet 1. Two ribs up, 1–4 above 8–5.
    const auto eight = pinoutReference(get(u"DTM06-08SA"_s)).views.at(0).toObject().value(u"cavities").toArray();
    QStringList byRow;
    for (const auto &point : eight) byRow << point.toObject().value(u"label").toString();
    QCOMPARE(byRow.join(u','), u"1,2,3,4,8,7,6,5"_s);
    QVERIFY(eight.at(0).toObject().value(u"y").toDouble() < eight.at(4).toObject().value(u"y").toDouble());
    QCOMPARE(topLeft(u"DTM06-08SA-E007"_s), u"4"_s);
    QCOMPARE(topLeft(u"1473416-1"_s), u"1"_s);
    const auto plug = get(u"DTM06-08SA"_s);
    const auto insert = get(u"HD36-18-6SN"_s);
    QVERIFY(pinoutReference(plug).kind == PinoutKind::Physical);
    QVERIFY(pinoutReference(insert).kind == PinoutKind::Insert);
    QVERIFY(!catalogPinoutIllustration(plug).isNull());
    QVERIFY(!catalogPinoutIllustration(insert).isNull());
    for (const auto &field : {u"manufacturer"_s, u"family"_s, u"contacts"_s, u"type"_s,
                              u"partNumber"_s, u"keyCode"_s, u"verification"_s, u"cavityCount"_s}) {
        auto bad = plug;
        bad[field] = u"mismatch"_s;
        QVERIFY2(pinoutReference(bad).kind == PinoutKind::Unverified, qPrintable(field));
    }
    auto wrongLabels = plug;
    wrongLabels[u"cavities"] = QJsonArray{u"X"_s};
    QVERIFY(pinoutReference(wrongLabels).kind == PinoutKind::Unverified);
    LibraryDialog dialog(stock);
    dialog.show();
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *result = named<QTableWidget>(*page, u"Catalog results"_s);
    auto *filter = named<QComboBox>(*page, u"Pinout filter"_s);
    auto *boot = named<QComboBox>(*page, u"Bootability filter"_s);
    auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
    QVERIFY(result && filter && boot && search);
    boot->setCurrentIndex(0);
    page->restrictToCategory(u"connectors"_s);
    for (const auto kind : {PinoutKind::Physical, PinoutKind::Insert, PinoutKind::Pole,
                            PinoutKind::Labels, PinoutKind::Unverified}) {
        filter->setCurrentIndex(filter->findData(int(kind)));
        QCOMPARE(result->rowCount(), counts[kind]);
    }
    filter->setCurrentIndex(filter->findData(int(PinoutKind::Insert)));
    search->setText(u"HD36-18-6SN"_s);
    int chosen = -1;
    for (int i = 0; i < result->rowCount(); ++i)
        if (result->item(i, 2)->text() == u"HD36-18-6SN") chosen = i;
    QVERIFY(chosen >= 0);
    result->selectRow(chosen);
    auto *picture = named<QPushButton>(*page, u"Enlarge insert reference"_s);
    QVERIFY(picture && !picture->isHidden());
    bool opened = false;
    QTimer::singleShot(0, page, [&] {
        auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        QVERIFY(modal);
        const auto close = qScopeGuard([&] { modal->reject(); });
        const auto *text = modal->findChild<QLabel *>(u"catalogPinoutOrientation"_s);
        QVERIFY(text && text->text().contains(u"Insert only"));
        QVERIFY(text->text().contains(u"unverified"));
        opened = true;
    });
    picture->click();
    QVERIFY(opened);
    filter->setCurrentIndex(filter->findData(int(PinoutKind::Physical)));
    QCOMPARE(result->rowCount(), 0);
    QVERIFY(picture->isHidden());
    search->clear();
    page->restrictToCategory(u"heat-shrink"_s);
    QVERIFY(filter->isHidden() && result->rowCount() > 0);
    QCOMPARE(dialog.library(), stock);
}


void TestBootLibrary::countOnlyTwelvePositionPendingCancelAndAccept()
{
    Document doc;
    doc.model()->setUserLibrary(catalogReview123());
    Harness h;
    auto first = testing::connector(u"a"_s, 2);
    first.pins.front().label = u"Custom label"_s;
    auto second = testing::connector(u"b"_s, 2);
    h.connectors = {first,second};
    h.wires = {testing::wire(u"w"_s, PinRef{first.id,first.pins.front().id},
        PinRef{second.id,second.pins.front().id})};
    doc.model()->reset(h);
    ConnectorPanel panel(&doc);
    panel.setConnector(first.id);
    auto *pn = named<QLineEdit>(panel,u"Connector part number"_s);
    auto *status = named<QLabel>(panel,u"Physical connector preview"_s);
    QVERIFY(pn && status);
    bool pending = false, warned = false;
    const auto choose = [&](bool accept) {
        QTimer::singleShot(0, &panel, [&,accept] {
            if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                pending = status->text().contains(u"Housing selection pending: DTM04-12PD"_s)
                    && doc.model()->find<Connector>(first.id)->partNumber.isEmpty();
                warned = message->text().contains(u"12 positions documented"_s)
                    && message->text().contains(u"physical cavity map not yet available"_s);
                if (!accept) { message->button(QMessageBox::Cancel)->click(); return; }
                for (auto *button : message->buttons()) {
                    if (button->text() == u"Use schematic positions") { button->click(); return; }
                }
                message->reject();
            }
        });
        QVERIFY(chooseHousingField(pn,u"DTM04-12PD"_s));
    };
    choose(false);
    QVERIFY(pending && warned);
    QCOMPARE(*doc.model()->find<Connector>(first.id), first);
    QCOMPARE(doc.undoStack()->count(),0);
    pending = warned = false;
    choose(true);
    QVERIFY(pending && warned);
    const auto *chosen = doc.model()->find<Connector>(first.id);
    QVERIFY(chosen);
    QCOMPARE(chosen->partNumber,u"DTM04-12PD"_s);
    QCOMPARE(chosen->manufacturer,u"TE Connectivity"_s);
    QCOMPARE(chosen->pins.size(), size_t(12));
    QCOMPARE(chosen->pins.front().label, first.pins.front().label);
    QVERIFY(chosen->extra.value(u"cavityLabelsUnverified").toBool());
    QCOMPARE(doc.model()->harness().wires, h.wires);
    QVERIFY(status->text().contains(u"exact catalog record found"_s));
    QVERIFY(status->text().contains(u"12 positions documented"_s));
    QVERIFY(status->text().contains(u"Key D"_s));
    QVERIFY(!status->text().contains(u"selection pending"_s));
    QCOMPARE(doc.undoStack()->count(),1);
    doc.undoStack()->undo();
    QCOMPARE(*doc.model()->find<Connector>(first.id),first);
    QCOMPARE(doc.model()->harness().wires,h.wires);
}


void TestBootLibrary::radlokFeedThroughCatalog()
{
    namespace cat = io::catalog;
    const auto stock = beforeCatalogReview130();
    const auto before = catalogReview129();
    QCOMPARE(before.catalogParts.size(), size_t(497));
    const auto file = io::readResource(u":/catalog/updates/amphenol-radlok-2026-12.json"_s);
    QVERIFY(file.has_value());
    const auto bytes = *file;
    const auto preview = cat::previewPack(bytes, before);
    QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
    QCOMPARE(preview.rows.size(), size_t(125)); // 54 F1 + 39 tubular + 24 stamped + 8 pins
    QSet<QString> numbers, aliases;
    for (const auto &row : preview.rows) {
        QCOMPARE(row.change, cat::Change::Add);
        const auto &part = row.incoming;
        QCOMPARE(part.value(u"manufacturer").toString(), u"Amphenol"_s);
        QCOMPARE(part.value(u"cavityCount").toInt(), 1);
        QVERIFY(!part.contains(u"cavities") && !part.contains(u"physicalFaces"));
        const auto number = part.value(u"partNumber").toString();
        const auto alias = part.value(u"details").toObject().value(u"gecPartNumber").toString();
        QVERIFY(!number.isEmpty() && !alias.isEmpty());
        QVERIFY(cat::searchRelevance(part, number) == 0);
        QVERIFY(cat::searchRelevance(part, alias).has_value());
        numbers.insert(number);
        aliases.insert(alias);
    }
    QCOMPARE(numbers.size(), 125);
    QCOMPARE(aliases.size(), 125);
    QCOMPARE(cat::apply(before, preview), stock);
    const auto repeat = cat::previewPack(bytes, stock);
    QVERIFY(repeat.error.isEmpty());
    QCOMPARE(repeat.rows.size(), preview.rows.size());
    for (const auto &row : repeat.rows) QCOMPARE(row.change, cat::Change::Duplicate);
    const auto hits = [&](const QString &query) {
        return std::count_if(stock.catalogParts.begin(), stock.catalogParts.end(),
            [&](const auto &part) { return cat::searchRelevance(part, query).has_value(); });
    };
    QCOMPARE(hits(u"RADLOK"_s), 125);
    QCOMPARE(hits(u"bulk head, Radlok"_s), 54);
    for (auto end : {u"pin-to-pin"_s, u"pin-to-thread"_s, u"pin-to-lug"_s})
        QCOMPARE(hits(u"radlok bulkhead "_s + end), 18); // 6 interfaces x 3 colors
    QCOMPARE(hits(u"radlok screw pin"_s), 8);
    QCOMPARE(hits(u"radlok plug"_s), 63);
    QCOMPARE(hits(u"AC-HA001636"_s), 1);
    const auto *pass = documentedConnector(stock, u"Amphenol"_s, u"RL9080-301-F1OR"_s);
    QVERIFY(pass);
    QVERIFY(pinoutReference(*pass).kind == PinoutKind::Pole);
    QVERIFY(!catalogPinoutIllustration(*pass).isNull());
    QVERIFY(catalogPinoutCaption(*pass).contains(u"One electrical path"));
    const auto details = pass->value(u"details").toObject();
    QCOMPARE(details.value(u"gecPartNumber").toString(), u"AC-HA001636"_s);
    QCOMPARE(details.value(u"panelFastener").toString(), u"M4"_s);
    QCOMPARE(details.value(u"mountingPitchMm").toDouble(), 21.0);
    for (const auto &row : preview.rows) {
        const auto data = row.incoming.value(u"details").toObject();
        if (data.contains(u"currentStatus"))
            QVERIFY(!data.contains(u"drawingCurrentA") && !data.contains(u"ratedCurrentAt40C_A"));
    }
}


void TestBootLibrary::exactMatePreviews()
{
    const auto stock = libraryStore::defaultLibrary();
    const auto *receptacle = documentedConnector(stock, u"TE Connectivity"_s, u"DTM04-4P"_s);
    const auto *plug = documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-4S"_s);
    QVERIFY(receptacle && plug);
    QCOMPARE(receptacle->value(u"physicalFaces").toArray().at(0).toObject().value(u"view").toString(), u"wire-entry"_s);
    QCOMPARE(plug->value(u"physicalFaces").toArray().at(0).toObject().value(u"view").toString(), u"wire-entry"_s);
    QVERIFY(receptacle->value(u"physicalFaces") != plug->value(u"physicalFaces"));
    auto absent = stock;
    std::erase(absent.catalogParts, *plug);
    auto ambiguous = stock;
    ambiguous.catalogParts.push_back(*plug);
    for (const auto *unresolved : {&absent, &ambiguous}) {
        const auto unavailable = catalogMateLinks(*unresolved, *receptacle);
        QVERIFY(unavailable.contains(u"DTM06-4S") && unavailable.contains(u"catalog preview unavailable"));
        QVERIFY(!unavailable.contains(u"tbh:mate/"));
    }
    const auto *autosport = documentedConnector(stock, u"TE Connectivity"_s, u"AS612-04SN"_s);
    QVERIFY(autosport);
    const auto links = catalogMateLinks(stock, *autosport);
    for (const auto &mate : {u"AS012-04PN"_s, u"AS112-04PN"_s, u"AS212-04PN"_s}) QVERIFY(links.contains(mate));
    QCOMPARE(links.count(u"tbh:mate/"), 3);

    Theme theme;
    const auto original = theme.mode();
    const auto reset = qScopeGuard([&] { theme.setMode(original); });
    const auto clickMate = [](QTextBrowser *browser, const QString &number) {
        browser->moveCursor(QTextCursor::Start);
        QVERIFY(browser->find(u"TE Connectivity "_s + number));
        auto cursor = browser->textCursor();
        cursor.setPosition(cursor.selectionStart() + 3);
        browser->setTextCursor(cursor);
        browser->ensureCursorVisible();
        const auto point = browser->cursorRect().center() + QPoint(2, 0);
        QVERIFY(browser->anchorAt(point).startsWith(u"tbh:mate/"));
        QTest::mouseClick(browser->viewport(), Qt::LeftButton, {}, point);
    };
    const auto inspectMate = [&](const QString &number, const QJsonObject &record, bool narrow, bool screenshot) {
        auto *preview = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        QVERIFY(preview);
        const auto close = qScopeGuard([&] { preview->reject(); });
        QVERIFY(preview->windowTitle().endsWith(number));
        auto *pinout = named<QLabel>(*preview, u"Pinout status"_s);
        auto *details = named<QTextBrowser>(*preview, u"Mating connector sources"_s);
        QVERIFY(pinout && details);
        QVERIFY(!preview->findChild<CatalogPhotoPane *>());
        QCOMPARE(pinout->text(), catalogPinoutCaption(record));
        QVERIFY(!catalogConnectorFaceIllustration(record).isNull());
        QVERIFY(details->toHtml().contains(record.value(u"productUrl").toString().toHtmlEscaped()));
        if (narrow) {
            preview->resize(420, 670);
            QCoreApplication::processEvents();
            auto *pinoutPane = named<QWidget>(*preview, u"Pinout pane"_s);
            QVERIFY(pinoutPane && pinoutPane->width() > 300);
        }
        const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
        if (screenshot && !out.isEmpty())
            QVERIFY(preview->grab().save(QDir(out).filePath(u"129-mate-preview.png"_s)));
        if (narrow) QTest::keyClick(preview, Qt::Key_Escape);
        else {
            QPushButton *back = nullptr;
            for (auto *button : preview->findChildren<QPushButton *>())
                if (button->text() == u"Back") back = button;
            QVERIFY(back);
            QTest::mouseClick(back, Qt::LeftButton);
        }
    };

    Theme::Mode mode = Theme::Mode::Light;
    theme.setMode(mode);
    LibraryDialog library(stock);
    auto *page = library.findChild<CatalogPage *>();
    auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
    auto *rows = named<QTableWidget>(*page, u"Catalog results"_s);
    auto *browser = named<QTextBrowser>(*page, u"Catalog part details"_s);
    QVERIFY(search && rows && browser);
    if (auto *tabs = library.findChild<QTabWidget *>()) tabs->setCurrentWidget(page);
    library.show();
    search->setText(u"DTM04-4P"_s);
    auto row = -1;
    for (int i = 0; i < rows->rowCount(); ++i)
        if (rows->item(i, 2)->text() == u"DTM04-4P") row = i;
    QVERIFY(row >= 0);
    rows->selectRow(row);
    QTimer::singleShot(40, &library, [&] { inspectMate(u"DTM06-4S"_s, *plug, false, true); });
    clickMate(browser, u"DTM06-4S"_s);
    QCOMPARE(rows->currentRow(), row);
    QCOMPARE(search->text(), u"DTM04-4P"_s);
    QCOMPARE(library.library(), stock);

    theme.setMode(Theme::Mode::Dark);
    Document doc;
    doc.model()->setUserLibrary(stock);
    auto harness = testing::sample();
    auto &connector = harness.connectors.front();
    connector.manufacturer = u"TE Connectivity"_s;
    connector.partNumber = u"DTM06-4S"_s;
    connector.extra[u"catalogRef"] = catalogReference(*plug);
    doc.model()->reset(harness);
    QTimer::singleShot(0, &library, [&] {
        auto *face = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        QVERIFY(face);
        const auto close = qScopeGuard([&] { face->reject(); });
        auto *compatibility = named<QTextBrowser>(*face, u"Connector compatibility and sources"_s);
        QVERIFY(compatibility);
        QTimer::singleShot(40, face, [&] { inspectMate(u"DTM04-4P"_s, *receptacle, true, false); });
        clickMate(compatibility, u"DTM04-4P"_s);
        QCOMPARE(QApplication::activeModalWidget(), face);
    });
    showConnectorPreview(&doc, connector.id, &library);
    QCOMPARE(doc.model()->harness(), harness);
    QCOMPARE(doc.undoStack()->count(), 0);
}

