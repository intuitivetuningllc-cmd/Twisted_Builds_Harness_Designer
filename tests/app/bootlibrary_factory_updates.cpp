// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"

void TestBootLibrary::cleanReviewedCatalogVariantsAndRestore()
{
    const Library baseline = libraryStore::defaultLibrary();
    QVERIFY(baseline.wireTypes.empty() && baseline.sleevings.empty()
            && baseline.connectorParts.empty() && baseline.pinParts.empty() && baseline.bootParts.empty());
    QCOMPARE(baseline.catalogParts.size(), size_t(currentStockCount));
    QSet<QString> categories;
    for (const auto &part : baseline.catalogParts) {
        categories.insert(part.value(u"category").toString());
        QVERIFY(!part.value(u"sources").toArray().isEmpty());
        QVERIFY2(io::catalog::recordError(part).isEmpty(), qPrintable(io::catalog::recordError(part)));
    }
    QCOMPARE(categories.size(), 13);
    LibraryDialog dialog(baseline);
    auto *page = dialog.findChild<CatalogPage *>();
    auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    QVERIFY(search && table);
    page->restrictToCategory(u"connectors"_s);
    for (const QString &family : {u"DTM"_s, u"DT"_s, u"DTP"_s}) {
        const QList<int> counts = family == u"DTP" ? QList<int>{2,4} : QList<int>{2,3,4,6,8,12};
        for (const int count : counts) {
            QSet<QString> expected;
            const QString positions = count >= 8 ? QStringLiteral("%1").arg(count, 2, 10, QLatin1Char('0')) : QString::number(count);
            const QStringList keys = count >= 8 ? QStringList{u"A"_s,u"B"_s,u"C"_s,u"D"_s} : QStringList{QString()};
            for (const auto &key : keys) for (const auto &end : {u"04-"_s + positions + u"P"_s, u"06-"_s + positions + u"S"_s}) {
                expected.insert(family + end + key);
                if (family != u"DTM") expected.insert(family + end + key + u"-C015"_s);
            }
            if (family == u"DTM" && count == 4) {
                expected.insert(u"2298287-1"_s);
                expected.insert(u"DTM06-4S-E007"_s);
            }
            if (family == u"DTM" && count == 2)
                expected.unite({u"DTM04-2P-E007"_s,u"DTM06-2S-E007"_s});
            if (family == u"DTM" && count == 3)
                expected.unite({u"DTM06-3S-E004"_s,u"DTM06-3S-E007"_s});
            if (family == u"DT" && (count == 2 || count == 4 || count == 6))
                expected.insert(u"DT06-"_s + positions + u"S-E008"_s);
            if (family == u"DT" && (count == 8 || count == 12))
                expected.insert(u"DT06-"_s + positions + u"SA-E008"_s);
            if (family == u"DT" && count == 3) expected.insert(u"DT04-3P-E008"_s);
            if (family == u"DTM" && count == 6) expected.insert(u"DTM06-6S-E007"_s);
            if (family == u"DTM" && (count == 8 || count == 12))
                expected.insert(u"DTM06-"_s + positions + u"SA-E007"_s);
            if (family == u"DTP" && count == 2)
                expected.unite({u"DTP06-2S-CE09"_s, u"DTP06-2S-EE01"_s});
            if (family == u"DTP" && count == 4) expected.insert(u"DTP06-4S-EE01"_s);
            search->setText(family + QString::number(count));
            QSet<QString> actual;
            for (int row=0; row<table->rowCount(); ++row) actual.insert(table->item(row,2)->text());
            QCOMPARE(actual, expected);
            search->setText(QString::number(count) + u", "_s + family);
            QCOMPARE(table->rowCount(), expected.size());
        }
    }
    search->setText(u"TE, 8 dtm"_s);
    QCOMPARE(table->rowCount(), 9);
    search->setText(u"key B, TE, dtm8"_s);
    QCOMPARE(table->rowCount(), 2);
    search->setText(u"DTM 8 key B"_s);
    QCOMPARE(table->rowCount(), 2);
    for (int row=0; row<2; ++row) QVERIFY(table->item(row,7)->text().contains(u"Key B"_s));
    search->setText(u"DTM04-08PA"_s);
    QCOMPARE(table->rowCount(), 4);
    QCOMPARE(table->item(0,2)->text(), u"DTM04-08PA"_s);
    search->setText(u"DTM6 key A"_s);
    QCOMPARE(table->rowCount(), 0);
    auto invalidDefault = *documentedConnector(baseline, u"TE Connectivity"_s, u"DTM04-08PA"_s);
    invalidDefault[u"keyCode"] = u"A (default)"_s;
    QVERIFY(!io::catalog::recordError(invalidDefault).isEmpty());
    const auto repeat = io::catalog::previewCsv(io::catalog::exportCsv(baseline), baseline);
    QVERIFY(repeat.error.isEmpty());
    QCOMPARE(repeat.rows.size(), baseline.catalogParts.size());
    for (const auto &row : repeat.rows) QCOMPARE(row.change, io::catalog::Change::Duplicate);
    QVERIFY(io::catalog::apply(baseline, repeat) == baseline);
    Library projected = baseline;
    addCatalogSelectorParts(projected);
    QCOMPARE(projected.connectorParts.size(), size_t(493));
    QVERIFY(projected.connectorPart(u"DTM04-08PB"_s)->extra.value(u"cavityLabelsUnverified").toBool());
    QVERIFY(!projected.connectorPart(u"DTM04-4P"_s)->extra.value(u"cavityLabelsUnverified").toBool());
    QCOMPARE(projected.wireTypes.size(), size_t(1020));
    for (const auto &pn : {u"4-1437290-1"_s, u"1473416-1"_s, u"4-1437290-0"_s})
        QVERIFY(projected.connectorPart(pn));
    Library custom = baseline;
    custom.bootParts = {testBoot()};
    LibraryDialog restore(custom);
    auto *buttons = restore.findChild<QDialogButtonBox *>();
    QVERIFY(buttons && buttons->button(QDialogButtonBox::RestoreDefaults));
    QTimer::singleShot(0, &restore, [] {
        if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            message->button(QMessageBox::Yes)->click();
    });
    buttons->button(QDialogButtonBox::RestoreDefaults)->click();
    restore.accept();
    QVERIFY(restore.library() == baseline);
}


