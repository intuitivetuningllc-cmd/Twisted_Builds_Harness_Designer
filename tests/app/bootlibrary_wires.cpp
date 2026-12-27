// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"

void TestBootLibrary::catalogReview134Pro8WireProperties()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto original = QDir(temporary.path()).filePath(u"Pro8_Partly_Wired_Test.tbh"_s);
    QVERIFY(QFile::copy(u":/test-projects/Pro8_Partly_Wired_Test.tbh"_s, original));
    QString error;
    Theme theme;
    MainWindow window(&theme);
    auto *document = window.findChild<Document *>();
    auto *selection = window.findChild<SelectionModel *>();
    auto *dock = window.findChild<QDockWidget *>(u"propertiesDock"_s);
    QVERIFY(document && selection && dock);
    auto *scroll = qobject_cast<QScrollArea *>(dock->widget());
    QVERIFY(scroll);
    auto *properties = qobject_cast<PropertiesPanel *>(scroll->widget());
    QVERIFY(properties);
    document->model()->setUserLibrary(libraryStore::defaultLibrary());
    QVERIFY2(document->open(original, &error), qPrintable(error));
    const auto loaded = document->model()->harness().wires.front();
    QVERIFY(describeWireEnd(document->model()->harness(), loaded.endA).endsWith(u"A2"));
    QVERIFY(describeWireEnd(document->model()->harness(), loaded.endB).endsWith(u"B2"));
    Selection chosen;
    chosen.wires.insert(loaded.id);
    selection->setSelection(chosen);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    if (qEnvironmentVariableIsSet("TBH_134_EXPECTED_DPR")) {
        const auto expected = qEnvironmentVariable("TBH_134_EXPECTED_DPR").toDouble();
        QVERIFY(std::abs(window.devicePixelRatioF() - expected) < 0.01);
    }
    qInfo("PRO 8 Properties device pixel ratio %.3f", double(window.devicePixelRatioF()));
    qInfo("First frame dock %d, content %d, viewport %d", dock->width(), properties->width(), scroll->viewport()->width());
    QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
    QVERIFY(properties->width() <= scroll->viewport()->width());
    QCOMPARE(document->model()->harness().wires.front(), loaded);

    auto *panel = qobject_cast<WirePanel *>(properties->currentWidget());
    QVERIFY(panel);
    auto *family = named<QComboBox>(*panel, u"Wire type"_s);
    auto *gauge = named<QComboBox>(*panel, u"Gauge size"_s);
    auto *number = named<QLineEdit>(*panel, u"Part number"_s);
    QVERIFY(family && gauge && number && number->isReadOnly());
    for (const auto &label : {u"TXL"_s, u"GXL"_s, u"SXL"_s, u"M22759/18"_s, u"M22759/32"_s})
        QVERIFY(family->findText(label) >= 0 && family->findText(label) == family->findData(label));
    const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
    const auto capture = [&](const QString &filename) {
        QApplication::processEvents();
        return evidence.isEmpty() || window.grab().save(QDir(evidence).filePath(filename));
    };
    QVERIFY(capture(u"134-properties-first-frame.png"_s));
    const auto selectFamily = [&](const QString &name) {
        const int index = family->findData(name);
        QVERIFY(index >= 0);
        family->setCurrentIndex(index);
        emit family->activated(index);
    };
    selectFamily(u"M22759/32"_s);
    QCOMPARE(document->model()->harness().wires.front().gauge, loaded.gauge);
    QVERIFY(number->text().isEmpty());
    gauge->setEditText(u"20"_s);
    emit gauge->lineEdit()->editingFinished();
    QCOMPARE(number->text(), u"M22759/32-20-29"_s);
    QCOMPARE(calc::wireOuterDiameter(document->model()->library(), document->model()->harness().wires.front()).odMm, 1.27);
    QVERIFY(capture(u"134-wire-properties.png"_s));
    selectFamily(u"M22759/18"_s);
    const auto assigned = document->model()->harness().wires.front();
    QCOMPARE(assigned.gauge, (Gauge{20, GaugeSystem::Awg}));
    QCOMPARE(assigned.baseColor, loaded.baseColor);
    QCOMPARE(assigned.stripeColor, loaded.stripeColor);
    QCOMPARE(number->text(), u"M22759/18-20-29"_s);
    const auto diameter = calc::wireOuterDiameter(document->model()->library(), assigned);
    QCOMPARE(diameter.odMm, 1.2954);
    QVERIFY(diameter.estimated);
    const auto bundle = calc::bundleDiameter(document->model()->harness(), document->model()->library(), {assigned.id});
    QCOMPARE(bundle.estimatedWireIds, std::vector<QString>{assigned.id});
    auto fitLibrary = document->model()->library();
    auto fitHarness = document->model()->harness();
    const auto pin = std::get<PinRef>(assigned.endA);
    auto housing = std::find_if(fitHarness.connectors.begin(), fitHarness.connectors.end(), [&](const auto &c) {
        return c.id == pin.connectorId;
    });
    QVERIFY(housing != fitHarness.connectors.end());
    auto cavity = std::find_if(housing->pins.begin(), housing->pins.end(), [&](const auto &p) { return p.id == pin.pinId; });
    QVERIFY(cavity != housing->pins.end());
    cavity->sealPartNumber = u"TEST-SEAL-RANGE"_s;
    PinPart seal;
    seal.kind = PinPartKind::Seal;
    seal.partNumber = cavity->sealPartNumber;
    seal.insulationMinMm = 1.0;
    seal.insulationMaxMm = 1.5;
    fitLibrary.pinParts.push_back(seal);
    std::vector<calc::Problem> problems;
    calc::addPartProblems(fitHarness, fitLibrary, problems);
    QVERIFY(std::any_of(problems.cbegin(), problems.cend(), [](const auto &problem) {
        return problem.code == DiagnosticCode::SealInsulationDiameter
            && problem.message.contains(u"estimated family insulation diameter");
    }));
    const auto bill = bom::buildBom(document->model()->harness(), document->model()->library());
    QCOMPARE(bill.cutList.front().wireTypeName, u"M22759/18-20-29"_s);
    QCOMPARE(bill.wires.front().wireTypeId, assigned.wireTypeId);
    gauge->setEditText(u"10"_s);
    emit gauge->lineEdit()->editingFinished();
    QVERIFY(number->text().isEmpty());
    QVERIFY(document->model()->harness().wires.front().wireTypeId.isEmpty());
    QCOMPARE(family->currentText(), u"M22759/18"_s);
    document->undoStack()->undo();
    QCOMPARE(number->text(), u"M22759/18-20-29"_s);
    document->undoStack()->redo();
    QVERIFY(number->text().isEmpty());
    document->undoStack()->undo();
    const QDir output(evidence.isEmpty() ? temporary.path() : evidence);
    const auto project = output.filePath(u"CatalogReview134_Pro8_Tefzel.tbh"_s);
    QVERIFY2(document->saveAs(project, &error), qPrintable(error));
    Document reopened;
    reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(project, &error), qPrintable(error));
    QCOMPARE(reopened.model()->harness().wires.front(), assigned);
    QVERIFY(calc::wireOuterDiameter(reopened.model()->library(), assigned).estimated);

    // Exercise each family through the native editor, then reopen the actual save.
    for (const auto &name : {u"M22759/32"_s,u"M22759/18"_s,u"TXL"_s}) {
        const auto prior = document->model()->harness().wires.front();
        selectFamily(name);
        const auto selected = document->model()->harness().wires.front();
        QCOMPARE(selected.gauge, (Gauge{20,GaugeSystem::Awg}));
        QCOMPARE(family->currentText(),name);
        const auto matches=matchingWireArticles(document->model()->library(),selected);
        if (matches.size()==1) QCOMPARE(selected.wireTypeId,matches.front()->id);
        else {
            QVERIFY(selected.wireTypeId.isEmpty());
            QVERIFY(number->text().isEmpty());
            QCOMPARE(selected.extra.value(u"wireFamily").toString(),name);
        }
        document->undoStack()->undo();
        QCOMPARE(document->model()->harness().wires.front(),prior);
        document->undoStack()->redo();
        QCOMPARE(document->model()->harness().wires.front(),selected);
        const auto path=temporary.filePath(name.section(u'/',-1)+u".tbh"_s);
        QVERIFY2(document->writeCopy(path,&error),qPrintable(error));
        Document restored;
        restored.model()->setUserLibrary(libraryStore::defaultLibrary());
        QVERIFY2(restored.open(path,&error),qPrintable(error));
        QCOMPARE(restored.model()->harness().wires.front(),selected);
        WirePanel reopenedPanel(&restored);
        reopenedPanel.setWires({selected.id});
        const auto *reopenedFamily=named<QComboBox>(reopenedPanel,u"Wire type"_s);
        QVERIFY(reopenedFamily);
        QCOMPARE(reopenedFamily->currentText(),name);
    }
    document->undoStack()->undo();
    QCOMPARE(document->model()->harness().wires.front(),assigned);

    const auto priorFont = QApplication::font();
    const auto restore = qScopeGuard([&] { QApplication::setFont(priorFont); });
    window.resize(1450, 820);
    for (const bool enlarged : {false, true}) {
        if (enlarged) {
            auto font = priorFont;
            font.setPointSizeF(priorFont.pointSizeF() * 1.4);
            QApplication::setFont(font);
        }
        for (int width : {360, 390, 540, 360}) {
            dock->setFixedWidth(width);
            QApplication::processEvents();
            QCOMPARE(dock->width(), width);
            QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
            QVERIFY(properties->width() <= scroll->viewport()->width());
            QVERIFY(number->isVisible() && number->width() > 0);
        }
    }

    auto testHarness = document->model()->harness();
    auto &connector = testHarness.connectors.front();
    connector.label = QString(95, u'W');
    connector.description = u"Diagnostic wiring description. "_s.repeated(12);
    const auto connectorId = connector.id;
    FreeEnd lead;
    lead.id = u"width-lead"_s;
    lead.label = QString(150, u'W');
    FreeEnd eyelet = lead;
    eyelet.id = u"width-eyelet"_s;
    eyelet.kind = FreeEndKind::Eyelet;
    eyelet.terminalPartNumber = QString(150, u'A');
    testHarness.freeEnds.insert(testHarness.freeEnds.end(), {lead, eyelet});
    const auto a = testing::node(u"width-a"_s, LayoutNodeType::Branch, {});
    const auto b = testing::node(u"width-b"_s, LayoutNodeType::Branch, {});
    testHarness.layoutNodes.insert(testHarness.layoutNodes.end(), {a, b});
    const auto branch = testing::segment(u"width-branch"_s, a.id, b.id, 100);
    testHarness.layoutSegments.push_back(branch);
    document->model()->reset(testHarness);
    Selection connectorSelection, leadSelection, eyeletSelection, branchSelection;
    connectorSelection.connectors.insert(connectorId);
    leadSelection.freeEnds.insert(lead.id);
    eyeletSelection.freeEnds.insert(eyelet.id);
    branchSelection.layoutSegments.insert(branch.id);
    for (const auto &item : {connectorSelection, leadSelection, eyeletSelection, branchSelection}) {
        selection->setSelection(item);
        QApplication::processEvents();
        QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
        QVERIFY(properties->currentWidget()->width() <= scroll->viewport()->width());
    }
}


