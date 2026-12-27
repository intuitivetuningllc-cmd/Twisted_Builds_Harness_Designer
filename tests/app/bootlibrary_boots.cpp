// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"
#include <QDateTime>
#include <QElapsedTimer>

void TestBootLibrary::catalogBootabilityAndPublicLinks()
{
    const auto testProfile = QCoreApplication::applicationName();
    QCoreApplication::setApplicationName(testProfile + u"-bootability"_s);
    const auto restoreProfile = qScopeGuard([&] { QCoreApplication::setApplicationName(testProfile); });
    const auto stock = libraryStore::defaultLibrary();
    const ConnectorBootIndex boots(stock);
    const auto exact = [&](const QString &pn) {
        return documentedConnector(stock, u"TE Connectivity"_s, pn);
    };
    const auto *dtm = exact(u"DTM06-4S"_s);
    const auto *dtp = exact(u"DTP06-4S"_s);
    const auto *suffix = exact(u"DTP06-4S-C015"_s);
    const auto *eaton = documentedConnector(stock, u"SOURIAU"_s, u"8STA60103PN"_s);
    const auto *header = documentedConnector(stock, u"Eaton"_s, u"8STA21626PA499"_s);
    QVERIFY(dtm && dtp && suffix && eaton && header);
    QCOMPARE(boots.status(*dtm), ConnectorBootStatus::Exact);
    QCOMPARE(boots.status(*dtp), ConnectorBootStatus::Exact);
    QCOMPARE(boots.status(*suffix), ConnectorBootStatus::Unverified);
    QCOMPARE(boots.status(*eaton), ConnectorBootStatus::Unverified);
    QCOMPARE(boots.status(*header), ConnectorBootStatus::Excluded);
    QCOMPARE(boots.exact(*dtp).size(), size_t(2));
    QVERIFY(boots.exact(*suffix).empty());
    QVERIFY(boots.exact(*eaton).empty());
    QVERIFY(catalogConnectorFaceIllustration(*eaton).isNull());
    QVERIFY(catalogDescriptionLinks(stock, *eaton).contains(u"Adapter documented"));
    auto mismatchedExclusion = *header;
    mismatchedExclusion[u"partNumber"] = u"8STA21626PN499"_s;
    QCOMPARE(boots.status(mismatchedExclusion), ConnectorBootStatus::Inapplicable);

    const auto product = u"https://www.prowireusa.com/p-38-dtm06-4s.html"_s;
    QVERIFY(isCatalogPublicLink(product));
    CatalogLinkRecorder recorder;
    QDesktopServices::setUrlHandler(u"https"_s, &recorder, "open");
    const auto restore = qScopeGuard([] { QDesktopServices::unsetUrlHandler(u"https"_s); });
    const QStringList invalid{u"file:///secret.png"_s, u"javascript:alert(1)"_s,
        u"data:image/png,a"_s, u"https://user:pass@www.te.com/"_s, u"https://127.0.0.1/"_s,
        u"https://www.te.com:8080/"_s, u"https://service.local/a"_s,
        u"https://www.buydeutsch.com/products/DTM06-4S"_s, u"http://www.te.com/"_s};
    for (const auto &url : invalid) {
        QVERIFY2(!isCatalogPublicLink(url), qPrintable(url));
        QVERIFY(!openCatalogPublicLink(QUrl(url)));
    }
    auto unsafe = *dtm;
    auto details = unsafe.value(u"details").toObject();
    auto urls = details.value(u"imageLinks").toArray();
    auto image = urls.at(0).toObject();
    image[u"label"] = u"<img src=\"https://www.te.com/prefetch\">"_s;
    urls[0] = image;
    details[u"imageLinks"] = urls;
    unsafe[u"details"] = details;
    const auto rendered = catalogDescriptionLinks(stock, unsafe);
    QVERIFY(rendered.contains(u"&lt;img"));
    QVERIFY(!rendered.contains(u"<img"));
    image[u"url"] = invalid.front();
    urls[0] = image;
    details[u"imageLinks"] = urls;
    unsafe[u"details"] = details;
    QVERIFY(!io::catalog::recordError(unsafe).isEmpty());

    LibraryDialog dialog(stock);
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    auto *browser = named<QTextBrowser>(*page, u"Catalog part details"_s);
    auto *filter = named<QComboBox>(*page, u"Bootability filter"_s);
    QVERIFY(search && table && browser && filter);
    dialog.resize(1024, 720);
    dialog.show();
    page->restrictToCategory(u"connectors"_s);
    const auto *headerView = table->horizontalHeader();
    QCOMPARE(headerView->visualIndex(8), headerView->visualIndex(7) + 1);
    QVERIFY2(headerView->sectionViewportPosition(8) + headerView->sectionSize(8) <= table->viewport()->width(),
        qPrintable(u"Bootable ends at %1; table viewport width %2; dialog width %3"_s.arg(
            headerView->sectionViewportPosition(8)+headerView->sectionSize(8)).arg(table->viewport()->width()).arg(dialog.width())));
    filter->setCurrentIndex(filter->findText(u"Yes"_s));
    search->setText(u"DTM06-4S"_s);
    QCOMPARE(table->item(0, 2)->text(), u"DTM06-4S"_s);
    QCOMPARE(table->item(0, 8)->text(), u"Yes"_s);
    table->selectRow(0);
    const auto content = browser->toPlainText();
    const auto mateAt = content.indexOf(u"Mates with");
    const auto bootAt = content.indexOf(u"Boot options");
    const auto imageAt = content.indexOf(u"Product images");
    const auto docsAt = content.indexOf(u"Technical documentation");
    QVERIFY(mateAt >= 0 && mateAt < bootAt && bootAt < imageAt && imageAt < docsAt);
    QVERIFY(content.contains(u"DTM04-4P") && content.contains(u"DTM4S-BT"));
    QVERIFY(recorder.opened.isEmpty());
    const auto link = browser->document()->find(u"Product page · ProWire USA"_s);
    QCOMPARE(link.charFormat().anchorHref(), product);
    QVERIFY(QMetaObject::invokeMethod(browser, "anchorClicked", Q_ARG(QUrl, QUrl(product))));
    QCOMPARE(recorder.opened, QList<QUrl>{QUrl(product)});
    search->clear();
    page->restrictToCategory(u"heat-shrink"_s);
    QVERIFY(filter->isHidden() && table->isColumnHidden(7) && table->isColumnHidden(8));
    QCOMPARE(table->rowCount(), 48);
    LibraryDialog reopened(stock);
    QCOMPARE(named<QComboBox>(reopened, u"Bootability filter"_s)->currentText(), u"Yes"_s);
}