void TestBootLibrary::catalogReview134Inventory()
{
    namespace cat = io::catalog;
    QString error;
    libraryStore::defaultLibrary(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto stock = beforeCatalogReview135();
    QCOMPARE(stock.catalogParts.size(), size_t(1852));
    QCOMPARE(stock.catalogVersions.size(), 32);
    QCOMPARE(libraryStore::bundledReviewPaths().size(), 45);
    QStringList orders, mappings;
    QHash<QString, int> counts;
    QHash<QString, QString> suppliers;
    QSet<QString> holdRefs, identities;
    for (const auto &part : stock.catalogParts) {
        const auto identity = cat::identity(part);
        QVERIFY(!identities.contains(identity));
        identities.insert(identity);
        const auto order = wireOrderingDesignation(part);
        if (order.isEmpty()) continue;
        orders << order;
        counts[order.section(u'-', 0, 0)]++;
        auto ref = catalogReference(part);
        suppliers.insert(order, ref);
        const auto status = part.value(u"verification").toString();
        if (status == u"conflict") {
            holdRefs.insert(ref);
            QVERIFY(!part.value(u"details").toObject().value(u"selectionHold").toString().isEmpty());
        } else if (part.value(u"manufacturer") == u"TE Connectivity"_s) {
            mappings << order + u'=' + part.value(u"partNumber").toString();
        }
    }
    QCOMPARE(counts.value(u"M22759/18"_s), 260);
    QCOMPARE(counts.value(u"M22759/32"_s), 592);
    QCOMPARE(mappings.size(), 108);
    QCOMPARE(holdRefs.size(), 4);
    auto verifyDigest = [](QStringList lines, QByteArray expected) {
        const auto count = lines.size();
        lines.removeDuplicates();
        QCOMPARE(lines.size(), count);
        lines.sort(Qt::CaseSensitive);
        auto bytes = lines.join(u'\n').toLatin1() + '\n';
        QCOMPARE(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex(), expected);
    };
    verifyDigest(orders, "21ef6daade0eee3a23a2f03c5857df3d152af1221ea6429c6b2b2de5794d0745");
    verifyDigest(mappings, "92ff6fee7f00d6a9d173ab951e9cce0fc121ccc54a2d4ee107c556c3925bdb3f");
    int linked = 0, unresolved = 0;
    for (const auto &listing : libraryStore::bundledSupplierReferences()) {
        const auto ref = listing.toObject();
        const auto code = ref.value(u"supplierCode").toString();
        if (!code.startsWith(u"M22759/32")) continue;
        const auto match = suppliers.value(code);
        if (match.isEmpty()) {
            ++unresolved;
            QVERIFY(ref.value(u"matchedCatalogRef").toString().isEmpty());
        } else {
            ++linked;
            QCOMPARE(ref.value(u"matchedCatalogRef").toString(), match);
        }
    }
    QCOMPARE(linked, 410);
    QCOMPARE(unresolved, 44);
    Library projected = stock;
    addCatalogSelectorParts(projected);
    int eligible = 0;
    for (const auto &order : orders) {
        const auto ref = suppliers.value(order);
        const auto *type = projected.wireType(ref);
        if (holdRefs.contains(ref)) {
            QVERIFY(!type);
            continue;
        }
        QVERIFY(type);
        ++eligible;
    }
    QCOMPARE(eligible, 848);

    LibraryDialog dialog(stock);
    dialog.resize(1150, 760);
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    auto *query = named<QLineEdit>(*page, u"Search parts and sources"_s);
    auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
    QVERIFY(table && query && details);
    QCheckBox *supplierCheck = nullptr;
    for (auto *box : page->findChildren<QCheckBox *>())
        if (box->text().contains(u"Supplier references")) supplierCheck = box;
    QVERIFY(supplierCheck && !supplierCheck->isChecked());
    const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
    const auto capture = [&](QWidget &widget, const QString &name) {
        QApplication::processEvents();
        return evidence.isEmpty() || widget.grab().save(QDir(evidence).filePath(u"134-"_s + name + u".png"_s));
    };
    dialog.show();
    page->restrictToCategory(u"wires-cables"_s);
    QCOMPARE(table->rowCount(), 1007);
    QVERIFY(capture(dialog, u"wire-inventory"_s));
    for (const auto &scope : {QString(), u"wires-cables"_s}) {
        page->restrictToCategory(scope);
        for (const auto &prefix : {u"M22759/"_s, u"AS22759/"_s}) {
            query->setText(prefix + u"18"_s);
            QCOMPARE(table->rowCount(), 260);
            if (prefix.startsWith(u'M') && !scope.isEmpty()) QVERIFY(capture(dialog, u"m22759-18-results"_s));
            query->setText(prefix + u"32"_s);
            QCOMPARE(table->rowCount(), 592);
            if (prefix.startsWith(u'M') && !scope.isEmpty()) QVERIFY(capture(dialog, u"m22759-32-results"_s));
        }
    }
    query->setText(u"Tefzel"_s);
    const int tefzelCount = table->rowCount();
    QVERIFY(tefzelCount >= 852);
    QVERIFY(capture(dialog, u"tefzel-supplier-unchecked"_s));
    query->setText(u"TEFZEL"_s);
    QCOMPARE(table->rowCount(), tefzelCount);
    query->setText(u"ETFE"_s);
    QVERIFY(table->rowCount() >= 852);
    for (const auto &term : {u"20AWG"_s, u"20 ga"_s, u"M22759/32 20AWG"_s, u"20 AWG M22759/32"_s}) {
        query->setText(term);
        QVERIFY(table->rowCount() >= 99);
    }
    QCOMPARE(table->rowCount(), 99);
    query->setText(u"M22759/32 23AWG"_s);
    QCOMPARE(table->rowCount(), 0);
    query->setText(u"white stripe red 20"_s);
    QCOMPARE(table->rowCount(), 2);
    for (int row = 0; row < table->rowCount(); ++row)
        QVERIFY(table->item(row, 2)->text().endsWith(u"-20-29"));
    query->setText(u"Tefzel red white 20"_s);
    QCOMPARE(table->rowCount(), 4);
    query->setText(u"M22759322029"_s);
    QCOMPARE(table->item(0, 2)->text(), u"M22759/32-20-29"_s);
    query->setText(u"M22759/32-20-2"_s);
    QVERIFY(table->rowCount() > 1);
    QCOMPARE(table->item(0, 2)->text(), u"216285-000"_s);

    for (const auto &family : {u"32"_s, u"18"_s}) {
        const auto code = u"M22759/"_s + family + u"-20-29"_s;
        query->setText(code);
        QCOMPARE(table->rowCount(), 1);
        table->selectRow(0);
        QCOMPARE(details->verticalScrollBar()->value(), 0);
        const auto description = details->toPlainText();
        QVERIFY(description.startsWith(u"Specifications"));
        QVERIFY(description.indexOf(u"Gauge"_s) < description.indexOf(u"Description"_s));
        QVERIFY(description.contains(family == u"32" ? u"1.27 mm"_s : u"1.2954 mm"_s));
        QVERIFY(capture(dialog, u"m22759-"_s + family + u"-20-29-specs"_s));
        details->verticalScrollBar()->setValue(details->verticalScrollBar()->maximum());
    }
    query->setText(u"M22759/32-14-10"_s);
    table->selectRow(0);
    QVERIFY(details->toPlainText().contains(u"Selection held"));
    QVERIFY(details->toPlainText().contains(u"200"));
    QVERIFY(capture(dialog, u"conflicting-wire-hold"_s));

    auto *update = [&]() -> QPushButton * {
        for (auto *candidate : page->findChildren<QPushButton *>())
            if (candidate->menu() && candidate->text() == u"Update Library") return candidate;
        return nullptr;
    }();
    QVERIFY(update);
    QCOMPARE(update->menu()->actions().size(), 3);
    QCOMPARE(update->menu()->actions().at(0)->text(), u"Review All Missing Library Updates"_s);
    QCOMPARE(update->menu()->actions().at(1)->text(), u"Import an offline pack or CSV\u2026"_s);
    QCOMPARE(update->menu()->actions().at(2)->text(), u"Library storage and backup location\u2026"_s);
    update->menu()->popup(update->mapToGlobal(QPoint(0, 0)));
    QVERIFY(capture(*update->menu(), u"update-library-menu"_s));
    update->menu()->hide();
}


void TestBootLibrary::catalogReview130CompositionAndSelectors()
{
    const auto before = beforeCatalogReview130();
    const auto stock = beforeCatalogReview133();
    QCOMPARE(before.catalogParts.size(), size_t(622));
    QCOMPARE(stock.catalogParts.size(), size_t(845));
    const QStringList newVersions{u"dtm-product-references-2026-12.1"_s, u"te-dtp-boots-2026-12.1"_s,
        u"eaton-8sta-public-2026-12.1"_s, u"te-selector-boot-references-2026-12.1"_s,
        u"te-superseal-flange-backshells-2026-12.1"_s, u"prowire-superseal-references-2026-12.1"_s,
        u"deutsch-adapter-housings-and-rubber-boots-2026-12.1"_s};
    int missing = 0, replaced = 0;
    QSet<QString> identities;
    QSet<QString> priorIdentities;
    for (const auto &part : before.catalogParts) priorIdentities.insert(io::catalog::identity(part));
    for (const auto &part : stock.catalogParts) {
        const auto id = io::catalog::identity(part);
        QVERIFY(!identities.contains(id));
        identities.insert(id);
        if (!priorIdentities.contains(id)) ++missing;
        else if (newVersions.contains(part.value(u"packVersion").toString())) ++replaced;
    }
    QCOMPARE(missing, 223);
    QCOMPARE(replaced, 2);
    const auto repeat = io::catalog::previewCsv(io::catalog::exportCsv(stock), stock);
    QVERIFY2(repeat.error.isEmpty(), qPrintable(repeat.error));
    QCOMPARE(repeat.rows.size(), stock.catalogParts.size());
    for (const auto &row : repeat.rows) QCOMPARE(row.change, io::catalog::Change::Duplicate);

    Library projected = stock;
    addCatalogSelectorParts(projected);
    QVERIFY(projected.connectorPart(u"2389578-2"_s));
    QVERIFY(projected.connectorPart(u"2384723-4"_s));
    QVERIFY(projected.connectorPart(u"DTP06-2S-CE09"_s));
    QMap<QString, QPair<int, int>> counts;
    int faces = 0, mates = 0, directBoots = 0, links = 0;
    const ConnectorBootIndex boots(projected);
    for (const auto &part : projected.catalogParts) {
        auto &total = counts[part.value(u"category").toString()];
        ++total.first;
        if (catalogSelection(projected, part).path != CatalogSelectionPath::None) ++total.second;
        faces += int(part.value(u"physicalFaces").toArray().size());
        mates += int(part.value(u"compatibleMates").toArray().size());
        directBoots += int(boots.exact(part).size());
        if (isCatalogPublicLink(part.value(u"productUrl").toString())
            || !part.value(u"details").toObject().value(u"imageLinks").toArray().isEmpty()) ++links;
    }
    QCOMPARE(counts.size(), 13);
    QCOMPARE(faces, 13);
    QCOMPARE(mates, 269);
    QCOMPARE(directBoots, 22); // Two historical gray DTP receptacle assignments are on hold.
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        qInfo().noquote() << "Stock" << it.key() << it->first << "selectable" << it->second;
    qInfo() << "Stock documented faces" << faces << "directed mate relationships" << mates
            << "direct boot pairs" << directBoots << "parts with public product links" << links;
}


void TestBootLibrary::catalogReview128ManufacturerUpdate()
{
    namespace cat = io::catalog;
    using Path = CatalogSelectionPath;
    const auto stock = catalogReview129();
    const auto before = catalogReview127();
    QCOMPARE(before.catalogParts.size(), size_t(436));
    auto updated = before;
    auto paths = libraryStore::bundledCatalogReview128Paths();
    const std::array adds{49,12};
    const std::array revisions{2,8};
    for (qsizetype i = 0; i < paths.size(); ++i) {
        const auto file = io::readResource(paths.at(i));
        QVERIFY(file.has_value());
        const auto bytes = *file;
        const auto preview = cat::previewPack(bytes, updated);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        QList<int> replace;
        for (const auto &row : preview.rows) {
            if (row.change == cat::Change::Conflict) replace.append(row.line);
            else QCOMPARE(row.change, cat::Change::Add);
        }
        QCOMPARE(replace.size(), revisions.at(i));
        QCOMPARE(qsizetype(preview.rows.size()) - replace.size(), adds.at(i));
        updated = cat::apply(updated, preview, replace);
        const auto again = cat::previewPack(bytes, updated);
        QVERIFY(again.error.isEmpty());
        for (const auto &row : again.rows) QCOMPARE(row.change, cat::Change::Duplicate);
    }
    QCOMPARE(updated, stock);
    addCatalogSelectorParts(updated);
    QMap<QString, int> count, selectable;
    int drawings = 0;
    for (const auto &part : stock.catalogParts) {
        const auto category = part.value(u"category").toString();
        ++count[category];
        if (catalogSelection(updated, part).path != Path::None) ++selectable[category];
        if (!part.value(u"physicalFaces").toArray().isEmpty()) ++drawings;
        if (part.value(u"type").toString() == u"secondary-lock")
            QCOMPARE(catalogSelection(updated, part).path, Path::None);
    }
    QCOMPARE(count.size(), 13);
    QCOMPARE(count.value(u"connectors"_s), 232);
    QCOMPARE(count.value(u"contacts-seals-plugs"_s), 128);
    QCOMPARE(count.value(u"boots-backshells"_s), 44);
    int assignable = 0;
    for (auto n : selectable) assignable += n;
    QCOMPARE(assignable, 447);
    QCOMPARE(drawings, 13);

    const auto record = [&](const QString &number) {
        return documentedConnector(updated, u"TE Connectivity"_s, number);
    };
    const auto mateNumbers = [](const QJsonObject &part) {
        QSet<QString> result;
        for (const auto &entry : part.value(u"compatibleMates").toArray())
            result.insert(entry.toObject().value(u"partNumber").toString());
        return result;
    };
    for (const auto &number : {u"DT06-2S"_s, u"DT06-2S-E008"_s, u"DT06-4S"_s,
                               u"DT06-4S-E008"_s, u"DTM06-2S-E007"_s}) {
        const auto *part = record(number);
        QVERIFY(part);
        const auto face = part->value(u"physicalFaces").toArray().at(0).toObject();
        QCOMPARE(face.value(u"view").toString(), u"wire-entry"_s);
        QVERIFY(face.value(u"keying").toString().startsWith(u"Latch up"));
        const auto positions = face.value(u"cavities").toArray();
        const QStringList expected = number.startsWith(u"DT06-4")
            ? QStringList{u"4"_s,u"1"_s,u"3"_s,u"2"_s} : QStringList{u"1"_s,u"2"_s};
        QCOMPARE(positions.size(), expected.size());
        for (qsizetype i = 0; i < positions.size(); ++i)
            QCOMPARE(positions.at(i).toObject().value(u"label").toString(), expected.at(i));
        QVERIFY(positions.at(0).toObject().value(u"x").toDouble() < positions.at(1).toObject().value(u"x").toDouble());
    }
    const auto *key1 = record(u"3-1437290-7"_s);
    const auto *key2 = record(u"3-1437290-8"_s);
    QVERIFY(key1 && key2);
    QCOMPARE(mateNumbers(*key1), (QSet<QString>{u"6437288-6"_s,u"5-6447223-0"_s,u"9-6437287-8"_s}));
    QCOMPARE(mateNumbers(*key2), (QSet<QString>{u"6437288-4"_s,u"6473418-1"_s,u"9-6437287-9"_s}));
    const auto *as = record(u"AS612-04SN"_s);
    QVERIFY(as);
    QCOMPARE(mateNumbers(*as), (QSet<QString>{u"AS012-04PN"_s,u"AS112-04PN"_s,u"AS212-04PN"_s}));
    for (const auto &[suffix, accessoryCount] : {std::pair{u"L015"_s,2}, std::pair{u"L017"_s,4}}) {
        const auto *housing = record(u"HDP26-24-9SN-"_s + suffix);
        QVERIFY(housing);
        QVERIFY(housing->value(u"physicalFaces").toArray().isEmpty());
        QCOMPARE(compatibleConnectorAccessories(updated, *housing, u"backshell").size(), size_t(accessoryCount));
    }
    const auto *otherInsert = record(u"HDP26-24-91SN-P064"_s);
    QVERIFY(otherInsert);
    QVERIFY(compatibleConnectorAccessories(updated, *otherInsert, u"backshell").empty());
    const auto *dtAdapter = record(u"DT06-4S-E008"_s);
    QVERIFY(dtAdapter);
    QCOMPARE(compatibleConnectorAccessories(updated, *dtAdapter, u"contact").size(), size_t(2));
    QCOMPARE(dtAdapter->value(u"plugs").toArray(), (QJsonArray{u"114017"_s}));
    const auto lockScope = dtAdapter->value(u"details").toObject().value(u"lockQualification").toString();
    QVERIFY(lockScope.contains(u"W4S for the standard-type"));
    QVERIFY(lockScope.contains(u"W4S-P012 for the retention-type"));
    const auto terminals = pinPartChoices(updated, u"DT06-4S-E008"_s, PinPartKind::Terminal);
    QVERIFY(terminals.size() >= 2);
    QCOMPARE(terminals.at(0).partNumber, u"0462-201-16141"_s);
    QCOMPARE(terminals.at(1).partNumber, u"0462-201-1631"_s);

    auto existing = before;
    const auto original = documentedConnector(before, u"TE Connectivity"_s, u"DT06-2S"_s);
    QVERIFY(original);
    const auto lock = std::find(existing.catalogParts.begin(), existing.catalogParts.end(), *original);
    QVERIFY(lock != existing.catalogParts.end());
    (*lock)[u"locked"] = true;
    (*lock)[u"notes"] = u"Keep custom seal notes"_s;
    const auto locked = *lock;
    const QJsonObject custom{{u"schemaVersion"_s,1},{u"category"_s,u"contacts-seals-plugs"_s},
        {u"type"_s,u"contact"_s},{u"manufacturer"_s,u"Fixture"_s},{u"partNumber"_s,u"CR128-LOCAL"_s}};
    existing.catalogParts.push_back(custom);
    QString error;
    QVERIFY2(libraryStore::saveUserLibrary(existing, &error), qPrintable(error));
    LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);

    const auto review = [&](bool first) {
        bool observed = false;
        bool applied = false;
        QTimer::singleShot(0, &dialog, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(modal);
            const auto close = qScopeGuard([&] { if (!observed) modal->reject(); });
            auto *rows = named<QTableWidget>(*modal, u"Import decisions"_s);
            auto *buttons = modal->findChild<QDialogButtonBox *>();
            QVERIFY(rows && buttons);
            int missing = 0;
            int optIn = 0;
            bool lockedSeen = false;
            for (int i = 0; i < rows->rowCount(); ++i) {
                const auto status = rows->item(i,2)->text();
                auto *check = rows->item(i,0);
                if (status == u"Missing") {
                    ++missing;
                    QCOMPARE(check->checkState(), Qt::Checked);
                } else {
                    QCOMPARE(check->checkState(), Qt::Unchecked);
                    const auto label = rows->item(i,3)->text();
                    if (label.endsWith(u"DT06-2S")) {
                        lockedSeen = rows->item(i,4)->text().contains(u"locked", Qt::CaseInsensitive);
                    } else if (first && label.endsWith(u"DT06-4S")) {
                        check->setCheckState(Qt::Checked);
                        rows->setCurrentCell(i, 3);
                        ++optIn;
                    }
                }
            }
            QCOMPARE(missing, first ? 61 : 0);
            QCOMPARE(optIn, first ? 1 : 0);
            QVERIFY(lockedSeen);
            observed = true;
            if (!first) { modal->reject(); return; }
            if (const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR"); !out.isEmpty())
                QVERIFY(modal->grab().save(QDir(out).filePath(u"catalog-128-update-review.png"_s)));
            QTimer::singleShot(0, &dialog, [&] {
                auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!notice) return;
                applied = notice->text().contains(u"61 record(s) added, 1 changed");
                notice->accept();
            });
            buttons->button(QDialogButtonBox::Apply)->click();
        });
        page->reviewMissingPacks(libraryStore::bundledCatalogReview128Paths(), true);
        return observed && (!first || applied);
    };
    QVERIFY(review(true));
    QCOMPARE(libraryStore::loadUserLibrary(&error), existing);
    const auto saved = dialog.library();
    QCOMPARE(saved.catalogParts.size(), size_t(498));
    QVERIFY(std::find(saved.catalogParts.begin(), saved.catalogParts.end(), locked) != saved.catalogParts.end());
    QVERIFY(std::find(saved.catalogParts.begin(), saved.catalogParts.end(), custom) != saved.catalogParts.end());
    QVERIFY(review(false));
    QCOMPARE(dialog.library(), saved);
    QVERIFY2(libraryStore::saveUserLibrary(saved, &error), qPrintable(error));
    QCOMPARE(libraryStore::loadUserLibrary(&error), saved);
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}