void TestBootLibrary::catalogReview134DeliberateArticle()
{
    Library library = libraryStore::defaultLibrary();
    const auto existing = std::find_if(library.catalogParts.cbegin(), library.catalogParts.cend(), [](const auto &part) {
        return wireOrderingDesignation(part) == u"M22759/32-20-29";
    });
    QVERIFY(existing != library.catalogParts.cend());
    auto alternate = *existing;
    alternate[u"manufacturer"] = u"Regression fixture"_s;
    alternate[u"partNumber"] = u"TEST-EXACT-20-29"_s;
    const auto alternateId = catalogReference(alternate);
    library.catalogParts.push_back(alternate);
    Document doc;
    doc.model()->setUserLibrary(library);
    auto harness = testing::sample();
    auto &w = harness.wires.front();
    w.gauge = {20, GaugeSystem::Awg};
    w.baseColor = u"RED"_s;
    w.stripeColor = u"WHT"_s;
    w.wireTypeId.clear();
    doc.model()->reset(harness);
    WirePanel panel(&doc);
    panel.setWires({w.id});
    auto *family = named<QComboBox>(panel, u"Wire type"_s);
    auto *article = named<QComboBox>(panel, u"Wire article"_s);
    auto *number = named<QLineEdit>(panel, u"Part number"_s);
    QVERIFY(family && article && number);
    family->setCurrentIndex(family->findData(u"M22759/32"_s));
    emit family->activated(family->currentIndex());
    QCOMPARE(article->count(), 3);
    QVERIFY(doc.model()->harness().wires.front().wireTypeId.isEmpty() && number->text().isEmpty());
    article->setCurrentIndex(article->findData(alternateId));
    emit article->activated(article->currentIndex());
    QCOMPARE(doc.model()->harness().wires.front().wireTypeId, alternateId);
    QCOMPARE(number->text(), u"M22759/32-20-29"_s);
    doc.undoStack()->undo();
    QVERIFY(number->text().isEmpty());
    doc.undoStack()->redo();
    QCOMPARE(article->currentData().toString(), alternateId);
}