void TestBootLibrary::catalogReview135BootsAndBreakout()
{
    QString error;
    const auto stock = libraryStore::defaultLibrary(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(stock.catalogParts.size(), size_t(currentStockCount));
    QCOMPARE(stock.catalogParts.size() - beforeCatalogReview135().catalogParts.size(), size_t(additionsSince134));
    const auto find = [&](QStringView number) -> const QJsonObject * {
        for (const auto &record : stock.catalogParts)
            if (record.value(u"partNumber").toString() == number) return &record;
        return nullptr;
    };
    const auto *plain = find(u"878495-000");
    const auto *coated = find(u"259472-000");
    QVERIFY(plain && coated && catalogReference(*plain) != catalogReference(*coated));
    QCOMPARE(plain->value(u"openings").toArray().size(), 2);
    QVERIFY(coated->value(u"openings").toArray().isEmpty());
    QCOMPARE(find(u"090186-000")->value(u"bootKind").toString(), u"45-degree"_s);
    const auto *breakout = find(u"820055-000");
    QVERIFY(breakout);
    QCOMPARE(breakoutOpeningLabels(*breakout), (QStringList{u"H"_s, u"J"_s, u"K"_s, u"L"_s}));
    size_t previous = 0;
    for (const auto &ref : libraryStore::bundledSupplierReferences()) {
        const auto target = ref.toObject().value(u"matchedCatalogRef").toString();
        if (target.isEmpty()) continue;
        QVERIFY2(catalogPartByReference(stock, target), qPrintable(ref.toObject().value(u"referenceKey").toString()));
        ++previous;
    }
    QCOMPARE(previous, size_t(596));
    const auto *rectangular = find(u"214A521-25-0");
    QVERIFY(rectangular);
    const auto axes = rectangular->value(u"openings").toArray();
    QCOMPARE(axes.size(), 3);
    QVERIFY(axes.at(1).toObject().value(u"recoveredIdMm").isUndefined());
    QCOMPARE(axes.at(1).toObject().value(u"recoveredNominalMm").toDouble(), 10.7);
    QVERIFY(rectangular->value(u"details").toObject().value(u"applicationHold").toString().contains(u"12.446 mm"));

    ConnectorBootIndex index(stock);
    const auto *dtm = documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-4S-E007"_s);
    const auto *dtp = documentedConnector(stock, u"TE Connectivity"_s, u"DTP04-2P"_s);
    const auto *eaton = find(u"8STA61620PN");
    QVERIFY(dtm && dtp && eaton);
    const auto suggested = index.applications(*dtm);
    QVERIFY(std::any_of(suggested.cbegin(), suggested.cend(), [](const auto &entry) {
        return entry.boot->value(u"partNumber").toString() == u"806786-000" && entry.evidence.value(u"basis").toString() == u"supplier";
    }));
    const auto dtpChoices = index.exact(*dtp);
    QVERIFY(std::none_of(dtpChoices.cbegin(), dtpChoices.cend(), [](const auto *entry) {
        return entry->value(u"partNumber").toString() == u"DTP2P-BT";
    }));
    QVERIFY(eaton->value(u"details").toObject().value(u"bootApplicationHold").toString().contains(u"222K153"));
    for (const auto &app : index.applications(*eaton))
        QVERIFY(app.boot->value(u"partNumber").toString() != u"878514-000");
    const auto *autosport = find(u"AS612-04SN");
    QVERIFY(autosport);
    QCOMPARE(index.exact(*autosport).size(), size_t(2));
    QCOMPARE(index.exact(*eaton).size(), size_t(1));

    const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
    LibraryDialog libraryDialog(stock);
    libraryDialog.resize(1100, 760);
    auto *search = named<QLineEdit>(libraryDialog, u"Search parts and sources"_s);
    auto *table = named<QTableWidget>(libraryDialog, u"Catalog results"_s);
    auto *spec = named<QTextBrowser>(libraryDialog, u"Catalog part details"_s);
    QVERIFY(search && table && spec);
    libraryDialog.show();
    for (const auto &query : {u"202A"_s, u"202A111"_s, u"202D"_s, u"202K"_s, u"202K132"_s, u"202K232"_s,
                              u"222K"_s, u"222K152"_s, u"224W"_s, u"301A"_s, u"322A"_s, u"382A"_s, u"462A"_s,
                              u"Raychem"_s, u"DTM06-4S-E007"_s, u"DT06-4S-E008"_s, u"SUPERSEAL"_s, u"RT-375"_s}) {
        search->setText(query);
        QVERIFY2(table->rowCount() > 0, qPrintable(query));
    }
    auto *supplier = [&] {
        for (auto *box : libraryDialog.findChildren<QCheckBox *>())
            if (box->text().contains(u"Supplier references")) return box;
        return static_cast<QCheckBox *>(nullptr);
    }();
    QVERIFY(supplier && !supplier->isChecked());
    search->setText(u"RT-564"_s);
    QCOMPARE(table->rowCount(), 0);
    supplier->setChecked(true);
    QVERIFY(table->rowCount() > 0);
    supplier->setChecked(false);
    search->setText(u"202K132-25-0"_s);
    QVERIFY(table->rowCount() >= 1);
    QCOMPARE(table->item(0,2)->text(), u"202K132-25-0 (878495-000)"_s);
    table->selectRow(0);
    QVERIFY(spec->toPlainText().contains(u"30 mm (1.18110236 in)"));
    QVERIFY(spec->toPlainText().contains(u"freely recovered maximum"));
    if (!evidence.isEmpty()) QVERIFY(libraryDialog.grab().save(QDir(evidence).filePath(u"135-raychem-boot-details.png"_s)));
    libraryDialog.hide();

    Harness harness;
    harness.info.name = u"CatalogReview1.35 four-leg breakout"_s;
    LayoutNode junction;
    junction.id = u"branch"_s;
    junction.type = LayoutNodeType::Branch;
    harness.layoutNodes.push_back(junction);
    const std::array positions{QPointF(-220, 0), QPointF(220, 0), QPointF(0, -170), QPointF(0, 170)};
    for (int i = 0; i < 4; ++i) {
        LayoutNode end;
        end.id = u"end-%1"_s.arg(i + 1);
        end.type = LayoutNodeType::Branch;
        end.position = positions.at(size_t(i));
        harness.layoutNodes.push_back(end);
        LayoutSegment segment;
        segment.id = u"leg-%1"_s.arg(i + 1);
        segment.label = u"Leg %1"_s.arg(i + 1);
        segment.nodeA = junction.id;
        segment.nodeB = end.id;
        segment.lengthMm = 100;
        harness.layoutSegments.push_back(segment);
    }
    Document doc;
    doc.model()->setUserLibrary(stock);
    doc.model()->reset(harness);
    LayoutNodePanel panel(&doc);
    panel.setNode(junction.id);
    panel.resize(580, 265);
    panel.show();
    auto *choose = [&] {
        for (auto *button : panel.findChildren<QPushButton *>())
            if (button->text().startsWith(u"Choose Breakout Boot")) return button;
        return static_cast<QPushButton *>(nullptr);
    }();
    QVERIFY(choose && choose->isEnabled());
    const auto assign = [&](bool include) {
        QTimer driver;
        int phase = 0;
        connect(&driver, &QTimer::timeout, &panel, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            const auto close = qScopeGuard([&] { if (phase < 0) dialog->reject(); });
            if (dialog->windowTitle() == u"Choose Breakout Boot" && phase == 0) {
                phase = -1;
                auto *query = named<QLineEdit>(*dialog, u"Search catalog choices"_s);
                auto *results = named<QListWidget>(*dialog, u"Catalog choice results"_s);
                auto *buttons = dialog->findChild<QDialogButtonBox *>();
                QVERIFY(query && results && buttons);
                query->setText(u"462A011-25-0"_s);
                QCOMPARE(results->count(), 1);
                QTest::mouseClick(results->viewport(), Qt::LeftButton, Qt::NoModifier, results->visualItemRect(results->item(0)).center());
                auto *ok = buttons->button(QDialogButtonBox::Ok);
                QVERIFY(ok && ok->isEnabled());
                phase = 1;
                ok->click();
            } else if (dialog->windowTitle() == u"Map Breakout Openings" && phase == 1) {
                phase = -1;
                auto *box = dialog->findChild<QCheckBox *>();
                auto *buttons = dialog->findChild<QDialogButtonBox *>();
                QVERIFY(box && buttons && !box->isChecked());
                auto *ok = buttons->button(QDialogButtonBox::Ok);
                QVERIFY(ok);
                int i = 0;
                for (auto *open : dialog->findChildren<QComboBox *>()) open->setCurrentIndex(++i);
                QCOMPARE(i, 4);
                QVERIFY(ok->isEnabled());
                if (include) {
                    auto *min = named<QDoubleSpinBox>(*dialog, u"Minimum finished OD for Leg 2"_s);
                    auto *max = named<QDoubleSpinBox>(*dialog, u"Maximum finished OD for Leg 2"_s);
                    QVERIFY(min && max);
                    min->setValue(7.5);
                    QVERIFY(!ok->isEnabled());
                    max->setValue(8.0);
                    QVERIFY(ok->isEnabled());
                }
                box->setChecked(include);
                if (include && !evidence.isEmpty())
                    QVERIFY(dialog->grab().save(QDir(evidence).filePath(u"135-breakout-opening-map.png"_s)));
                phase = 2;
                ok->click();
            }
        });
        driver.start(15);
        choose->click();
        driver.stop();
        QCOMPARE(phase, 2);
    };
    const auto quantity = [](const Harness &project, const Library &library) {
        int result = 0;
        for (const auto &item : bom::buildBom(project, library).parts)
            if (item.category == bom::PartCategory::Boot && item.partNumber == u"820055-000") result += item.quantity;
        return result;
    };
    assign(false);
    QCOMPARE(quantity(doc.model()->harness(), doc.model()->library()), 0);
    const auto *assigned = doc.model()->find<LayoutNode>(junction.id);
    QVERIFY(assigned);
    QCOMPARE(assigned->extra.value(u"breakoutOpenings").toObject().size(), 4);
    QCOMPARE(calc::evaluateBreakoutBoot(doc.model()->harness(), doc.model()->library(), *assigned, *breakout).status,
             calc::InstalledBootStatus::Unknown);
    assign(true);
    QCOMPARE(quantity(doc.model()->harness(), doc.model()->library()), 1);
    auto changed = doc.model()->harness();
    changed.layoutSegments.pop_back();
    QCOMPARE(quantity(changed, doc.model()->library()), 0);
    const QTemporaryDir temp;
    const auto project = QDir(qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", temp.path())).filePath(u"CatalogReview1.35_Breakout_Test.tbh"_s);
    QVERIFY2(doc.saveAs(project, &error), qPrintable(error));
    Document reopened;
    QVERIFY2(reopened.open(project, &error), qPrintable(error));
    QVERIFY(catalogPartByReference(reopened.model()->library(), catalogReference(*breakout)));
    QCOMPARE(quantity(reopened.model()->harness(), reopened.model()->library()), 1);
    const auto *saved = reopened.model()->find<LayoutNode>(junction.id);
    QVERIFY(saved);
    const auto fit = calc::evaluateBreakoutBoot(reopened.model()->harness(), reopened.model()->library(), *saved, *breakout);
    QCOMPARE(fit.status, calc::InstalledBootStatus::Conditional);
    QVERIFY(fit.condition.contains(u"at J"));
}


void TestBootLibrary::universalBootCandidateDiscovery()
{
    const auto stock = libraryStore::defaultLibrary();
    const ConnectorBootIndex index(stock);
    const auto *standard = documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-4S"_s);
    const auto *adapter = documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-4S-E007"_s);
    QVERIFY(standard && adapter);
    const auto a = index.candidates(*standard), b = index.candidates(*adapter);
    QCOMPARE(a.size(), b.size());
    QVERIFY(a.size() >= 164);
    QSet<QString> names;
    for (const auto *part : a) {
        QCOMPARE(part->value(u"type").toString(), u"connector-boot"_s);
        names.insert(part->value(u"partNumber").toString());
    }
    for (const auto &pn : {u"DTM4S-BT"_s, u"DTM4S-BT-BK"_s, u"RBT-DTM4"_s, u"806786-000"_s, u"396040-000"_s})
        QVERIFY2(names.contains(pn), qPrintable(pn));
    // Absence of a documented direct pairing no longer removes a candidate.
    QVERIFY(a.size() > index.exact(*standard).size());
    QVERIFY(b.size() > index.exact(*adapter).size());
    for (const auto &part : stock.catalogParts) {
        if (part.value(u"category").toString() != u"connectors" || part.value(u"cavityCount").toInt() < 1) continue;
        QVERIFY2(!catalogPinoutIllustration(part).isNull(), qPrintable(part.value(u"partNumber").toString()));
    }
}


void TestBootLibrary::catalogReview130InstalledDtpBoot()
{
    Document doc;
    const auto stock = libraryStore::defaultLibrary();
    doc.model()->setUserLibrary(stock);
    Harness h;
    h.info.name = u"CatalogReview1.30 standard DTP boot"_s;
    auto c = testing::connector(u"c101"_s, 4);
    c.label = u"C101"_s;
    c.manufacturer = u"TE Connectivity"_s;
    c.partNumber = u"DTP06-4S"_s;
    const auto *housing = documentedConnector(stock, c.manufacturer, c.partNumber);
    QVERIFY(housing);
    c.extra[u"catalogRef"] = catalogReference(*housing);
    h.connectors.push_back(c);
    auto end = testing::connector(u"c102"_s, 4);
    end.label = u"C102"_s;
    h.connectors.push_back(end);
    h.wires = {testing::wire(u"installed-dtp"_s, PinRef{c.id, c.pins.front().id}, PinRef{end.id, end.pins.front().id})};
    doc.model()->reset(h);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir out(qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", directory.path()));
    QString error;
    QVERIFY2(doc.saveAs(out.filePath(u"CatalogReview130_DTP_Boot.tbh"_s), &error), qPrintable(error));
    HousingBootPanel panel(&doc);
    panel.setConnector(c.id);
    auto *boot = named<QComboBox>(panel, u"Connector boot"_s);
    QVERIFY(boot);
    int documentedRows = 0;
    for (int i=1; i<boot->count(); ++i)
        if (boot->itemData(i,Qt::UserRole+1).toInt()==int(calc::ConnectorBootCandidateState::DocumentedApplication)) ++documentedRows;
    QCOMPARE(documentedRows, 2);
    QVERIFY(boot->findText(u"DTP4S-BT"_s, Qt::MatchStartsWith) > 0);
    QVERIFY(boot->findText(u"DTM4S-BT"_s, Qt::MatchStartsWith) < 0);
    QCOMPARE(boot->currentText(), u"None"_s);
    const int row = boot->findText(u"DTP4S-BT-EN"_s, Qt::MatchStartsWith);
    QVERIFY(row > 0);
    emit boot->activated(row);
    const auto *current = doc.model()->find<Connector>(c.id);
    QVERIFY(current);
    QCOMPARE(current->partNumber, c.partNumber);
    QCOMPARE(current->extra.value(u"bootPartNumber").toString(), u"DTP4S-BT-EN"_s);
    QCOMPARE(doc.model()->harness().wires, h.wires);
    if (!qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR").isEmpty()) {
        panel.resize(440, 150);
        panel.show();
        QTest::qWait(30);
        QVERIFY(panel.grab().save(out.filePath(u"130-dtp-boot-properties.png"_s)));
    }
    doc.undoStack()->undo();
    QCOMPARE(*doc.model()->find<Connector>(c.id), c);
    doc.undoStack()->redo();
    const auto path = directory.filePath(u"reopened-dtp.tbh"_s);
    QVERIFY2(doc.saveAs(path, &error), qPrintable(error));
    Document reopened;
    reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(path, &error), qPrintable(error));
    const auto result = bom::buildBom(reopened.model()->harness(), reopened.model()->library());
    const auto number = [&](QStringView value) {
        return std::find_if(result.parts.begin(), result.parts.end(), [&](const auto &line) {
            return line.partNumber == value;
        });
    };
    auto plug = number(u"DTP06-4S"), installed = number(u"DTP4S-BT-EN");
    QVERIFY(plug != result.parts.end() && installed != result.parts.end());
    QCOMPARE(plug->quantity, 1);
    QCOMPARE(installed->quantity, 1);
    QVERIFY(number(u"DTP4S-BT") == result.parts.end());
    const auto parts = bom::sectionToCsv(result, bom::CsvSection::Parts, Units::Millimeters);
    QVERIFY(parts.contains(u"DTP06-4S") && parts.contains(u"DTP4S-BT-EN"));
}


void TestBootLibrary::linkedHousingAndBootProperties_data()
{
    QTest::addColumn<QString>("standard");
    QTest::addColumn<QString>("adapter");
    QTest::addColumn<QString>("standardBoot");
    QTest::addColumn<QString>("adapterBoot");
    QTest::addColumn<QString>("fixture");
    QTest::addColumn<QString>("statePrefix");
    QTest::addColumn<int>("positions");
    QTest::newRow("DTM4") << u"DTM06-4S"_s << u"DTM06-4S-E007"_s << u"DTM4S-BT"_s << u"RBT-DTM4"_s
        << u"CatalogReview127_DTM"_s << u"dtm"_s << 4;
    QTest::newRow("DT2") << u"DT06-2S"_s << u"DT06-2S-E008"_s << u"DT2S-BT"_s << u"RBT-DT2"_s
        << u"CatalogReview128_DT2"_s << u"dt2"_s << 2;
    QTest::newRow("DT4") << u"DT06-4S"_s << u"DT06-4S-E008"_s << u"DT4S-BT"_s << u"RBT-DT4"_s
        << u"CatalogReview128_DT4"_s << u"dt4"_s << 4;
}


void TestBootLibrary::linkedHousingAndBootProperties()
{
    QFETCH(QString, standard);
    QFETCH(QString, adapter);
    QFETCH(QString, standardBoot);
    QFETCH(QString, adapterBoot);
    QFETCH(QString, fixture);
    QFETCH(QString, statePrefix);
    QFETCH(int, positions);
    const bool nonNative = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([=] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nonNative); });
    Document doc;
    doc.model()->setUserLibrary(libraryStore::defaultLibrary());
    auto harness = testing::sample();
    harness.info.name = standard + u" housing and boot selection example"_s;
    harness.schematic.placements[u"ecu"_s].position = {80, 180};
    harness.schematic.placements[u"lamp"_s].position = {680, 40};
    harness.schematic.placements[u"sensor"_s].position = {680, 310};
    harness.schematic.placements[u"sp"_s].position = {480, 185};
    harness.schematic.placements[u"fl"_s].position = {720, 185};
    harness.layoutNodes[0].position = {40, 120};
    harness.layoutNodes[1].position = {340, 120};
    harness.layoutNodes[2].position = {790, 120};
    harness.layoutNodes[3].position = {340, 240};
    harness.layoutNodes[4].position = {340, 320};
    harness.layoutNodes.push_back(testing::node(u"n6"_s, LayoutNodeType::Connector, u"lamp"_s));
    harness.layoutNodes.back().position = {340, -100};
    harness.layoutSegments.push_back(testing::segment(u"seg5"_s, u"n2"_s, u"n6"_s, 220));
    const QStringList colors{u"RED"_s, u"BLK"_s, u"BLK"_s, u"WHT"_s, u"BLU"_s};
    for (size_t i = 0; i < harness.wires.size(); ++i) {
        auto &wire = harness.wires[i];
        wire.baseColor = colors.at(qsizetype(i));
        wire.gauge = Gauge{20, GaugeSystem::Awg};
        wire.lengthOverrideMm.reset();
    }
    auto &plug = harness.connectors.front();
    if (positions == 2) {
        plug.pins.resize(2);
        harness.wires.resize(3);
    }
    plug.manufacturer = u"TE Connectivity"_s;
    plug.partNumber = standard;
    const auto *housing = documentedConnector(doc.model()->library(), plug);
    QVERIFY(housing);
    plug.extra[u"catalogRef"] = catalogReference(*housing);
    plug.extra[u"catalogType"] = housing->value(u"type");
    plug.gender = Gender::Female;
    plug.label = u"C101"_s;
    plug.description = u"Engine harness interface"_s;
    plug.notes = u"Example wiring only. Select and verify contacts separately."_s;
    plug.pins[0].circuitText = u"Sensor supply"_s;
    plug.pins[1].circuitText = u"Return"_s;
    if (positions == 4) {
        plug.pins[2].circuitText = u"Sensor signal"_s;
        plug.pins[3].circuitText = u"Lamp"_s;
    }
    std::reverse(plug.pins.begin(), plug.pins.end());
    doc.model()->reset(harness);
    ConnectorPanel schematic(&doc);
    LayoutNodePanel layout(&doc);
    schematic.setConnector(plug.id);
    layout.setNode(harness.layoutNodes.front().id);
    auto *variant = named<QComboBox>(schematic, u"Housing variant"_s);
    auto *boot = named<QComboBox>(schematic, u"Connector boot"_s);
    auto *layoutVariant = named<QComboBox>(layout, u"Housing variant"_s);
    auto *layoutBoot = named<QComboBox>(layout, u"Connector boot"_s);
    auto *status = named<QLabel>(layout, u"Boot compatibility"_s);
    auto *number = named<QLineEdit>(schematic, u"Connector part number"_s);
    QVERIFY(variant && boot && layoutVariant && layoutBoot && status && number);
    auto output = qEnvironmentVariable("TBH_SCREENSHOT_DIR");
    if (output.isEmpty()) output = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
    const auto capture = [&](const QString &state) {
        if (output.isEmpty()) return true;
        schematic.resize(880, 870);
        layout.resize(570, layout.sizeHint().height());
        // Render the property sheets directly. No activation or focus transfer.
        const QDir dir(output);
        return schematic.grab().save(dir.filePath(u"schematic-"_s + statePrefix + u'-' + state + u".png"_s))
            && layout.grab().save(dir.filePath(u"layout-"_s + statePrefix + u'-' + state + u".png"_s));
    };
    QString error;
    const auto example = [&](const QString &name) {
        if (output.isEmpty()) return true;
        return doc.writeCopy(QDir(output).filePath(name), &error);
    };
    const auto current = [&] { return *doc.model()->find<Connector>(plug.id); };
    QCOMPARE(variant->count(), 2);
    {
        int documentedRows = 0;
        for (int i=1;i<boot->count();++i) {
            const auto state = calc::ConnectorBootCandidateState(boot->itemData(i,Qt::UserRole+1).toInt());
            QVERIFY(state != calc::ConnectorBootCandidateState::Incompatible && state != calc::ConnectorBootCandidateState::Held);
            if (state == calc::ConnectorBootCandidateState::DocumentedApplication) ++documentedRows;
        }
        QCOMPARE(documentedRows, 2);
        if (standard != u"DTM06-4S"_s) {
            const int black = boot->findText(standardBoot+u"-BK"_s, Qt::MatchStartsWith);
            QVERIFY(black > 0);
            QCOMPARE(boot->itemData(black,Qt::UserRole+1).toInt(),int(calc::ConnectorBootCandidateState::DocumentedApplication));
        }
    }
    QCOMPARE(variant->currentData().toString(), plug.partNumber);
    QVERIFY(boot->itemText(1).contains(standardBoot));
    QVERIFY(variant->isEnabled());
    QVERIFY(capture(u"standard"_s));
    QVERIFY2(example(fixture + u".tbh"_s), qPrintable(error));
    emit boot->activated(1);
    QCOMPARE(current().extra.value(u"bootPartNumber").toString(), standardBoot);
    QCOMPARE(layoutBoot->currentIndex(), 1);
    QVERIFY(!layoutVariant->isEnabled());
    QVERIFY(capture(u"standard-booted"_s));
    const auto withStandardBoot = current();
    QVERIFY(chooseHousingField(number, adapter));
    QCOMPARE(current(), withStandardBoot);
    QCOMPARE(doc.undoStack()->count(), 1);
    doc.undoStack()->undo();
    QCOMPARE(current(), plug);
    QVERIFY(layoutVariant->isEnabled());

    bool answered = false;
    const auto answer = [&](const QString &choice, int delay = 0) {
        answered = false;
        QTimer::singleShot(delay, &doc, [&,choice] {
            auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!message) return;
            for (auto *button : message->buttons()) {
                if (button->text() == choice) {
                    answered = true;
                    button->click();
                    return;
                }
            }
            message->reject();
        });
    };
    answer(u"Stay with "_s + standard, 20);
    emit variant->activated(variant->findData(adapter));
    QTRY_VERIFY(answered);
    QCOMPARE(current(), plug);
    QCOMPARE(doc.undoStack()->index(), 0);
    answer(u"Switch to "_s + adapter, 20);
    emit layoutVariant->activated(layoutVariant->findData(adapter));
    QTRY_VERIFY(answered);
    QCOMPARE(current().partNumber, adapter);
    QCOMPARE(current().pins, plug.pins);
    QCOMPARE(current().description, plug.description);
    QCOMPARE(current().notes, plug.notes);
    QCOMPARE(doc.model()->harness().wires, harness.wires);
    QCOMPARE(number->text(), adapter);
    {
        int documentedRows = 0;
        for (int i=1;i<boot->count();++i) {
            const auto state = calc::ConnectorBootCandidateState(boot->itemData(i,Qt::UserRole+1).toInt());
            QVERIFY(state != calc::ConnectorBootCandidateState::Incompatible);
            if (state == calc::ConnectorBootCandidateState::Held) {
                QVERIFY(boot->itemText(i).contains(u"878798-000"));
                QVERIFY(boot->itemData(i,Qt::UserRole+2).toBool());
            }
            if (state == calc::ConnectorBootCandidateState::DocumentedApplication) ++documentedRows;
        }
        QCOMPARE(documentedRows, standard == u"DTM06-4S"_s ? 2 : 1);
        if (standard == u"DTM06-4S"_s) {
            const int failed = boot->findText(u"202A111-25-0"_s, Qt::MatchStartsWith);
            QVERIFY(failed > 0);
            QVERIFY(boot->itemText(failed).contains(u"Estimated J failure"));
            QCOMPARE(boot->itemData(failed,Qt::UserRole+1).toInt(),int(calc::ConnectorBootCandidateState::AdditionalInformation));
        }
    }
    QCOMPARE(boot->currentIndex(), 0);
    QVERIFY(!current().extra.contains(u"bootPartNumber"));
    QVERIFY(boot->itemText(1).contains(adapterBoot));
    QVERIFY(status->text().contains(u"adapter"_s));
    const auto switched = statePrefix == u"dtm" ? u"e007"_s : u"e008"_s;
    QVERIFY(capture(switched));
    emit layoutBoot->activated(1);
    const auto booted = current();
    QCOMPARE(booted.extra.value(u"bootPartNumber").toString(), adapterBoot);
    QCOMPARE(booted.extra.value(u"bootCatalogRef").toString(), boot->currentData().toString());
    QCOMPARE(doc.undoStack()->index(), 2);
    QVERIFY(!variant->isEnabled());
    QVERIFY(capture(switched + u"-booted"_s));
    const auto bootedFixture = statePrefix == u"dtm" ? u"CatalogReview127"_s : fixture;
    QVERIFY2(example(bootedFixture + u"_Booted.tbh"_s), qPrintable(error));
    doc.undoStack()->undo();
    QVERIFY(!current().extra.contains(u"bootPartNumber"));
    QCOMPARE(current().partNumber, adapter);
    doc.undoStack()->undo();
    QCOMPARE(current(), plug);
    doc.undoStack()->redo();
    doc.undoStack()->redo();
    QCOMPARE(current(), booted);

    QTemporaryDir temp;
    const auto path = temp.filePath(u"booted.tbh"_s);
    QVERIFY2(doc.saveAs(path, &error), qPrintable(error));
    Document reopened;
    reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(path, &error), qPrintable(error));
    QCOMPARE(*reopened.model()->find<Connector>(plug.id), booted);
    const auto bill = bom::buildBom(reopened.model()->harness(), reopened.model()->library());
    QCOMPARE(std::count_if(bill.parts.begin(), bill.parts.end(), [&](const auto &line) {
        return line.category == bom::PartCategory::Boot && line.partNumber == adapterBoot && line.quantity == 1;
    }), 1);
    const auto csv = bom::sectionToCsv(bill, bom::CsvSection::Parts, Units::Millimeters);
    QVERIFY(csv.contains(u"Connector,"_s + adapter + u','));
    QVERIFY(csv.contains(u',' + adapterBoot + u','));
    QVERIFY(!csv.contains(u',' + standard + u','));
    QVERIFY(!csv.contains(u',' + standardBoot + u','));
    QCOMPARE(reopened.model()->harness().wires, harness.wires);
    emit boot->activated(0);
    QVERIFY(!current().extra.contains(u"bootCatalogRef"));
    QCOMPARE(layoutBoot->currentIndex(), 0);
    answer(u"Switch to "_s + standard);
    QVERIFY(chooseHousingField(number, plug.partNumber));
    QVERIFY(answered);
    QCOMPARE(current().partNumber, plug.partNumber);
    QCOMPARE(current().pins, plug.pins);
    QCOMPARE(doc.model()->harness().wires, harness.wires);

    Connector nonstandard = current();
    nonstandard.pins.front().label = u"Custom"_s;
    doc.model()->update(nonstandard);
    QVERIFY(!variant->isEnabled());
    QVERIFY(chooseHousingField(number, adapter));
    QCOMPARE(current(), nonstandard);
    layout.setNode(u"n2"_s); // Branch, no connector.
    QCOMPARE(layoutVariant->count(), 0);
    QCOMPARE(layoutBoot->count(), 0);
    schematic.setConnector(harness.connectors.back().id);
    QCOMPARE(variant->count(), 0);
    QCOMPARE(boot->count(), 0);
}