void TestBootLibrary::safeFactoryCatalogUpdates()
{
    namespace cat = io::catalog;
    const auto stock = libraryStore::defaultLibrary();
    const QSet<QString> fifteen{u"4-1437290-1"_s, u"AS612-04SN"_s, u"DTM04-12PD"_s,
        u"DT06-2S"_s, u"DT06-4S"_s, u"1473416-1"_s, u"4-1437290-0"_s, u"5039274019"_s,
        u"2428-008-2405"_s, u"2428-004-2405"_s, u"2428-010-2405"_s, u"2428-011-2405"_s,
        u"M902-2243"_s, u"M902-2244"_s, u"3-1437290-7"_s};
    auto older = stock;
    QSet<QString> staged;
    QJsonObject noFace;
    for (auto &part : older.catalogParts) {
        const auto pn = part.value(u"partNumber").toString();
        if (!fifteen.contains(pn) && pn != u"DTM06-4S") continue;
        const auto definitions = libraryStore::factoryRecordHistory(part);
        for (auto it = definitions.crbegin(); it != definitions.crend(); ++it) {
            if (*it == part) continue;
            if (pn == u"DTM06-4S") {
                if (!it->value(u"physicalFaces").toArray().isEmpty()) continue;
                noFace = *it;
            } else {
                part = *it;
                staged.insert(pn);
            }
            break;
        }
    }
    QCOMPARE(staged, fifteen);
    QVERIFY(!noFace.isEmpty());
    const auto byNumber = [](Library &lib, QStringView pn) -> QJsonObject & {
        return *std::find_if(lib.catalogParts.begin(), lib.catalogParts.end(), [&](const auto &p) {
            return p.value(u"partNumber").toString() == pn;
        });
    };
    const auto review = [&](LibraryDialog &dialog, int missing, int changed, int locked, int selected,
                            bool apply, bool decline = false, bool screenshot = false) {
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        QAction *action = nullptr;
        for (auto *button : page->findChildren<QPushButton *>()) {
            if (!button->menu()) continue;
            for (auto *candidate : button->menu()->actions())
                if (candidate->text() == u"Review All Missing Library Updates") action = candidate;
        }
        QVERIFY(action);
        bool seen = false, applied = false;
        QTimer::singleShot(0, &dialog, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(modal);
            const auto finish = qScopeGuard([&] { modal->reject(); });
            if (const auto *notice = qobject_cast<QMessageBox *>(modal)) {
                QCOMPARE(missing + changed + locked, 0);
                QVERIFY(notice->text().contains(u"0 records added, 0 changed"));
                seen = true;
                return;
            }
            auto *rows = named<QTableWidget>(*modal, u"Import decisions"_s);
            auto *totals = named<QLabel>(*modal, u"Library update totals"_s);
            auto *buttonBox = modal->findChild<QDialogButtonBox *>();
            QVERIFY(rows && totals && buttonBox);
            QCOMPARE(totals->text(), u"Missing: %1   Changed: %2   Locked: %3"_s.arg(missing).arg(changed).arg(locked));
            QPushButton *safe = nullptr;
            for (auto *button : modal->findChildren<QPushButton *>())
                if (button->text() == u"Select All Safe Updates") safe = button;
            QVERIFY(safe);
            QTest::mouseClick(safe, Qt::LeftButton);
            int optedIn = 0;
            for (int i = 0; i < rows->rowCount(); ++i)
                if (rows->item(i,0)->checkState() == Qt::Checked) ++optedIn;
            QCOMPARE(optedIn, selected);
            if (decline) {
                for (int i = 0; i < rows->rowCount(); ++i)
                    if (rows->item(i,3)->text().endsWith(u"DTM04-12PD")) rows->item(i,0)->setCheckState(Qt::Unchecked);
            }
            const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
            if (screenshot && !out.isEmpty())
                QVERIFY(modal->grab().save(QDir(out).filePath(u"129-safe-factory-updates.png"_s)));
            seen = true;
            if (!apply) return;
            QTimer::singleShot(0, &dialog, [&] {
                auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if (!notice) return;
                applied = notice->text().contains(u"rejected");
                notice->accept();
            });
            buttonBox->button(QDialogButtonBox::Apply)->click();
        });
        action->trigger();
        QVERIFY(seen && (!apply || applied));
    };
    LibraryDialog exact(older);
    review(exact, 0, 15, 0, 15, false);
    QCOMPARE(exact.library(), older);
    review(exact, 0, 15, 0, 15, true, false, true);
    QCOMPARE(exact.library().catalogParts, stock.catalogParts);
    auto *history = exact.findChild<CatalogPage *>()->findChild<QUndoStack *>();
    QVERIFY(history && history->canUndo());
    history->undo();
    QCOMPARE(exact.library(), older);
    history->redo();
    QCOMPARE(exact.library().catalogParts, stock.catalogParts);
    review(exact, 0, 0, 0, 0, false);
    const auto updated = exact.library();
    QString error;
    QVERIFY2(libraryStore::saveUserLibrary(updated, &error), qPrintable(error));
    const auto cleanup = qScopeGuard([] { QFile::remove(libraryStore::userLibraryPath()); });
    QCOMPARE(libraryStore::loadUserLibrary(&error), updated);
    LibraryDialog reopened(libraryStore::loadUserLibrary(&error));
    review(reopened, 0, 0, 0, 0, false);

    auto pinout = stock;
    byNumber(pinout, u"DTM06-4S") = noFace;
    LibraryDialog recovery(pinout);
    review(recovery, 0, 1, 0, 1, true);
    QCOMPARE(recovery.library().catalogParts, stock.catalogParts);

    auto mixed = older;
    auto &alias = byNumber(mixed, u"DT06-4S");
    alias[u"applicationAliases"] = QJsonArray{u"Customer alias"_s};
    const auto custom = alias;
    auto &lock = byNumber(mixed, u"4-1437290-1");
    lock[u"locked"] = true;
    const auto lockedPart = lock;
    const auto imported = byNumber(mixed, u"AS612-04SN");
    mixed.libraryExtra[u"importedCatalogIdentities"] = QJsonArray{cat::identity(imported)};
    const auto deleted = cat::identity(byNumber(mixed, u"DT06-2S"));
    mixed.libraryExtra[u"deletedCatalogIdentities"] = QJsonArray{deleted};
    std::erase_if(mixed.catalogParts, [&](const auto &part) { return cat::identity(part) == deleted; });
    LibraryDialog protectedReview(mixed);
    review(protectedReview, 1, 13, 1, 11, true, true);
    auto saved = protectedReview.library();
    QCOMPARE(byNumber(saved, u"DT06-4S"), custom);
    QCOMPARE(byNumber(saved, u"4-1437290-1"), lockedPart);
    QCOMPARE(byNumber(saved, u"AS612-04SN"), imported);
    QCOMPARE(byNumber(saved, u"DTM04-12PD"), byNumber(older, u"DTM04-12PD"));
    QCOMPARE(saved.catalogParts.size(), stock.catalogParts.size() - 1);
    review(protectedReview, 1, 3, 1, 0, false);

    for (const auto &prior : {catalogReview126(), catalogReview127()}) {
        LibraryDialog old(prior);
        const int missing = int(stock.catalogParts.size() - prior.catalogParts.size());
        const int revisions = pendingFactoryChanges(prior);
        review(old, missing, revisions, 0, missing + revisions, true);
        QCOMPARE(old.library().catalogParts, stock.catalogParts);
    }
}