void TestBootLibrary::catalogReview133CatalogAndFixtures()
{
    namespace cat = io::catalog;
    QString error;
    const auto stock = beforeCatalogReview134();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(stock.catalogParts.size(), size_t(1001));
    const auto *yellow = documentedConnector(stock, u"BMW"_s, u"61131378419"_s);
    const auto *white = documentedConnector(stock, u"BMW"_s, u"61131378417"_s);
    QVERIFY(yellow && white);
    const auto yellowName = u"E30 Euro ellipsoid • Outer low beam • yellow right-angle two-way housing"_s;
    const auto whiteName = u"E30 Euro ellipsoid • Inner high beam • white right-angle two-way housing"_s;
    const auto *eaton = documentedConnector(stock, u"Eaton"_s, u"8STA61620PN"_s);
    QVERIFY(eaton);

    LibraryDialog dialog(stock);
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    auto *verification = named<QComboBox>(*page, u"Verification filter"_s);
    auto *split = page->findChild<QSplitter *>();
    QVERIFY(search && table && verification && split);
    QTemporaryDir temporary;
    const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
    const QDir output(evidence.isEmpty() ? temporary.path() : evidence);
    const auto capture = [&](QWidget &widget, const QString &name) {
        return evidence.isEmpty() || widget.grab().save(output.filePath(name));
    };
    const QMap<QString, QString> names{{u"61131378419"_s, yellowName}, {u"61131378417"_s, whiteName}};
    const auto results = [&] {
        QMap<QString, QString> visible;
        for (int row = 0; row < table->rowCount(); ++row)
            visible[table->item(row, 2)->text()] = table->item(row, 9)->text();
        return visible;
    };
    dialog.show();
    for (const auto &category : {QString(), u"connectors"_s}) {
        page->restrictToCategory(category);
        for (const auto &query : {u"E30"_s, u"smiley"_s}) {
            search->setText(query);
            QCOMPARE(results(), names);
        }
        for (const auto &query : {u"E30 yellow"_s, u"yellow E30"_s, u"E30, low"_s, u"outer low"_s, u"61131378419"_s}) {
            search->setText(query);
            QCOMPARE(results(), (QMap<QString, QString>{{u"61131378419"_s, yellowName}}));
        }
        for (const auto &query : {u"E30 inside"_s, u"E30 high beam"_s, u"61131378417"_s}) {
            search->setText(query);
            QCOMPARE(results(), (QMap<QString, QString>{{u"61131378417"_s, whiteName}}));
        }
        search->setText(u"white high"_s);
        QCOMPARE(table->item(0, 2)->text(), u"61131378417"_s);
        QVERIFY(!results().contains(u"61131378419"_s));
    }
    search->setText(u"E30"_s);
    table->horizontalHeader()->resizeSection(9, 525);
    table->horizontalHeader()->moveSection(table->horizontalHeader()->visualIndex(2), 0);
    table->horizontalHeader()->moveSection(table->horizontalHeader()->visualIndex(9), 1);
    split->setSizes({760, 330});
    table->horizontalScrollBar()->setValue(0);
    table->selectRow(0);
    QVERIFY(capture(dialog, u"133-bmw-e30-connectors.png"_s));

    search->clear();
    page->restrictToCategory(u"wires-cables"_s);
    QCOMPARE(table->rowCount(), 156);
    QVERIFY(capture(dialog, u"133-wire-inventory.png"_s));
    const int referenceFilter = verification->findData(u"supplier-reference"_s);
    QVERIFY(referenceFilter >= 0);
    verification->setCurrentIndex(referenceFilter);
    QCOMPARE(table->rowCount(), 513);
    QVERIFY(capture(dialog, u"133-supplier-wires.png"_s));
    search->setText(u"M22759/33-26-06"_s);
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->item(0, 2)->text(), u"M22759/33-26-06"_s);
    verification->setCurrentIndex(0);
    search->setText(u"216375-002"_s);
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->item(0, 2)->text(), u"216375-002"_s);

    const auto bmwPack = [](const Library &library) {
        const auto file = io::readResource(u":/catalog/updates/bmw-e30-connectors-2026-12.json"_s);
        if (!file) qFatal("Missing BMW update");
        return cat::previewPack(*file, library);
    };
    auto legacy = beforeCatalogReview133();
    QCOMPARE(legacy.catalogParts.size(), size_t(845));
    const auto add = bmwPack(legacy);
    QVERIFY2(add.error.isEmpty(), qPrintable(add.error));
    legacy = cat::apply(legacy, add);
    QCOMPARE(cat::withUserLabel(legacy, *yellow).value(u"userLabel").toString(), yellowName);
    cat::setUserLabel(legacy, *yellow, QString());
    cat::setUserLabel(legacy, *white, u"Workshop • high beam"_s);
    const auto repeat = bmwPack(legacy);
    QVERIFY(repeat.error.isEmpty());
    for (const auto &row : repeat.rows) QCOMPARE(row.change, cat::Change::Duplicate);
    const auto restored = io::deserializeLibrary(io::serializeLibrary(cat::apply(legacy, repeat)), &error);
    QVERIFY2(restored, qPrintable(error));
    QVERIFY(cat::withUserLabel(*restored, *yellow).value(u"userLabel").toString().isEmpty());
    QCOMPARE(cat::withUserLabel(*restored, *white).value(u"userLabel").toString(), u"Workshop • high beam"_s);

    Document document;
    document.model()->setUserLibrary(stock);
    Harness harness;
    harness.info.name = u"CatalogReview1.33 BMW housings, Eaton pinout and metric wire"_s;
    harness.info.units = Units::Millimeters;
    for (const auto *part : {yellow, white, eaton}) {
        auto connector = testing::connector(u"c"_s + QString::number(harness.connectors.size() + 1),
                                            part->value(u"cavityCount").toInt());
        connector.partNumber = part->value(u"partNumber").toString();
        connector.manufacturer = part->value(u"manufacturer").toString();
        connector.extra[u"catalogRef"] = catalogReference(*part);
        if (part == eaton) {
            const auto labels = pinoutReference(*part).labels;
            for (qsizetype i = 0; i < labels.size(); ++i) connector.pins[size_t(i)].label = labels.at(i).toString();
        } else {
            for (auto &pin : connector.pins) {
                pin.label = u""_s;
                pin.terminalPartNumber = part == yellow ? u"61130007445"_s : u"61130007446"_s;
            }
        }
        harness.connectors.push_back(connector);
        harness.library.catalogParts.push_back(*part);
    }
    harness.schematic.placements[u"c1"_s].position = {80, 80};
    harness.schematic.placements[u"c2"_s].position = {560, 80};
    harness.schematic.placements[u"c3"_s].position = {80, 300};
    for (int i = 0; i < 6; ++i) {
        const auto id = u"lead"_s + QString::number(i);
        FreeEnd lead;
        lead.id = id;
        lead.label = i < 2 ? u"Metric sample"_s : u"Cable sample"_s;
        harness.freeEnds.push_back(lead);
        harness.schematic.placements[id].position = {i % 2 == 0 ? 340.0 : 560.0, 330.0 + 48.0 * (i / 2)};
    }
    auto wire = testing::wire(u"metric"_s, FreeEndRef{u"lead0"_s}, FreeEndRef{u"lead1"_s});
    wire.gauge = {0.35, GaugeSystem::Mm2};
    wire.baseColor = u"ORN"_s;
    harness.wires.push_back(wire);
    const Gauge boundary{1.0, GaugeSystem::Mm2};
    for (const auto &label : {u"1"_s, u"2"_s}) {
        auto connection = testing::wire(u"boundary"_s + label, PinRef{u"c1"_s, u"c1"_s + label},
                                        PinRef{u"c2"_s, u"c2"_s + label});
        connection.gauge = boundary;
        harness.wires.push_back(connection);
    }
    harness.wires.push_back(testing::wire(u"can-a"_s, FreeEndRef{u"lead2"_s}, FreeEndRef{u"lead3"_s}));
    harness.wires.push_back(testing::wire(u"can-b"_s, FreeEndRef{u"lead4"_s}, FreeEndRef{u"lead5"_s}));
    const std::vector<QString> conductors{u"can-a"_s, u"can-b"_s};
    auto cable = testing::cable(u"can"_s, u"Shielded CAN pair"_s, conductors);
    cable.source = CableSource::Bought;
    harness.cables.push_back(cable);
    document.model()->reset(harness);
    const auto wirePart = std::find_if(stock.catalogParts.cbegin(), stock.catalogParts.cend(), [](const auto &part) {
        return part.value(u"partNumber").toString() == u"28487"
            && part.value(u"manufacturer").toString() == u"HELUKABEL";
    });
    QVERIFY(wirePart != stock.catalogParts.cend());
    WirePanel panel(&document);
    panel.setWires({wire.id});
    auto *type = named<QComboBox>(panel, u"Wire type"_s);
    QVERIFY(type);
    const auto &library = document.model()->library();
    const auto *projected = library.wireType(catalogReference(*wirePart));
    QVERIFY(projected);
    const int wireIndex = type->findData(projected->extra.value(u"wireFamily").toString());
    QVERIFY(wireIndex >= 0);
    QVERIFY(!type->itemText(wireIndex).contains(u"approx."));
    type->setCurrentIndex(wireIndex);
    QVERIFY(QMetaObject::invokeMethod(type, "activated", Q_ARG(int, wireIndex)));
    const auto &selected = document.model()->harness().wires.front();
    QCOMPARE(selected.gauge, (Gauge{0.35, GaugeSystem::Mm2}));
    const auto diameter = calc::wireOuterDiameter(document.model()->library(), selected);
    QCOMPARE(diameter.odMm, 1.3);
    QVERIFY(!diameter.estimated);
    panel.show();
    QVERIFY(capture(panel, u"133-wire-selection.png"_s));
    const auto cables = catalogCables(document.model()->library(), 2);
    QCOMPARE(cables.size(), size_t(2));
    QMap<QString, double> cableDiameters;
    for (const auto *choice : cables)
        cableDiameters[choice->value(u"partNumber").toString()] = choice->value(u"jacketMm").toDouble();
    QCOMPARE(cableDiameters, (QMap<QString, double>{{u"CB3729-000"_s, 3.63}, {u"325411-000"_s, 3.43}}));
    QVERIFY(catalogCables(document.model()->library(), 0).empty());
    QVERIFY(catalogCables(document.model()->library(), 3).empty());
    CablePanel cablePanel(&document);
    cablePanel.setCable(cable.id);
    auto *chooseCable = named<QPushButton>(cablePanel, u"Choose Cable from Catalog…"_s);
    QVERIFY(chooseCable && chooseCable->isEnabled());
    bool selectedCable = false;
    QTimer::singleShot(0, [&] {
        if (auto *picker = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
            const auto cableItems = picker->comboBoxItems();
            const auto can = std::find_if(cableItems.cbegin(), cableItems.cend(), [](const auto &item) {
                return item.contains(u"CB3729-000");
            });
            selectedCable = cableItems.size() == 2 && can != cableItems.cend();
            if (selectedCable) picker->setTextValue(*can);
            picker->accept();
        }
    });
    chooseCable->click();
    QVERIFY(selectedCable);
    const auto &built = document.model()->harness();
    QCOMPARE(built.cables.front().partNumber, u"CB3729-000"_s);
    QCOMPARE(built.cables.front().jacketOdMm, std::optional(3.63));
    const auto bundle = calc::bundleDiameter(built, document.model()->library(), conductors);
    QCOMPARE(bundle.wireCount, 2);
    QVERIFY(bundle.estimatedWireIds.empty());
    QVERIFY(std::abs(bundle.diameterMm - 3.63 / std::sqrt(built.settings.packingFactor)) < 1e-9);
    const auto choices = pinPartChoices(document.model()->library(), u"61131378419"_s,
                                        PinPartKind::Terminal, catalogReference(*yellow));
    for (const auto &number : {u"61130007445"_s, u"61130007446"_s}) {
        const auto choice = std::find_if(choices.cbegin(), choices.cend(), [&](const auto &item) {
            return item.partNumber == number;
        });
        QVERIFY(choice != choices.cend() && choice->madeForHousing && choice->part);
        QCOMPARE(calc::wireSizeFit(*choice->part, boundary), calc::Fit::Fits);
    }
    const auto project = output.filePath(u"CatalogReview133_Library.tbh"_s);
    QVERIFY2(document.saveAs(project, &error), qPrintable(error));
    Document reopened;
    QVERIFY2(reopened.open(project, &error), qPrintable(error));
    QCOMPARE(reopened.model()->harness().connectors, harness.connectors);
    QCOMPARE(reopened.model()->harness().wires.front().wireTypeId, catalogReference(*wirePart));
    QCOMPARE(reopened.model()->harness().cables.front().jacketOdMm, std::optional(3.63));
    QMap<QString, int> repairLeads;
    int seals = 0;
    for (const auto &part : bom::buildBom(reopened.model()->harness(), reopened.model()->library()).parts) {
        if (part.category == bom::PartCategory::Terminal) repairLeads[part.partNumber] += part.quantity;
        if (part.category == bom::PartCategory::Seal) seals += part.quantity;
    }
    QCOMPARE(repairLeads, (QMap<QString, int>{{u"61130007445"_s, 2}, {u"61130007446"_s, 2}}));
    QCOMPARE(seals, 0);
    const auto *savedHousing = catalogPartByReference(reopened.model()->library(), catalogReference(*yellow));
    QVERIFY(savedHousing);
    QCOMPARE(savedHousing->value(u"userLabel").toString(), yellowName);
}