void TestBootLibrary::layoutDt4MouseSwitch_data()
{
    QTest::addColumn<bool>("partial");
    QTest::newRow("stock") << false;
    QTest::newRow("partly-updated") << true;
}


void TestBootLibrary::layoutDt4MouseSwitch()
{
    const auto stock = libraryStore::defaultLibrary();
    QFETCH(bool, partial);
    auto profile = stock;
    if (partial) {
        profile = catalogReview127();
        for (const auto &part : stock.catalogParts) {
            const auto number = part.value(u"partNumber").toString();
            if (number == u"DT06-4S-E008" || number == u"RBT-DT4") profile.catalogParts.push_back(part);
        }
    }
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
    const auto out = partial ? QString() : evidence;
    const auto source = qEnvironmentVariable("TBH_128_DT4_FIXTURE",
        QDir(evidence).filePath(u"CatalogReview128_DT4.tbh"_s));
    const auto fixture = temp.filePath(u"CatalogReview128_DT4.tbh"_s);
    QString error;
    if (QFile::exists(source)) {
        QVERIFY(QFile::copy(source, fixture));
    } else {
        auto harness = testing::sample();
        auto &connector = harness.connectors.front();
        connector.label = u"C101"_s;
        connector.manufacturer = u"TE Connectivity"_s;
        connector.partNumber = u"DT06-4S"_s;
        connector.gender = Gender::Female;
        const auto *sourcePart = documentedConnector(stock, connector);
        QVERIFY(sourcePart);
        connector.extra[u"catalogRef"] = catalogReference(*sourcePart);
        connector.pins.front().circuitText = u"Sensor supply"_s;
        connector.notes = u"Keep original connector notes"_s;
        std::reverse(connector.pins.begin(), connector.pins.end());
        harness.layoutNodes[0].position = {40,120};
        harness.layoutNodes[1].position = {340,120};
        harness.layoutNodes[2].position = {790,120};
        harness.layoutNodes[3].position = {340,240};
        harness.layoutNodes[4].position = {340,320};
        harness.library.catalogParts = {*sourcePart};
        QVERIFY2(io::writeTbhFile(fixture, harness, &error), qPrintable(error));
    }

    Theme theme;
    MainWindow window(&theme);
    auto *doc = window.findChild<Document *>();
    auto *layout = window.findChild<LayoutEditor *>();
    auto *properties = window.findChild<PropertiesPanel *>();
    QVERIFY(doc && layout && properties);
    doc->model()->setUserLibrary(profile);
    QVERIFY(window.openFile(fixture));
    for (auto *tabs : window.findChildren<QTabWidget *>())
        if (tabs->indexOf(layout) >= 0) tabs->setCurrentWidget(layout);
    auto *projectDock = window.findChild<QDockWidget *>(u"projectDock"_s);
    auto *problemsDock = window.findChild<QDockWidget *>(u"problemsDock"_s);
    QVERIFY(projectDock && problemsDock);
    const bool showProject = !projectDock->isHidden(), showProblems = !problemsDock->isHidden();
    const auto restoreDocks = qScopeGuard([&] {
        projectDock->setVisible(showProject);
        problemsDock->setVisible(showProblems);
    });
    projectDock->hide();
    problemsDock->hide();
    window.showMaximized();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *view = layout->view();
    QTRY_VERIFY(view->isVisible());
    QCoreApplication::processEvents();
    view->zoomToFit();
    const auto before = doc->model()->harness().connectors.front();
    const auto wires = doc->model()->harness().wires;
    const auto *node = doc->model()->find<LayoutNode>(u"n1"_s);
    QVERIFY(node);
    const auto *scene = qobject_cast<const LayoutScene *>(view->scene());
    QVERIFY(scene);
    auto *item = scene->nodeItem(node->id);
    QVERIFY(item);
    const auto targetPoint = view->mapFromScene(item->mapToScene(item->labelRect().center()));
    const bool offscreen = QGuiApplication::platformName() == u"offscreen";
    const auto viewport = view->viewport()->rect();
    if (!offscreen) {
        const auto coordinates = u"C101 at (%1, %2) in a %3 × %4 viewport at Qt scale %5"_s
            .arg(targetPoint.x()).arg(targetPoint.y()).arg(viewport.width()).arg(viewport.height()).arg(view->devicePixelRatioF());
        QVERIFY2(viewport.contains(targetPoint), qPrintable(coordinates));
    }
    if (!out.isEmpty()) {
        const auto point = view->viewport()->mapTo(view, targetPoint);
        const double scale = view->devicePixelRatioF();
        const QJsonObject location{{u"offsetX"_s, point.x() - view->width() / 2.0},
            {u"offsetY"_s, point.y() - view->height() / 2.0},
            {u"width"_s, view->width()}, {u"height"_s, view->height()}, {u"scale"_s, scale}};
        QFile calibration(QDir(out).filePath(u"129-dt4-click-position.json"_s));
        QVERIFY(calibration.open(QIODevice::WriteOnly));
        QVERIFY(calibration.write(QJsonDocument(location).toJson()) > 0);
    }
    if (offscreen) {
        // The macOS offscreen plugin does not give the canvas a real pointer target.
        // The portable Windows check exercises the actual canvas hit on both scales.
        Selection selected;
        selected.layoutNodes.insert(node->id);
        auto *selection = window.findChild<SelectionModel *>();
        QVERIFY(selection);
        selection->setSelection(selected);
    } else {
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, targetPoint);
    }
    auto *variant = named<QComboBox>(*properties->currentWidget(), u"Housing variant"_s);
    auto *boot = named<QComboBox>(*properties->currentWidget(), u"Connector boot"_s);
    QVERIFY(variant && boot && variant->isVisible() && variant->isEnabled());
    QCOMPARE(boot->currentText(), u"None"_s);
    const auto current = [&] { return *doc->model()->find<Connector>(before.id); };
    const auto adapter = u"DT06-4S-E008"_s;
    QElapsedTimer elapsed;
    elapsed.start();
    const auto logSelection = [&](const QString &stage, QComboBox *combo, int row, int signalCount) {
        auto *view = combo->view();
        const auto index = combo->model()->index(row,combo->modelColumn(),combo->rootModelIndex());
        const auto *focus = QApplication::focusWidget();
        qInfo().noquote() << QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)
            << "elapsed_ms" << elapsed.elapsed() << "profile" << (partial ? "partly-updated" : "stock")
            << stage << "focus" << (focus ? focus->metaObject()->className() : "none")
            << "popup" << view->isVisible() << "geometry" << view->window()->geometry()
            << "target" << view->visualRect(index) << "model" << combo->itemData(row).toString()
            << "signals" << signalCount << "housing" << current().partNumber
            << "boot" << connectorBootAssignment(current()).partNumber;
    };
    const auto pick = [&](QComboBox *combo, int row) {
        QVERIFY(row >= 0);
        if (offscreen) {
            combo->setCurrentIndex(row);
            emit combo->activated(row);
            return;
        }
        QTest::mouseClick(combo, Qt::LeftButton, {}, QPoint(combo->width()-8, combo->height()/2));
        // The popup temporarily ignores release events from its opening click.
        // Honor the platform's double-click interval while validating the live
        // popup and the same model row. A visible window alone is insufficient.
        QElapsedTimer opening;
        opening.start();
        QTRY_VERIFY(combo->view()->isVisible());
        auto *view = combo->view();
        const QPersistentModelIndex index(combo->model()->index(row, combo->modelColumn(), combo->rootModelIndex()));
        auto *popup = view->window()->windowHandle();
        QVERIFY(popup);
        QTRY_VERIFY(popup->isExposed() && QApplication::activePopupWidget()==view->window());
        QTRY_VERIFY(index.isValid() && view->visualRect(index).isValid());
        const auto target = view->visualRect(index);
        const auto point = target.center();
        QCOMPARE(view->indexAt(point), QModelIndex(index));
        const auto popupPoint = popup->mapFromGlobal(view->viewport()->mapToGlobal(point));
        QVERIFY(QRect(QPoint(),popup->size()).contains(popupPoint));
        QTest::mouseMove(popup, popupPoint);
        QTRY_VERIFY(view->isVisible() && popup->isExposed() && QApplication::activePopupWidget()==view->window()
                    && view->indexAt(point)==index && view->visualRect(index)==target
                    && opening.hasExpired(QApplication::doubleClickInterval()));
        QCOMPARE(popup->mapFromGlobal(view->viewport()->mapToGlobal(point)),popupPoint);
        logSelection(u"mouse target"_s,combo,row,0);
        QTest::mousePress(popup, Qt::LeftButton, {}, popupPoint);
        QTest::mouseRelease(popup, Qt::LeftButton, {}, popupPoint);
    };
    enum class Action { Stay, Escape, Switch };
    for (const auto action : {Action::Stay, Action::Escape, Action::Switch}) {
        bool prompted = false;
        QTimer driver;
        connect(&driver, &QTimer::timeout, &window, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box) return;
            driver.stop();
            const auto close = qScopeGuard([&] { if (box->isVisible()) box->reject(); });
            const auto choice = action == Action::Switch ? u"Switch to DT06-4S-E008"_s : u"Stay with DT06-4S"_s;
            for (auto *button : box->findChildren<QPushButton *>()) {
                if (button->text() != choice) continue;
                prompted = true;
                if (!offscreen) {
                    QCOMPARE(box->defaultButton(), action == Action::Switch ? box->escapeButton() : button);
                    QVERIFY(box->defaultButton() && box->defaultButton()->text() == u"Stay with DT06-4S");
                }
                if (action == Action::Escape) {
                    if (offscreen) box->reject();
                    else QTest::keyClick(box, Qt::Key_Escape);
                    return;
                }
                if (action == Action::Switch && !out.isEmpty())
                    QVERIFY(box->grab().save(QDir(out).filePath(u"129-dt4-switch-confirmation.png"_s)));
                if (offscreen) button->click();
                else QTest::mouseClick(button, Qt::LeftButton);
                return;
            }
        });
        QSignalSpy activation(variant, &QComboBox::activated);
        driver.start(10);
        const auto row = variant->findData(adapter);
        pick(variant, row);
        logSelection(u"after mouse"_s,variant,row,activation.count());
        QTRY_COMPARE(activation.count(), 1);
        QTRY_VERIFY(prompted);
        logSelection(u"after confirmation"_s,variant,row,activation.count());
        if (action != Action::Switch) {
            QTRY_COMPARE(variant->currentData().toString(), before.partNumber);
            QCOMPARE(current(), before);
            QCOMPARE(doc->undoStack()->index(), 0);
        }
    }
    QTRY_COMPARE(current().partNumber, adapter);
    QCOMPARE(variant->currentData().toString(), adapter);
    QCOMPARE(current().pins, before.pins);
    QCOMPARE(current().notes, before.notes);
    QCOMPARE(doc->model()->harness().wires, wires);
    QCOMPARE(doc->undoStack()->index(), 1);
    QCOMPARE(boot->currentText(), u"None"_s);
    if (!out.isEmpty())
        QVERIFY(window.grab().save(QDir(out).filePath(u"129-dt4-switched-layout.png"_s)));
    doc->undoStack()->undo();
    QCOMPARE(current(), before);
    doc->undoStack()->redo();
    QCOMPARE(current().partNumber, adapter);
    const auto bootRow = boot->findText(u"RBT-DT4"_s, Qt::MatchStartsWith);
    pick(boot, bootRow);
    QTRY_COMPARE(current().extra.value(u"bootPartNumber").toString(), u"RBT-DT4"_s);
    const auto copy = temp.filePath(u"Switched.tbh"_s);
    QVERIFY2(doc->saveAs(copy, &error), qPrintable(error));
    QVERIFY(window.openFile(copy));
    QCOMPARE(current().partNumber, adapter);
    QCOMPARE(current().pins, before.pins);
    QCOMPARE(doc->model()->harness().wires, wires);
    QCOMPARE(doc->model()->harness().layoutNodes.front().refId, before.id);
    const auto *snapshot = catalogPartByReference(doc->model()->harness().library,
        current().extra.value(u"catalogRef").toString());
    QVERIFY(snapshot && snapshot->value(u"partNumber").toString() == adapter);
    ConnectorPanel schematic(doc);
    schematic.setConnector(before.id);
    QCOMPARE(named<QLineEdit>(schematic, u"Connector part number"_s)->text(), adapter);
    LayoutNodePanel reopenedLayout(doc);
    reopenedLayout.setNode(u"n1"_s);
    QCOMPARE(named<QComboBox>(reopenedLayout, u"Housing variant"_s)->currentData().toString(), adapter);
    const auto parts = bom::buildBom(doc->model()->harness(), doc->model()->library());
    const auto csv = bom::sectionToCsv(parts, bom::CsvSection::Parts, Units::Millimeters);
    QVERIFY(csv.contains(u"Connector,DT06-4S-E008,"));
    QVERIFY(csv.contains(u",RBT-DT4,"));
    QVERIFY(!csv.contains(u",DT06-4S,") && !csv.contains(u",DT4S-BT,"));
}