void TestBootLibrary::reviewedManufacturerCatalogRoundTrip()
{
    namespace cat = io::catalog;
    const auto before = catalogReview124();
    QCOMPARE(before.catalogParts.size(), size_t(203));
    auto library = before;
    for (const auto &path : libraryStore::bundledCatalogReview125Paths()) {
        const auto pack = io::readResource(path);
        QVERIFY(pack.has_value());
        const auto bytes = *pack;
        const auto preview = cat::previewPack(bytes, library);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        for (const auto &row : preview.rows) QCOMPARE(row.change, cat::Change::Add);
        library = cat::apply(library, preview);
        const auto repeat = cat::previewPack(bytes, library);
        QVERIFY2(repeat.error.isEmpty(), qPrintable(repeat.error));
        for (const auto &row : repeat.rows) QCOMPARE(row.change, cat::Change::Duplicate);
        QCOMPARE(cat::apply(library, repeat), library);
    }
    QCOMPARE(library, catalogReview126());
    QSet<QPair<QString,QString>> identities;
    for (const auto &part : library.catalogParts) {
        const auto key = qMakePair(part.value(u"manufacturer").toString().toCaseFolded(),
            part.value(u"partNumber").toString().toCaseFolded());
        QVERIFY(!identities.contains(key));
        identities.insert(key);
    }
    QCOMPARE(identities.size(), 434);
    QVERIFY(!identities.contains({u"te connectivity"_s,u"0462-004-1631"_s}));

    const auto plug = u"HDP26-24-91SN-P064"_s;
    const auto receptacle = u"HDP24-24-91PN-P064"_s;
    for (const auto &pair : {qMakePair(plug, receptacle), qMakePair(receptacle, plug)}) {
        const auto *record = documentedConnector(library, u"TE Connectivity"_s, pair.first);
        QVERIFY(record);
        QCOMPARE(record->value(u"cavityCount").toInt(), 9);
        QVERIFY(record->value(u"physicalFaces").toArray().isEmpty());
        const auto mates = record->value(u"compatibleMates").toArray();
        QCOMPARE(mates.size(), 1);
        QCOMPARE(mates.first().toObject().value(u"partNumber").toString(), pair.second);
        QVERIFY(compatibleConnectorAccessories(library, *record, u"backshell").empty());
    }

    Document doc;
    doc.model()->setUserLibrary(library);
    Harness harness;
    harness.info.name = u"CatalogReview1.25 manufacturer parts"_s;
    auto connector = testing::connector(u"hdp20"_s, 1);
    connector.label = u"HDP20 sample"_s;
    harness.connectors.push_back(connector);
    Splice splice;
    splice.id = u"jiffy"_s;
    splice.label = u"Jiffy housing sample"_s;
    harness.splices.push_back(splice);
    harness.schematic.placements[connector.id].position = {120, 80};
    harness.schematic.placements[splice.id].position = {440, 140};
    doc.model()->reset(harness);
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto output = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", temp.path());
    QString error;
    QVERIFY2(doc.writeCopy(QDir(output).filePath(u"CatalogReview125_Assignment_Test.tbh"_s), &error),
             qPrintable(error));

    ConnectorPanel connectorPanel(&doc);
    connectorPanel.setConnector(connector.id);
    auto *number = named<QLineEdit>(connectorPanel, u"Connector part number"_s);
    QVERIFY(number);
    bool sawNine = false;
    QTimer::singleShot(0, &connectorPanel, [&] {
        auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        QVERIFY(notice);
        const auto close = qScopeGuard([&] { if (!sawNine) notice->reject(); });
        QVERIFY(notice->text().contains(u"9 positions documented"));
        for (auto *button : notice->buttons()) {
            if (button->text() != u"Use schematic positions") continue;
            sawNine = true;
            button->click();
            break;
        }
    });
    QVERIFY(chooseHousingField(number, plug));
    QVERIFY(sawNine);
    QCOMPARE(doc.model()->harness().connectors.front().pins.size(), size_t(9));
    QCOMPARE(doc.model()->harness().connectors.front().partNumber, plug);

    SplicePanel splicePanel(&doc);
    splicePanel.setSplice(splice.id);
    auto *choose = named<QPushButton>(splicePanel, u"Choose Splice from Catalog…"_s);
    if (!choose) {
        for (auto *button : splicePanel.findChildren<QPushButton *>())
            if (button->text() == u"Choose Splice from Catalog…") choose = button;
    }
    QVERIFY(choose);
    bool picked = false;
    QTimer::singleShot(0, &splicePanel, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        QVERIFY(dialog);
        const auto close = qScopeGuard([&] { if (!picked) dialog->reject(); });
        auto *picker = dialog->findChild<CatalogPicker *>();
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        QVERIFY(picker && buttons);
        auto *search = named<QLineEdit>(*picker, u"Search catalog choices"_s);
        QVERIFY(search);
        search->setText(u"JS-12-00"_s);
        QCOMPARE(results(*picker)->count(), 1);
        QVERIFY(selectChoice(*picker, results(*picker)->item(0)->data(Qt::UserRole).toString()));
        picked = true;
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    choose->click();
    QVERIFY(picked);

    const auto file = QDir(output).filePath(u"CatalogReview125_Manufacturer_Parts.tbh"_s);
    QVERIFY2(doc.saveAs(file, &error), qPrintable(error));
    Document reopened;
    reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(file, &error), qPrintable(error));
    const auto &saved = reopened.model()->harness();
    QCOMPARE(saved.connectors, doc.model()->harness().connectors);
    QCOMPARE(saved.splices, doc.model()->harness().splices);
    QVERIFY(saved.wires.empty());
    for (const auto &ref : {saved.connectors.front().extra.value(u"catalogRef").toString(),
                           saved.splices.front().extra.value(u"catalogRef").toString()})
        QVERIFY(catalogPartByReference(reopened.model()->library(), ref));
    const auto bom = bom::buildBom(saved, reopened.model()->library());
    QCOMPARE(bom.parts.size(), size_t(2));
    for (const auto &pn : {plug, u"JS-12-00"_s}) {
        QVERIFY(std::any_of(bom.parts.begin(), bom.parts.end(), [&](const auto &row) {
            return row.partNumber == pn && row.quantity == 1;
        }));
    }
}