void TestBootLibrary::realWireAndHousingProjectRoundTrip()
{
    const Library baseline = libraryStore::defaultLibrary();
    Document doc;
    doc.model()->setUserLibrary(baseline);
    Harness h;
    auto male = testing::connector(u"a"_s, 4);
    male.partNumber = u"DTM04-4P"_s;
    male.manufacturer = u"TE Connectivity"_s;
    male.pins.front().terminalPartNumber = u"0460-202-2031"_s;
    auto female = testing::connector(u"b"_s, 1);
    h.connectors = {male, female};
    doc.model()->reset(h);
    ConnectorPanel panel(&doc);
    panel.setConnector(female.id);
    auto *part = named<QLineEdit>(panel, u"Connector part number"_s);
    QVERIFY(part);
    QVERIFY(chooseHousingField(part,u"DTM06-4S"_s));
    h = doc.model()->harness();
    QCOMPARE(h.connectors[1].partNumber, u"DTM06-4S"_s);
    QCOMPARE(h.connectors[1].pins.size(), size_t(4));
    QVERIFY(!h.connectors[1].extra.value(u"cavityLabelsUnverified").toBool());
    h.connectors[1].pins.front().terminalPartNumber = u"0462-201-2031"_s;
    Wire wire = testing::wire(u"w"_s, PinRef{male.id, male.pins.front().id},
        PinRef{female.id, h.connectors[1].pins.front().id});
    wire.gauge = Gauge{20, GaugeSystem::Awg};
    const auto it = std::find_if(baseline.catalogParts.begin(), baseline.catalogParts.end(), [](const auto &record) {
        return record.value(u"partNumber").toString() == u"2160053004";
    });
    QVERIFY(it != baseline.catalogParts.end());
    wire.wireTypeId = catalogReference(*it);
    h.wires = {wire};
    h.layoutNodes = {testing::node(u"n1"_s, LayoutNodeType::Connector, male.id),
                     testing::node(u"n2"_s, LayoutNodeType::Connector, female.id)};
    h.layoutSegments = {testing::segment(u"s"_s, u"n1"_s, u"n2"_s, 300)};
    doc.model()->reset(h);
    const auto before = bom::buildBom(doc.model()->harness(), doc.model()->library());
    QCOMPARE(before.wires.size(), size_t(1));
    QCOMPARE(before.wires.front().pieces, 1);
    QVERIFY(before.wires.front().wireTypeName.contains(u"2160053004"_s));
    QTemporaryDir dir;
    QString error;
    QVERIFY2(doc.saveAs(dir.filePath(u"real-wire.tbh"_s), &error), qPrintable(error));
    Document reopened;
    reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(dir.filePath(u"real-wire.tbh"_s), &error), qPrintable(error));
    const auto &restored = reopened.model()->harness();
    QCOMPARE(restored.wires.front().wireTypeId, wire.wireTypeId);
    QVERIFY(restored.wires.front().endA == wire.endA && restored.wires.front().endB == wire.endB);
    QCOMPARE(restored.connectors[0].partNumber, male.partNumber);
    QCOMPARE(restored.connectors[1].partNumber, u"DTM06-4S"_s);
    QCOMPARE(restored.connectors[0].pins.front().terminalPartNumber, u"0460-202-2031"_s);
    QVERIFY(!restored.connectors[1].extra.value(u"cavityLabelsUnverified").toBool());
    QCOMPARE(restored.layoutSegments.front().lengthMm, 300.0);
    const auto after = bom::buildBom(restored, reopened.model()->library());
    QCOMPARE(after.wires.size(), before.wires.size());
    QCOMPARE(after.wires.front().wireTypeId, before.wires.front().wireTypeId);
    QCOMPARE(after.wires.front().wireTypeName, before.wires.front().wireTypeName);
    QCOMPARE(after.wires.front().lengthMm, before.wires.front().lengthMm);
    QCOMPARE(after.parts.size(), before.parts.size());
    for (size_t n = 0; n < before.parts.size(); ++n) {
        QCOMPARE(after.parts[n].partNumber, before.parts[n].partNumber);
        QCOMPARE(after.parts[n].quantity, before.parts[n].quantity);
    }
}