void TestBootLibrary::reviewedManufacturerUpdateExistingProfile()
{
    namespace cat = io::catalog;
    auto prior = catalogReview124();
    QCOMPARE(prior.catalogParts.size(), size_t(203));
    const auto full = libraryStore::defaultLibrary();
    const auto part = [&](QStringView pn) {
        const auto it = std::find_if(full.catalogParts.begin(), full.catalogParts.end(), [&](const auto &p) {
            return p.value(u"partNumber").toString() == pn;
        });
        return it == full.catalogParts.end() ? QJsonObject{} : *it;
    };
    auto locked = part(u"HDP26-24-91SN-P064");
    const auto removed = part(u"114018");
    QVERIFY(!locked.isEmpty() && !removed.isEmpty());
    locked.remove(u"packVersion");
    locked[u"notes"] = u"Retain local housing notes"_s;
    locked[u"locked"] = true;
    prior.catalogParts.push_back(locked);
    const QJsonObject custom{{u"schemaVersion"_s,1},{u"category"_s,u"contacts-seals-plugs"_s},
        {u"type"_s,u"contact"_s},{u"manufacturer"_s,u"Fixture"_s},{u"partNumber"_s,u"CR125-LOCAL"_s}};
    prior.catalogParts.push_back(custom);
    prior.libraryExtra[u"deletedCatalogIdentities"] = QJsonArray{cat::identity(removed)};
    QString error;
    QVERIFY2(libraryStore::saveUserLibrary(prior, &error), qPrintable(error));
    QCOMPARE(libraryStore::loadUserLibrary(&error), prior);
    LibraryDialog library(prior);
    auto *page = library.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *update = named<QPushButton>(*page, u"Update Library"_s);
    if (!update) {
        for (auto *button : page->findChildren<QPushButton *>())
            if (button->text() == u"Update Library") update = button;
    }
    QVERIFY(update && update->menu());

    const auto inspect = [&](bool apply) {
        bool inspected = false;
        bool summary = false;
        QTimer::singleShot(0, &library, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (!inspected) dialog->reject(); });
            auto *rows = named<QTableWidget>(*dialog, u"Import decisions"_s);
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            QVERIFY(rows && buttons);
            QCOMPARE(rows->rowCount(), 231);
            int additions = 0;
            for (int i=0; i<rows->rowCount(); ++i) {
                const auto label = rows->item(i,3)->text();
                const bool checked = rows->item(i,0)->checkState() == Qt::Checked;
                if (label.contains(u"HDP26-24-91SN-P064")) {
                    QVERIFY(rows->item(i,4)->text().contains(u"locked"));
                    QVERIFY(!checked);
                } else if (label.contains(u"114018")) {
                    QVERIFY(rows->item(i,4)->text().contains(u"Previously deleted"));
                    QVERIFY(!checked);
                } else {
                    QCOMPARE(rows->item(i,2)->text(), u"Missing"_s);
                    QVERIFY(checked);
                    ++additions;
                }
            }
            QCOMPARE(additions, 229);
            inspected = true;
            if (!apply) { dialog->reject(); return; }
            QTimer::singleShot(0, &library, [&] {
                if (auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    summary = notice->text().contains(u"229 record(s) added, 0 changed");
                    notice->accept();
                }
            });
            buttons->button(QDialogButtonBox::Apply)->click();
        });
        page->reviewMissingPacks(libraryStore::bundledCatalogReview125Paths(), true);
        return inspected && (!apply || summary);
    };
    QVERIFY(inspect(false));
    QCOMPARE(library.library(), prior);
    QVERIFY(inspect(true));
    QCOMPARE(libraryStore::loadUserLibrary(&error), prior);
    library.accept();
    QVERIFY2(libraryStore::saveUserLibrary(library.library(), &error), qPrintable(error));
    const auto saved = libraryStore::loadUserLibrary(&error);
    QCOMPARE(saved.catalogParts.size(), size_t(434));
    for (const auto &record : prior.catalogParts)
        QVERIFY(std::find(saved.catalogParts.begin(), saved.catalogParts.end(), record) != saved.catalogParts.end());
    QVERIFY(std::none_of(saved.catalogParts.begin(), saved.catalogParts.end(), [&](const auto &p) {
        return cat::identity(p) == cat::identity(removed);
    }));
    LibraryDialog reopened(saved);
    auto *reopenedPage = reopened.findChild<CatalogPage *>();
    QVERIFY(reopenedPage);
    for (const auto &path : libraryStore::bundledCatalogReview125Paths()) {
        const auto file = io::readResource(path);
        QVERIFY(file.has_value());
        const auto preview = cat::previewPack(*file, saved);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        // The ordinary import preview detects the same remaining deleted
        // identity. The bundled reviewer restores it only by explicit choice.
        for (const auto &row : preview.rows)
            if (row.change == cat::Change::Add) QCOMPARE(cat::identity(row.incoming), cat::identity(removed));
    }

    bool noDefaults = false;
    QTimer::singleShot(0, &reopened, [&] {
        auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        QVERIFY(modal);
        const auto close = qScopeGuard([&] { modal->reject(); });
        auto *rows = named<QTableWidget>(*modal, u"Import decisions"_s);
        QVERIFY(rows);
        QCOMPARE(rows->rowCount(), 2);
        noDefaults = rows->item(0,0)->checkState() != Qt::Checked && rows->item(1,0)->checkState() != Qt::Checked;
    });
    reopenedPage->reviewMissingPacks(libraryStore::bundledCatalogReview125Paths(), true);
    QVERIFY(noDefaults);
    QCOMPARE(reopened.library(), saved);
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}


void TestBootLibrary::dtmKeyDOfflinePackCustomerWorkflow()
{
    // Same delivered bytes, copied out of the test-only resource to exercise
    // the customer's ordinary offline JSON file picker (no application changes).
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto packPath = temp.filePath(u"te-dtm-12-key-d-2026-12.json"_s);
    QVERIFY(QFile::copy(u":/test-catalog/te-dtm-12-key-d-2026-12.json"_s, packPath));
    QFile pack(packPath); QVERIFY(pack.open(QIODevice::ReadOnly));
    const auto bytes = pack.readAll(); pack.close();
    const auto originalName = QCoreApplication::applicationName();
    const bool nativeDialogs = !QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    // Native Windows widgets are used by this suite; use the Qt file picker
    // for reproducible selection on all three platforms, not OS shell automation.
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
    const auto restore = qScopeGuard([&] {
        QFile::remove(libraryStore::userLibraryPath());
        QFile::remove(libraryStore::userLibraryBackupPath());
        QCoreApplication::setApplicationName(originalName);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, !nativeDialogs);
    });
    QVERIFY(!QFile::exists(libraryStore::userLibraryPath()));
    QString error;
    const Library fresh = catalogReview123();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(fresh.catalogParts.size(), size_t(184));
    QVERIFY2(libraryStore::saveUserLibrary(fresh, &error), qPrintable(error));
    const auto preview = io::catalog::previewPack(bytes, fresh);
    QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
    QCOMPARE(preview.packVersion, u"te-dtm-12-key-d-2026-12.1"_s);
    QCOMPARE(preview.rows.size(), size_t(7));
    QList<int> conflicts;
    for (const auto &row : preview.rows) {
        QVERIFY(row.change == io::catalog::Change::Add || row.change == io::catalog::Change::Conflict);
        if (row.change == io::catalog::Change::Conflict) conflicts.append(row.line);
    }
    QCOMPARE(conflicts.size(), qsizetype(3));
    auto expectedFresh = io::catalog::apply(fresh, preview, conflicts);
    const auto beforeImport = io::catalog::records(fresh);
    QStringList imported;
    for (const auto &part : io::catalog::records(expectedFresh)) {
        if (std::find(beforeImport.begin(), beforeImport.end(), part) == beforeImport.end())
            imported.append(io::catalog::identity(part));
    }
    imported.sort();
    QCOMPARE(imported.size(), 7);
    expectedFresh.libraryExtra[u"importedCatalogIdentities"] = QJsonArray::fromStringList(imported);
    QCOMPARE(expectedFresh.catalogParts.size(), size_t(188));
    const auto find = [](const Library &lib, const QString &pn) -> const QJsonObject * {
        const auto at = std::find_if(lib.catalogParts.begin(), lib.catalogParts.end(), [&](const auto &p) {
            return p.value(u"partNumber").toString() == pn;
        });
        return at == lib.catalogParts.end() ? nullptr : &*at;
    };
    // Review actual file import, with unchanged conflicts unchecked. Select
    // only the documented updates deliberately; never change a locked row.
    const auto import = [&](LibraryDialog &library, int adds, int changes, int locked, bool cancel, bool repeat) {
        auto *page = library.findChild<CatalogPage *>();
        QAction *action = nullptr;
        for (auto *button : page->findChildren<QPushButton *>()) if (button->menu())
            for (auto *a : button->menu()->actions()) if (a->text().startsWith(u"Import an offline pack or CSV"_s)) action = a;
        if (!action) return false;
        int phase = 0;
        bool reviewOk = false, summaryOk = false;
        QTimer driver, timeout;
        connect(&timeout, &QTimer::timeout, &library, [] {
            if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                qWarning().noquote() << "DTM import timed out in" << modal->windowTitle();
                if (auto *message = qobject_cast<QMessageBox *>(modal)) qWarning().noquote() << message->text();
                modal->reject();
            }
        });
        connect(&driver, &QTimer::timeout, &library, [&] {
            auto *modal = QApplication::activeModalWidget();
            if (auto *files = qobject_cast<QFileDialog *>(modal); files && phase == 0) {
                // QFileDialog remembers its previous directory. On repeated
                // imports selectFile() can race the asynchronous file model.
                // Enter the full path in the real filename editor after the
                // dialog has opened, then activate its Open button.
                auto *filename = files->findChild<QLineEdit *>(u"fileNameEdit"_s);
                auto *box = files->findChild<QDialogButtonBox *>();
                auto *open = box ? box->button(QDialogButtonBox::Open) : nullptr;
                if (!filename || !open) return;
                files->setDirectory(temp.path());
                phase = 1;
                QTimer::singleShot(150, files, [filename,open,packPath] {
                    filename->setText(packPath);
                    QTimer::singleShot(0, open, &QPushButton::click);
                });
            } else if (auto *message = qobject_cast<QMessageBox *>(modal); message && phase == 2) {
                summaryOk = repeat ? message->text().contains(u"0 records added, 0 changed"_s)
                    : message->text().contains(u"%1 record(s) added, %2 changed"_s.arg(adds).arg(changes));
                if (!summaryOk) qWarning().noquote() << "DTM import unexpected summary:" << message->text();
                phase = 3; message->accept();
            } else if (auto *review = qobject_cast<QDialog *>(modal)) {
                auto *table = named<QTableWidget>(*review, u"Import decisions"_s);
                auto *buttons = review->findChild<QDialogButtonBox *>();
                if (!table || !buttons) return;
                if (phase == 3 && repeat) { phase = 4; QTimer::singleShot(0, buttons->button(QDialogButtonBox::Cancel), &QPushButton::click); return; }
                if (phase != 1) return;
                int a = 0, c = 0, l = 0, d = 0;
                reviewOk = table->rowCount() == 7;
                for (int i = 0; i < table->rowCount(); ++i) {
                    auto *choice = table->item(i, 0);
                    const auto status = table->item(i, 2)->text();
                    if (status == u"Add") { ++a; reviewOk &= choice->checkState() == Qt::Checked; }
                    else if (status == u"Conflict") { ++c; reviewOk &= choice->checkState() == Qt::Unchecked; if (!cancel && !repeat) choice->setCheckState(Qt::Checked); }
                    else if (status == u"Locked") { ++l; reviewOk &= !choice->data(Qt::CheckStateRole).isValid(); }
                    else if (status == u"Duplicate") ++d;
                    else reviewOk = false;
                }
                reviewOk &= a == adds && c == changes && l == locked && d == (repeat ? 7-locked : 0);
                phase = 2;
                // Apply opens a nested summary message; queue the click so the
                // repeating driver is not blocked inside its own timeout.
                QTimer::singleShot(0, buttons->button(cancel ? QDialogButtonBox::Cancel : QDialogButtonBox::Apply), &QPushButton::click);
            }
        });
        driver.start(20); timeout.start(8000);
        action->trigger();
        driver.stop(); timeout.stop();
        const bool ok = reviewOk && (cancel ? phase == 2 : summaryOk);
        if (!ok) qWarning() << "DTM import driver:" << phase << reviewOk << summaryOk << adds << changes << locked << cancel << repeat;
        return ok;
    };
    LibraryDialog first(fresh);
    QVERIFY(import(first, 4, 3, 0, true, false));
    QVERIFY(first.library() == fresh);
    QVERIFY(import(first, 4, 3, 0, false, false));
    QVERIFY(first.library() == expectedFresh);
    QVERIFY(libraryStore::loadUserLibrary(&error) == fresh); // outer OK not yet saved
    first.accept();
    QVERIFY2(libraryStore::saveUserLibrary(first.library(), &error), qPrintable(error));
    QVERIFY(libraryStore::loadUserLibrary(&error) == expectedFresh);
    LibraryDialog repeatFresh(expectedFresh);
    QVERIFY(import(repeatFresh, 0, 0, 0, false, true));
    QVERIFY(repeatFresh.library() == expectedFresh);

    // Old saved project holds the old connector evidence, pin ID and exact reference.
    const auto *oldRec = find(fresh, u"DTM04-12PD"_s); QVERIFY(oldRec);
    Document prior; prior.model()->setUserLibrary(fresh);
    Harness before; auto saved = testing::connector(u"OLD"_s,12);
    saved.manufacturer = u"TE Connectivity"_s; saved.partNumber = u"DTM04-12PD"_s;
    saved.extra[u"catalogRef"] = catalogReference(*oldRec);
    before.connectors = {saved}; prior.model()->reset(before);
    const auto priorPath = temp.filePath(u"pre-update.tbh"_s);
    QVERIFY2(prior.saveAs(priorPath, &error), qPrintable(error));

    // Representative existing profile, including a locked plug and a user-created record.
    Library existing = fresh;
    QJsonObject lockedPlug;
    for (auto &part : existing.catalogParts) if (part.value(u"partNumber").toString() == u"0413-204-2005") {
        part[u"locked"] = true; part[u"notes"] = u"Local locked plug evidence"_s; lockedPlug = part;
    }
    QVERIFY(!lockedPlug.isEmpty());
    const QJsonObject custom{{u"schemaVersion"_s,1},{u"category"_s,u"contacts-seals-plugs"_s},
        {u"type"_s,u"contact"_s},{u"manufacturer"_s,u"Test only"_s},{u"partNumber"_s,u"MY-CUSTOM-CONTACT"_s}};
    existing.catalogParts.push_back(custom);
    QVERIFY2(libraryStore::saveUserLibrary(existing, &error), qPrintable(error));
    LibraryDialog update(libraryStore::loadUserLibrary(&error));
    QVERIFY(import(update, 4, 2, 1, false, false));
    const auto revised = update.library();
    QCOMPARE(revised.catalogParts.size(), size_t(189));
    QVERIFY(*find(revised,u"0413-204-2005"_s) == lockedPlug);
    QVERIFY(*find(revised,u"MY-CUSTOM-CONTACT"_s) == custom);
    QVERIFY(libraryStore::loadUserLibrary(&error) == existing);
    update.accept();
    QVERIFY2(libraryStore::saveUserLibrary(revised,&error),qPrintable(error));
    const auto loaded = libraryStore::loadUserLibrary(&error);
    QVERIFY(loaded == revised);
    LibraryDialog again(loaded);
    QVERIFY(import(again, 0, 0, 1, false, true));
    QVERIFY(again.library() == loaded);
    Document oldCopy; oldCopy.model()->setUserLibrary(loaded);
    QVERIFY2(oldCopy.open(priorPath,&error),qPrintable(error));
    QCOMPARE(oldCopy.model()->harness().connectors,before.connectors);
    QVERIFY(*catalogConnectorRecord(oldCopy.model()->library(),saved) == *oldRec);

    // Search all new/revised rows in the actual category-specific catalog table.
    auto *catalog = again.findChild<CatalogPage *>(); QVERIFY(catalog);
    auto *search = named<QLineEdit>(*catalog,u"Search parts and sources"_s);
    auto *table = named<QTableWidget>(*catalog,u"Catalog results"_s);
    auto *details = named<QTextBrowser>(*catalog,u"Catalog part details"_s);
    QVERIFY(search && table && details);
    const auto checkCategory = [&](const QString &category,const QString &pn,bool catalogOnly) {
        catalog->restrictToCategory(category); search->setText(pn);
        for (int i=0;i<table->rowCount();++i) if (table->item(i,2)->text()==pn) {
            table->selectRow(i); return details->toPlainText().contains(u"Catalog only"_s)==catalogOnly;
        }
        return false;
    };
    for (const auto &pn : {u"DTM04-12PD"_s,u"DTM06-12SD"_s}) QVERIFY(checkCategory(u"connectors"_s,pn,false));
    for (const auto &pn : {u"0460-202-20141"_s,u"0462-201-20141"_s,u"0413-204-2005"_s}) QVERIFY(checkCategory(u"contacts-seals-plugs"_s,pn,false));
    for (const auto &pn : {u"DTM12P-BT"_s,u"DTM12S-BT"_s}) QVERIFY(checkCategory(u"boots-backshells"_s,pn,true));
    const auto *pinHousing=find(loaded,u"DTM04-12PD"_s), *socketHousing=find(loaded,u"DTM06-12SD"_s);
    QVERIFY(pinHousing && socketHousing);
    QVERIFY(!pinHousing->contains(u"physicalFaces") && !pinHousing->contains(u"cavities"));
    QCOMPARE(socketHousing->value(u"cavities").toArray().size(),qsizetype(12));
    QVERIFY(connectorCatalogError(*socketHousing).isEmpty());
    const auto face=socketHousing->value(u"physicalFaces").toArray().first().toObject();
    QCOMPARE(face.value(u"view").toString(),u"mating"_s);
    const auto cavities=face.value(u"cavities").toArray();
    QCOMPARE(cavities.first().toObject().value(u"label").toString(),u"6"_s);
    QCOMPARE(cavities.last().toObject().value(u"label").toString(),u"12"_s);
    QVERIFY(!catalogConnectorFaceIllustration(*socketHousing).isNull());
    // Real connector selector and pin-cell delegate, in a newly designed project.
    Document doc; doc.model()->setUserLibrary(loaded); Harness project;
    auto p=testing::connector(u"P"_s,1), s=testing::connector(u"S"_s,1);
    project.connectors={p,s}; doc.model()->reset(project);
    ConnectorPanel panel(&doc); panel.resize(800,850); panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));
    panel.setConnector(p.id);
    auto *pn=named<QLineEdit>(panel,u"Connector part number"_s); QVERIFY(pn);
    bool warned=false;
    QTimer::singleShot(0,&panel,[&]{if(auto *message=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
        for(auto *button:message->buttons()) if(button->text()==u"Use schematic positions") { warned=true;button->click();return; }
        message->reject();
    }});
    QVERIFY(chooseHousingField(pn,u"DTM04-12PD"_s)); QVERIFY(warned);
    QCOMPARE(doc.model()->find<Connector>(p.id)->pins.size(),size_t(12));
    auto *mates=named<QComboBox>(panel,u"Documented mating options"_s); QVERIFY(mates && mates->findData(u"DTM06-12SD"_s)>=0);
    const auto assign = [&](int row, int column, const QString &part) {
        auto *pins=named<QTableView>(panel,u"Pins"_s); if(!pins)return false;
        const auto index=pins->model()->index(row,column); pins->setCurrentIndex(index); pins->scrollTo(index); pins->edit(index); QCoreApplication::processEvents();
        QLineEdit *editor=nullptr; for(auto *line:pins->findChildren<QLineEdit *>()) if(line->isVisible()&&line->completer())editor=line;
        if(!editor)return false;
        auto *completion=editor->completer(); QModelIndex option;
        for(int i=0;i<completion->model()->rowCount();++i) { auto candidate=completion->model()->index(i,0); if(candidate.data(Qt::UserRole).toString()==part)option=candidate; }
        if(!option.isValid()||!option.data().toString().contains(u"made for"_s))return false;
        editor->setText(part); completion->popup()->hide(); QTest::keyClick(editor,Qt::Key_Return); QCoreApplication::processEvents();
        return true;
    };
    QVERIFY(assign(0,PinTableModel::Terminal,u"0460-202-20141"_s));
    QVERIFY(assign(1,PinTableModel::PlugPart,u"0413-204-2005"_s));
    panel.setConnector(s.id);
    QVERIFY(chooseHousingField(pn,u"DTM06-12SD"_s));
    QCOMPARE(doc.model()->find<Connector>(s.id)->pins.size(),size_t(12));
    QVERIFY(mates->findData(u"DTM04-12PD"_s)>=0);
    QVERIFY(assign(0,PinTableModel::Terminal,u"0462-201-20141"_s));
    const auto &actualP=*doc.model()->find<Connector>(p.id), &actualS=*doc.model()->find<Connector>(s.id);
    QCOMPARE(actualP.pins[0].terminalPartNumber,u"0460-202-20141"_s);
    QVERIFY(actualP.pins[1].isCavityPlug && actualP.pins[1].plugPartNumber==u"0413-204-2005");
    QCOMPARE(actualS.pins[0].terminalPartNumber,u"0462-201-20141"_s);
    QCOMPARE(actualP.extra.value(u"catalogRef").toString(),catalogReference(*pinHousing));
    QCOMPARE(actualS.extra.value(u"catalogRef").toString(),catalogReference(*socketHousing));
    const auto expected=doc.model()->harness().connectors;
    const auto projectPath=temp.filePath(u"dtm-key-d.tbh"_s);
    QVERIFY2(doc.saveAs(projectPath,&error),qPrintable(error));
    Document reopen; reopen.model()->setUserLibrary({});
    QVERIFY2(reopen.open(projectPath,&error),qPrintable(error));
    QCOMPARE(reopen.model()->harness().connectors,expected);
    QVERIFY(*catalogConnectorRecord(reopen.model()->library(),expected[1])==*socketHousing);
    QVERIFY(find(reopen.model()->library(),u"0460-202-20141"_s));
    QVERIFY(find(reopen.model()->library(),u"0462-201-20141"_s));
    QVERIFY(find(reopen.model()->library(),u"0413-204-2005"_s));
    QSet<QString> identities;
    for(const auto &part:loaded.catalogParts) identities.insert(io::catalog::identity(part));
    QCOMPARE(identities.size(),qsizetype(189));
}


void TestBootLibrary::pro8BundledUpdateExplicitReview()
{
    // Build an exact old default in memory from the six unchanged starter
    // resources; customize two records and retain a locally created part.
    Library old;
    for (const auto &path : libraryStore::bundledCatalogPaths()) {
        const auto pack = io::readResource(path);
        QVERIFY(pack.has_value());
        const auto preview = io::catalog::previewPack(*pack, old);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        old = io::catalog::apply(old, preview);
    }
    QCOMPARE(old.catalogParts.size(), size_t(151));
    QJsonObject locked;
    for (auto &record : old.catalogParts) {
        if (record.value(u"partNumber").toString() == u"1473416-1") {
            record[u"notes"] = u"Keep my locked housing"_s;
            record[u"locked"] = true;
            locked = record;
        }
    }
    QVERIFY(!locked.isEmpty());
    const QJsonObject custom{{u"schemaVersion"_s, 1}, {u"category"_s, u"contacts-seals-plugs"_s},
        {u"type"_s, u"contact"_s}, {u"manufacturer"_s, u"Test only"_s},
        {u"partNumber"_s, u"MY-RETAINED-CONTACT"_s}};
    old.catalogParts.push_back(custom);
    QString error;
    QVERIFY2(libraryStore::saveUserLibrary(old, &error), qPrintable(error));
    const auto activePath = libraryStore::userLibraryPath();
    QFile active(activePath); QVERIFY(active.open(QIODevice::ReadOnly));
    const auto before = active.readAll(); active.close();
    const auto existing = libraryStore::loadUserLibrary(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(existing == old);
    QVERIFY(active.open(QIODevice::ReadOnly)); QCOMPARE(active.readAll(), before); active.close();
    LibraryDialog dialog(existing);
    auto *page = dialog.findChild<CatalogPage *>(); QVERIFY(page);

    bool correctPreview = false, accepted = false;
    int phase = 0;
    QTimer driver, deadline;
    connect(&deadline, &QTimer::timeout, &dialog, [] {
        if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) modal->reject();
    });
    connect(&driver, &QTimer::timeout, &dialog, [&] {
        auto *modal = QApplication::activeModalWidget();
        if (auto *message = qobject_cast<QMessageBox *>(modal)) {
            accepted = message->text().contains(u"9 record(s) added, 1 changed"_s);
            message->accept(); return;
        }
        auto *window = qobject_cast<QDialog *>(modal);
        if (!window) return;
        auto *decisions = named<QTableWidget>(*window, u"Import decisions"_s);
        auto *buttons = window->findChild<QDialogButtonBox *>();
        if (!decisions || !buttons) return;
        if (phase == 0) {
            correctPreview = decisions->rowCount() == 12;
            phase = 1;
            QTimer::singleShot(0, buttons->button(QDialogButtonBox::Cancel), &QPushButton::click);
        } else if (phase == 1) {
            bool aFound = false, bLocked = false, cUnchecked = false;
            for (int r = 0; r < decisions->rowCount(); ++r) {
                const auto name = decisions->item(r, 3)->text();
                if (name.contains(u"4-1437290-1"_s)) {
                    aFound = decisions->item(r, 0)->checkState() == Qt::Unchecked;
                    decisions->item(r, 0)->setCheckState(Qt::Checked);
                } else if (name.contains(u"1473416-1"_s)) {
                    bLocked = decisions->item(r, 2)->text().contains(u"Locked"_s, Qt::CaseInsensitive);
                } else if (name.contains(u"4-1437290-0"_s)) {
                    cUnchecked = decisions->item(r, 0)->checkState() == Qt::Unchecked;
                }
            }
            correctPreview &= aFound && bLocked && cUnchecked;
            phase = 2;
            QTimer::singleShot(0, buttons->button(QDialogButtonBox::Apply), &QPushButton::click);
        }
    });
    deadline.start(5000); driver.start(10);
    page->reviewMissingPacks({libraryStore::bundledPro8UpdatePath()}, true);
    QVERIFY(correctPreview && phase == 1);
    QVERIFY(dialog.library() == old);
    page->reviewMissingPacks({libraryStore::bundledPro8UpdatePath()}, true);
    deadline.stop(); driver.stop();
    QVERIFY(correctPreview && accepted && phase == 2);
    dialog.accept();
    const auto reviewed = dialog.library();
    QCOMPARE(reviewed.catalogParts.size(), size_t(161));
    QVERIFY(std::find(reviewed.catalogParts.begin(), reviewed.catalogParts.end(), locked) != reviewed.catalogParts.end());
    QVERIFY(std::find(reviewed.catalogParts.begin(), reviewed.catalogParts.end(), custom) != reviewed.catalogParts.end());
    const auto *a = documentedConnector(reviewed, u"TE Connectivity"_s, u"4-1437290-1"_s);
    const auto *c = documentedConnector(reviewed, u"TE Connectivity"_s, u"4-1437290-0"_s);
    QVERIFY(a && c);
    QCOMPARE(a->value(u"terminals").toArray().size(), qsizetype(3));
    QVERIFY(!c->contains(u"terminals"));
    QVERIFY(active.open(QIODevice::ReadOnly)); QCOMPARE(active.readAll(), before); active.close();
    QVERIFY2(libraryStore::saveUserLibrary(reviewed, &error), qPrintable(error));
    QVERIFY(libraryStore::loadUserLibrary(&error) == reviewed);
    QFile backup(libraryStore::userLibraryBackupPath()); QVERIFY(backup.open(QIODevice::ReadOnly));
    QCOMPARE(backup.readAll(), before); backup.close();
    QVERIFY(QFile::remove(activePath));
}


void TestBootLibrary::existingProfileUpdateActualUiTapeAndNativeConnector()
{
    // Synthetic isolated 1.3-era profile: retain native housing, imported RT-375 and
    // a locked user note; the two reviewed new packs have never been installed.
    Library existing = catalogReview123();
    std::erase_if(existing.catalogParts, [](const auto &p) {
        return p.value(u"packVersion").toString() == u"tesa-tape-2026-12.1" ||
               p.value(u"packVersion").toString() == u"te-connectors-2026-12.2" ||
               p.value(u"packVersion").toString() == u"te-pro8-abc-termination-2026-12.1";
    });
    existing.catalogVersions.removeAll(u"tesa-tape-2026-12.1"_s);
    existing.catalogVersions.removeAll(u"te-connectors-2026-12.2"_s);
    existing.catalogVersions.removeAll(u"te-pro8-abc-termination-2026-12.1"_s);
    auto custom = std::find_if(existing.catalogParts.begin(), existing.catalogParts.end(), [](const auto &p) {
        return p.value(u"partNumber").toString() == u"NB17592001";
    });
    QVERIFY(custom != existing.catalogParts.end());
    (*custom)[u"notes"] = u"Keep the existing user record"_s;
    (*custom)[u"locked"] = true;
    const auto retained = *custom;
    QString error;
    QVERIFY2(libraryStore::saveUserLibrary(existing, &error), qPrintable(error));
    LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    page->restrictToCategory(u"tape-wrap"_s);
    QCOMPARE(table->rowCount(), 3);
    QAction *review = nullptr;
    for (auto *button : page->findChildren<QPushButton *>())
        if (button->menu()) for (auto *action : button->menu()->actions())
            if (action->text() == u"Review All Missing Library Updates"_s) review = action;
    QVERIFY(review);
    bool reviewed = false, emptyReported = false, applied = false;
    int phase = 0;
    QTimer driver;
    QTimer reviewDeadline;
    reviewDeadline.setSingleShot(false);
    connect(&reviewDeadline, &QTimer::timeout, &dialog, [] {
        if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) modal->reject();
    });
    connect(&driver, &QTimer::timeout, &dialog, [&] {
        auto *modal = QApplication::activeModalWidget();
        if (auto *message = qobject_cast<QMessageBox *>(modal)) {
            if (message->text().contains(u"0 records added"_s)) emptyReported = true;
            if (message->text().contains(u"%1 record(s) added"_s.arg(currentStockCount - 84))) applied = true;
            message->accept();
        } else if (auto *window = qobject_cast<QDialog *>(modal)) {
            auto *decisions = named<QTableWidget>(*window, u"Import decisions"_s);
            if (!decisions) return;
            auto *buttons = window->findChild<QDialogButtonBox *>();
            if (!buttons) return;
            if (phase == 0) {
                int missing = 0;
                for (int r=0; r<decisions->rowCount(); ++r) {
                    if (decisions->item(r,2)->text() != u"Missing") continue;
                    ++missing;
                    decisions->item(r,0)->setCheckState(Qt::Unchecked);
                }
                reviewed = missing == currentStockCount - 84;
                phase = 1;
                QTimer::singleShot(0, buttons->button(QDialogButtonBox::Apply), &QPushButton::click);
            } else if (phase == 1 && emptyReported) {
                for (int r=0; r<decisions->rowCount(); ++r)
                    if (decisions->item(r,2)->text() == u"Missing") decisions->item(r,0)->setCheckState(Qt::Checked);
                phase = 2;
                QTimer::singleShot(0, buttons->button(QDialogButtonBox::Apply), &QPushButton::click);
            }
        }
    });
    driver.start(10);
    reviewDeadline.start(20000);
    review->trigger();
    reviewDeadline.stop();
    driver.stop();
    QVERIFY(reviewed && emptyReported && applied);
    QCOMPARE(table->rowCount(), 6);
    dialog.accept();
    QVERIFY2(libraryStore::saveUserLibrary(dialog.library(), &error), qPrintable(error));
    const auto reopened = libraryStore::loadUserLibrary(&error);
    QVERIFY(std::find(reopened.catalogParts.begin(), reopened.catalogParts.end(), retained) != reopened.catalogParts.end());
    QVERIFY(reopened.catalogVersions.contains(u"tesa-tape-2026-12.1"_s));
    QVERIFY(reopened.catalogVersions.contains(u"te-connectors-2026-12.2"_s));

    Document doc;
    doc.model()->setUserLibrary(reopened);
    Harness h;
    h.info.units = Units::Millimeters;
    Connector c; c.id = u"j1"_s; c.label = u"J1"_s; c.pins.push_back(Pin{u"p1"_s, u"1"_s});
    h.connectors.push_back(c);
    h.layoutNodes = {{u"a"_s, LayoutNodeType::Branch, {}, QPointF(0,0)}, {u"b"_s, LayoutNodeType::Branch, {}, QPointF(300,0)}};
    h.layoutSegments = {{u"branch"_s, u"a"_s, u"b"_s, 300}};
    doc.model()->reset(h);
    ConnectorPanel properties(&doc);
    properties.setConnector(c.id);
    auto *pn = named<QLineEdit>(properties, u"Connector part number"_s);
    QVERIFY(pn);
    QVERIFY(chooseHousingField(pn,u"DTM04-4P"_s));
    const auto *selected = doc.model()->find<Connector>(c.id);
    QCOMPARE(selected->manufacturer, u"TE Connectivity"_s);
    QCOMPARE(selected->pins.size(), size_t(4));
    QVERIFY(documentedConnector(doc.model()->library(), selected->manufacturer, selected->partNumber));
    QVERIFY(connectorPreviewTooltip(&doc,c.id).contains(u"data:image/png;base64"_s));
    auto *mates = named<QComboBox>(properties, u"Documented mating options"_s);
    QVERIFY(mates && mates->findData(u"DTM06-4S"_s) >= 0);
    QPushButton *physical = nullptr;
    for (auto *button : properties.findChildren<QPushButton *>())
        if (button->text().startsWith(u"Physical Face / Compatible Parts"_s)) physical = button;
    QVERIFY(physical);
    bool matchingDialog = false;
    QTimer::singleShot(50, &properties, [&] {
        if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            auto *details = modal->findChild<QTextBrowser *>();
            matchingDialog = modal->findChild<QGraphicsView *>() && details && details->toPlainText().contains(u"DTM06-4S"_s)
                && details->toPlainText().contains(u"0460-202-2031"_s);
            modal->accept();
        }
    });
    physical->click();
    QVERIFY(matchingDialog);
    QTemporaryDir project;
    QVERIFY2(doc.saveAs(project.filePath(u"exact-preview.tbh"_s), &error), qPrintable(error));
    Document isolated;
    isolated.model()->setUserLibrary({});
    QVERIFY2(isolated.open(project.filePath(u"exact-preview.tbh"_s), &error), qPrintable(error));
    QVERIFY(connectorPreviewTooltip(&isolated,c.id).contains(u"data:image/png;base64"_s));
    for (const auto &query : {u"dtm4"_s, u"dtm 4"_s, u"dtm4p"_s}) {
        const auto *record = documentedConnector(doc.model()->library(), u"TE Deutsch"_s, u"DTM04-4P"_s);
        QVERIFY(io::catalog::searchRelevance(*record, query));
    }
    bool tapeChoices = false, savedLayer = false;
    bool tapeFailed = false;
    QTimer tapeDriver;
    QTimer tapeDeadline;
    connect(&tapeDeadline, &QTimer::timeout, &dialog, [&] {
        tapeFailed = true;
        if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget())) modal->reject();
    });
    connect(&tapeDriver, &QTimer::timeout, &dialog, [&] {
        auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!modal) return;
        if (qobject_cast<QMessageBox *>(modal)) { tapeFailed = true; modal->reject(); return; }
        if (tapeFailed) { modal->reject(); return; }
        if (auto *parts = named<CatalogPicker>(*modal, u"Protection library part"_s)) {
            QString first,second;
            for(int i=0;i<results(*parts)->count();++i){
                const auto *item=results(*parts)->item(i);
                if(item->text().contains(u"51036-00060-02"_s))first=item->data(Qt::UserRole).toString();
                if(item->text().contains(u"51036-01266-02"_s))second=item->data(Qt::UserRole).toString();
            }
            auto *search=named<QLineEdit>(*parts,u"Search catalog choices"_s);
            if(search)search->setText(u"51036, tesa"_s);
            tapeChoices=!first.isEmpty()&&!second.isEmpty()&&search&&results(*parts)->count()==2;
            if(!tapeChoices||!selectChoice(*parts,first)){modal->reject();return;}
            if (auto *measure = named<QLineEdit>(*modal, u"Measured maximum underlying OD"_s)) {
                measure->setText(u"12"_s); measure->setModified(true);
            }
            auto *buttons = modal->findChild<QDialogButtonBox *>();
            QTimer::singleShot(0, buttons->button(QDialogButtonBox::Ok), &QPushButton::click);
        } else if (modal->windowTitle().contains(u"Branch Layer Manager"_s)) {
            auto *buttons = modal->findChild<QDialogButtonBox *>();
            savedLayer = true;
            QTimer::singleShot(0, buttons->button(QDialogButtonBox::Save), &QPushButton::click);
        }
    });
    tapeDriver.start(10);
    tapeDeadline.start(5000);
    manageProtectionLayers(&doc, u"branch"_s, &properties, true, {}, true);
    tapeDeadline.stop();
    tapeDriver.stop();
    QVERIFY(tapeChoices && savedLayer && !tapeFailed);
    const auto bom = bom::buildBom(doc.model()->harness(), doc.model()->library());
    QCOMPARE(bom.sleeving.size(), size_t(1));
    const double expected = 300.0 / 9.5 * std::hypot(std::numbers::pi * 12, 9.5);
    QVERIFY(std::abs(bom.sleeving.front().lengthMm - expected) < 1e-8);
    const auto path = project.filePath(u"real-tape.tbh"_s);
    QVERIFY2(doc.saveAs(path, &error), qPrintable(error));
    QVERIFY2(isolated.open(path, &error), qPrintable(error));
    const auto restoredBom = tbh::bom::buildBom(isolated.model()->harness(), isolated.model()->library());
    QCOMPARE(restoredBom.sleeving.size(), size_t(1));
    QCOMPARE(restoredBom.sleeving.front().sleevingId, bom.sleeving.front().sleevingId);
    QCOMPARE(restoredBom.sleeving.front().lengthMm, bom.sleeving.front().lengthMm);
    QCOMPARE(isolated.model()->harness().layoutSegments.front().lengthMm, 300.0);
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}

