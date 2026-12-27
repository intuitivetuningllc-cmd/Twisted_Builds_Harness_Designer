// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"

void TestBootLibrary::developmentProfileUsesSeparatePaths()
{
    const QString testOrganization = QCoreApplication::organizationName();
    const QString testName = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(u"Twisted Builds"_s);
    QCoreApplication::setApplicationName(u"Harness Designer"_s);
    const QString stableLibrary = libraryStore::userLibraryPath();
    const QString stableRecovery = Autosave::recoveryDirectory();
    const QString stableCache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const QString stableSettings = QSettings().fileName();
    configureDevelopmentProfile();
    const QString devLibrary = libraryStore::userLibraryPath();
    const QString devRecovery = Autosave::recoveryDirectory();
    const QString devCache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const QString devSettings = QSettings().fileName();
    const QString previousDisplay = QApplication::applicationDisplayName();
    const QString previousVersion = QCoreApplication::applicationVersion();
    // QSettings uses the temporary INI directory established in initTestCase.
    const QHash<QString, QVariant> priorValues{
        {u"view/workspaceGrid"_s, false}, {u"schematic/newWireRouteStyle"_s, 2},
        {u"window/geometry"_s, QByteArray("prior geometry")}, {u"catalog/dialogGeometry"_s, QByteArray("prior dialog")}};
    for (auto it = priorValues.cbegin(); it != priorValues.cend(); ++it) QSettings().setValue(it.key(), it.value());
    QApplication::setApplicationDisplayName(u"CatalogReview1.36"_s);
    QCoreApplication::setApplicationVersion(u"0.1.1"_s);
    configureDevelopmentProfile();
    QApplication::setApplicationDisplayName(u"CatalogReview1.38"_s);
    QCOMPARE(QSettings().fileName(), devSettings);
    for (auto it = priorValues.cbegin(); it != priorValues.cend(); ++it) {
        QCOMPARE(QSettings().value(it.key()), it.value());
        QSettings().remove(it.key());
    }
    QApplication::setApplicationDisplayName(previousDisplay);
    QCoreApplication::setApplicationVersion(previousVersion);
    // Write only under the disposable test identity.
    QCoreApplication::setOrganizationName(testOrganization);
    QCoreApplication::setApplicationName(testName);
    QVERIFY(devLibrary != stableLibrary);
    QVERIFY(devRecovery != stableRecovery);
    QVERIFY(devCache != stableCache);
    QVERIFY(devSettings != stableSettings);

    Library original;
    original.bootParts = {testBoot()};
    WireType wire;
    wire.id = u"legacy"_s;
    wire.name = u"Legacy wire"_s;
    original.wireTypes = {wire};
    QString error;
    QVERIFY2(libraryStore::saveUserLibrary(original, &error), qPrintable(error));
    const Library loaded = libraryStore::loadUserLibrary(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(loaded.bootParts == original.bootParts);
    QVERIFY(loaded.wireTypes == original.wireTypes);
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}


void TestBootLibrary::failedSaveLeavesActiveCatalogAlone()
{
    Theme theme;
    MainWindow window(&theme);
    auto *document = window.findChild<Document *>();
    QVERIFY(document);
    const Library before = document->model()->userLibrary();
    const QString libraryPath = libraryStore::userLibraryPath();
    // A directory at the destination makes the atomic replacement fail on every OS.
    QVERIFY(!QFile::exists(libraryPath));
    QVERIFY(QDir().mkpath(libraryPath));
    QAction *libraryAction = nullptr;
    for (auto *action : window.findChildren<QAction *>()) {
        if (action->text() == u"Parts &Library..."_s)
            libraryAction = action;
    }
    bool imported = false;
    bool warned = false;
    QTimer modalDriver;
    connect(&modalDriver, &QTimer::timeout, &window, [&] {
        auto *modal = QApplication::activeModalWidget();
        if (auto *dialog = qobject_cast<LibraryDialog *>(modal)) {
            QString summary;
            imported = dialog->importPartsCsv(io::writeBootPartsCsv({testBoot()}), &summary);
            dialog->accept();
        } else if (auto *warning = qobject_cast<QMessageBox *>(modal)) {
            warned = warning->text().contains(u"Could not save"_s);
            warning->accept();
        }
    });
    QVERIFY(libraryAction);
    modalDriver.start(10);
    libraryAction->trigger();
    modalDriver.stop();
    QVERIFY(QDir().rmdir(libraryPath));
    QVERIFY(imported);
    QVERIFY(warned);
    QVERIFY(document->model()->userLibrary() == before);
}


void TestBootLibrary::bundledCatalogAndExistingProfile()
{
    const auto original = libraryStore::loadUserLibrary(nullptr);
    QCOMPARE(original.catalogParts.size(), size_t(currentStockCount));
    QCOMPARE(original.catalogVersions, (QStringList{u"nomex-2026-12.1"_s, u"te-components-2026-12.1"_s,
                                                    u"te-connectors-2026-12.2"_s, u"tesa-tape-2026-12.1"_s, u"hardware-2026-12.1"_s,
                                                    u"reviewed-starter-2026-12.1"_s, u"te-pro8-abc-termination-2026-12.1"_s, u"label-materials-2026-12.1"_s,u"dr25-2026-12.1"_s,u"dr25-expanded-2026-12.1"_s,
                                                    u"te-dtm-12-key-d-2026-12.1"_s, u"lacing-materials-2026-12.1"_s, u"catalog-review-1-24-2026-12.1"_s,
                                                    u"hd30-hdp20-reviewed-2026-12.1"_s, u"solid-jiffy-ecumaster-reviewed-2026-12.1"_s,
                                                    u"dtm-boot-options-2026-12.1"_s, u"dt-family-variants-and-locks-2026-12.1"_s,
                                                    u"superseal-autosport-hdp20-2026-12.1"_s,
                                                    u"amphenol-radlok-2026-12.1"_s, u"dtm-product-references-2026-12.1"_s,
                                                    u"te-dtp-boots-2026-12.1"_s, u"eaton-8sta-public-2026-12.1"_s, u"te-selector-boot-references-2026-12.1"_s,
                            u"te-superseal-flange-backshells-2026-12.1"_s, u"prowire-superseal-references-2026-12.1"_s,
                            u"deutsch-adapter-housings-and-rubber-boots-2026-12.1"_s, u"souriau-8sta-2026-12.1"_s,
                            u"autosport-review-2026-12.1"_s, u"te-cut-length-materials-2026-12.1"_s,
                            u"bmw-e30-connectors-2026-12.1"_s, u"verified-wires-cables-2026-12.1"_s,
                            u"m22759-wire-designations-2026-12.1"_s, QString(review135Version), QString(review136Version), QString(review138Version), u"catalog-review-1-40-2026-12.1"_s, u"catalog-review-1-41-2026-12.1"_s,
                            u"keypad15-1-42.1"_s, u"keypad15-amphenol-1-42.1"_s, u"keypad15-te-1-42.1"_s,u"ecumaster-modules-1-43.1"_s,
                            u"catalog-review-1-45-2026-12.1"_s, u"catalog-review-1-48-2026-12.1"_s, u"catalog-review-1-50-2026-12.1"_s,
                            u"catalog-review-1-51-2026-12.1"_s}));
    const auto *dtm = documentedConnector(original, u"DEUTSCH"_s, u"DTM04-4P"_s);
    QVERIFY(dtm);
    const auto terminals = compatibleConnectorAccessories(original, *dtm, u"contact");
    QCOMPARE(terminals.size(), size_t(1));
    QCOMPARE(terminals.front()->value(u"partNumber").toString(), u"0460-202-2031"_s);
    const auto plugs = compatibleConnectorAccessories(original, *dtm, u"cavity-plug");
    QCOMPARE(plugs.size(), size_t(1));
    QCOMPARE(plugs.front()->value(u"partNumber").toString(), u"0413-204-2005"_s);
    const auto conflict = std::find_if(original.catalogParts.begin(), original.catalogParts.end(), [](const auto &p) {
        return p.value(u"partNumber").toString() == u"151-01457";
    });
    QVERIFY(conflict != original.catalogParts.end());
    QCOMPARE(conflict->value(u"verification").toString(), u"source-backed"_s);
    QCOMPARE(calc::clampDiameterFit(*conflict, {12.0, 12.0, false}, u"hard"), calc::SleevingFit::Fits);
    QCOMPARE(calc::clampDiameterFit(*conflict, {12.0, 12.0, false}, u"soft"), calc::SleevingFit::BelowApplicationRange);
    QCOMPARE(calc::clampDiameterFit(*conflict, {12.0, 12.0, false}, {}), calc::SleevingFit::Unknown);
    const auto csv = io::catalog::exportCsv(original);
    const auto preview = io::catalog::previewCsv(csv, Library{});
    QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
    const auto reimported = io::catalog::apply(Library{}, preview);
    QCOMPARE(reimported.catalogParts.size(), original.catalogParts.size());
    for (const auto &p : original.catalogParts) {
        const auto same = std::find_if(reimported.catalogParts.begin(), reimported.catalogParts.end(), [&](const auto &other) {
            return catalogReference(other) == catalogReference(p);
        });
        QVERIFY(same != reimported.catalogParts.end());
        QVERIFY(*same == p);
    }
    const auto rt = std::find_if(original.catalogParts.begin(), original.catalogParts.end(), [](const auto &part) {
        return part.value(u"partNumber").toString() == u"NB17592001";
    });
    QVERIFY(rt != original.catalogParts.end());
    const QJsonObject unrelated{{u"manufacturer"_s, u"Another maker"_s}, {u"partNumber"_s, u"OTHER-1"_s},
                                {u"description"_s, u"Related documentation RT 375"_s}};
    for (const QString &query : {u"rt"_s, u"375"_s, u"RT-375"_s, u"RT375"_s, u"rt 375"_s,
                                 u"te connectivity rt 375"_s, u"nb17592001"_s}) {
        QVERIFY2(io::catalog::searchRelevance(*rt, query).has_value(), qPrintable(query));
    }
    QVERIFY(io::catalog::searchRelevance(*rt, u"rt"_s) < io::catalog::searchRelevance(unrelated, u"rt"_s));
    LibraryDialog dialog(original);
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    QVERIFY(search && table);
    search->setText(u"rt"_s);
    QVERIFY(table->rowCount() > 0);
    QStringList found;
    for (int row = 0; row < table->rowCount(); ++row) found << table->item(row, 2)->text();
    QVERIFY(found.contains(u"NB17592001"_s));
    QVERIFY(found.contains(u"RT125-DS-050"_s));
    page->restrictToCategory(u"heat-shrink"_s);
    search->setText(u"RT375"_s);
    QCOMPARE(table->rowCount(), 7);
    QVERIFY(table->item(0, 2)->text().startsWith(u"NB"));

    // Simulate an existing 1.3 library with an override and deliberate deletions.
    Library customized = original;
    customized.catalogParts = {*rt};
    customized.catalogParts[0][u"notes"] = u"User note"_s;
    customized.catalogParts[0][u"locked"] = true;
    customized.bootParts.push_back(testBoot());
    QString error;
    QVERIFY2(libraryStore::saveUserLibrary(customized, &error), qPrintable(error));
    QVERIFY(libraryStore::loadUserLibrary(&error) == customized);
    Library changed = customized;
    changed.catalogParts[0][u"notes"] = u"Changed user note"_s;
    QVERIFY2(libraryStore::saveUserLibrary(changed, &error), qPrintable(error));
    QFile backup(libraryStore::userLibraryBackupPath());
    QVERIFY(backup.open(QIODevice::ReadOnly));
    const auto previous = io::deserializeLibrary(backup.readAll(), &error);
    QVERIFY(previous && *previous == customized);
    backup.close();
    QVERIFY(libraryStore::loadUserLibrary(&error) == changed);
    QVERIFY2(libraryStore::saveUserLibrary(changed, &error), qPrintable(error));
    QVERIFY(backup.open(QIODevice::ReadOnly));
    QCOMPARE(io::deserializeLibrary(backup.readAll(), &error)->catalogParts[0].value(u"notes").toString(), u"User note"_s);
    backup.close();
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}


void TestBootLibrary::unreadableLibraryCannotBeOverwritten()
{
    const auto path = libraryStore::userLibraryPath();
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray bytes("{broken file");
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();
    QString warning;
    QCOMPARE(libraryStore::loadUserLibrary(&warning).catalogParts.size(), size_t(currentStockCount));
    QVERIFY(!warning.isEmpty());
    QVERIFY(!libraryStore::saveUserLibrary({}, &warning));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), bytes);
    file.close();
    QVERIFY(QFile::remove(path));
}


void TestBootLibrary::catalogReview136ProfileUpgrade()
{
    namespace cat = io::catalog;
    const auto countWires = [](const Library &library) {
        return std::count_if(library.catalogParts.cbegin(), library.catalogParts.cend(), [](const auto &p) {
            return p.value(u"category") == u"wires-cables"_s;
        });
    };
    const auto evidence = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
    QString error;
    for (const auto &old : {beforeCatalogReview133(), beforeCatalogReview134(), beforeCatalogReview135(), beforeCatalogReview136(),
                            beforeFactoryPack(beforeCatalogReview148(), review138Version)}) {
        const int stockCount = int(old.catalogParts.size());
        const int adds = currentStockCount - stockCount;
        const int wireAdds = currentWireCount - int(countWires(old));
        const auto earlier = stockCount == 845;
        QCOMPARE(old.catalogParts.size(), size_t(stockCount));
        QCOMPARE(countWires(old), earlier ? 5 : stockCount == 1001 ? 156 : stockCount == 1852 ? 1007 : 1031);
        QVERIFY2(libraryStore::saveUserLibrary(old, &error), qPrintable(error));
        LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        auto *query = named<QLineEdit>(*page, u"Search parts and sources"_s);
        QVERIFY(query);
        dialog.show();
        QPushButton *notification = nullptr;
        for (auto *button : page->findChildren<QPushButton *>())
            if (button->text().startsWith(u"Review updates")) notification = button;
        QVERIFY(notification);
        if (wireAdds > 0) {
            QVERIFY(notification->isVisible());
            QVERIFY(notification->text().contains(QString::number(wireAdds)));
        }
        page->restrictToCategory(u"wires-cables"_s);
        query->setText(u"unrelated search"_s);
        bool sawReview = false, sawSummary = false;
        QTimer driver;
        connect(&driver, &QTimer::timeout, &dialog, [&] {
            if (auto *notice = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                sawSummary = notice->text().contains(u"%1 record(s) added, 0 changed"_s.arg(adds))
                    && notice->text().contains(u"0 rejected");
                if (earlier && !evidence.isEmpty())
                    QVERIFY(notice->grab().save(QDir(evidence).filePath(u"135-profile-upgrade-results.png"_s)));
                notice->accept();
                return;
            }
            auto *review = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!review || sawReview) return;
            const auto close = qScopeGuard([&] { if (!sawReview) review->reject(); });
            auto *rows = named<QTableWidget>(*review, u"Import decisions"_s);
            auto *buttons = review->findChild<QDialogButtonBox *>();
            QVERIFY(rows && buttons);
            int missing = 0;
            for (int i = 0; i < rows->rowCount(); ++i) {
                const bool add = rows->item(i,2)->text() == u"Missing";
                QCOMPARE(rows->item(i,0)->checkState(), add ? Qt::Checked : Qt::Unchecked);
                missing += add ? 1 : 0;
            }
            QCOMPARE(missing, adds);
            sawReview = true;
            QTimer::singleShot(0, buttons->button(QDialogButtonBox::Apply), &QPushButton::click);
        });
        driver.start(10);
        if (notification->isVisible()) {
            notification->click();
        } else {
            QAction *update = nullptr;
            for (auto *button : page->findChildren<QPushButton *>())
                if (button->menu()) update = button->menu()->actions().front();
            QVERIFY(update);
            update->trigger();
        }
        driver.stop();
        QVERIFY(sawReview && sawSummary);
        QCOMPARE(libraryStore::loadUserLibrary(&error), old);
        QCOMPARE(dialog.library().catalogParts.size(), size_t(currentStockCount));
        QCOMPARE(countWires(dialog.library()), currentWireCount);
        dialog.accept();
        QVERIFY2(libraryStore::saveUserLibrary(dialog.library(), &error), qPrintable(error));
        const auto saved = libraryStore::loadUserLibrary(&error);
        QCOMPARE(saved, dialog.library());
        QSet<QString> ids;
        for (const auto &part : saved.catalogParts) ids.insert(cat::identity(part));
        QCOMPARE(ids.size(), currentStockCount);
        LibraryDialog reopened(saved);
        auto *reopenedPage = reopened.findChild<CatalogPage *>();
        QVERIFY(reopenedPage);
        QAction *action = nullptr;
        for (auto *button : reopenedPage->findChildren<QPushButton *>())
            if (button->menu()) action = button->menu()->actions().front();
        QVERIFY(action);
        for (int repeat = 0; repeat < 2; ++repeat) {
            bool noNew = false;
            QTimer::singleShot(0, &reopened, [&] {
                auto *review = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(review);
                const auto close = qScopeGuard([&] { review->reject(); });
                if (auto *notice = qobject_cast<QMessageBox *>(review)) {
                    noNew = notice->text().contains(u"0 records added") && notice->text().contains(u"0 rejected");
                    if (!earlier && repeat == 1 && !evidence.isEmpty())
                        QVERIFY(notice->grab().save(QDir(evidence).filePath(u"135-repeat-zero.png"_s)));
                    return;
                }
                auto *rows = named<QTableWidget>(*review, u"Import decisions"_s);
                QVERIFY(rows);
                QCOMPARE(rows->rowCount(), pendingFactoryChanges(saved));
                noNew = true;
                for (int i = 0; i < rows->rowCount(); ++i)
                    noNew &= rows->item(i, 2)->text() == u"Changed" && rows->item(i, 0)->checkState() == Qt::Unchecked;
                if (stockCount == 1852 && repeat == 1 && !evidence.isEmpty())
                    QVERIFY(review->grab().save(QDir(evidence).filePath(u"135-repeat-zero.png"_s)));
            });
            action->trigger();
            QVERIFY(noNew);
        }
    }
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}


void TestBootLibrary::exactHousingEvidencePreservesAcceptedProfile()
{
    const auto baseline = catalogReview123();
    const auto *revised = documentedConnector(baseline, u"TE Connectivity"_s, u"DTM04-12PD"_s);
    QVERIFY(revised);
    QCOMPARE(revised->value(u"cavityCount").toInt(), 12);
    QCOMPARE(revised->value(u"details").toObject().value(u"documentedRows").toInt(), 2);
    QCOMPARE(revised->value(u"keyCode").toString(), u"D"_s);
    QVERIFY(revised->value(u"cavities").toArray().isEmpty());
    QVERIFY(revised->value(u"physicalFaces").toArray().isEmpty());
    const auto predecessor = io::readResource(QStringLiteral(":/catalog/dtm04-12pd-accepted-1.6.json"));
    QVERIFY(predecessor.has_value());
    const auto prior = QJsonDocument::fromJson(*predecessor).object();
    QVERIFY(!prior.isEmpty());
    Library accepted = baseline;
    const auto at = std::find(accepted.catalogParts.begin(), accepted.catalogParts.end(), *revised);
    QVERIFY(at != accepted.catalogParts.end());
    const size_t index = size_t(std::distance(accepted.catalogParts.begin(), at));
    *at = prior;
    accepted.bootParts = {testBoot()};
    QString error;
    QVERIFY2(libraryStore::saveUserLibrary(accepted, &error), qPrintable(error));
    const auto savedBytes = [] {
        QFile file(libraryStore::userLibraryPath());
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    const auto originalBytes = savedBytes();
    QVERIFY(!originalBytes.isEmpty());
    auto expected = accepted;
    expected.catalogParts[index] = *revised;
    QVERIFY(libraryStore::loadUserLibrary(&error) == expected);
    QVERIFY(error.isEmpty());
    QVERIFY(libraryStore::loadUserLibrary(&error) == expected); // idempotent
    QCOMPARE(savedBytes(), originalBytes);
    accepted.catalogParts[index][u"userLabel"] = u"Private customer label"_s;
    accepted.catalogParts[index][u"locked"] = true;
    QVERIFY2(libraryStore::saveUserLibrary(accepted, &error), qPrintable(error));
    QVERIFY(libraryStore::loadUserLibrary(&error) == accepted);
    accepted.catalogParts.erase(accepted.catalogParts.begin() + index);
    QVERIFY2(libraryStore::saveUserLibrary(accepted, &error), qPrintable(error));
    QVERIFY(libraryStore::loadUserLibrary(&error) == accepted); // deliberate deletion stays deleted
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}


void TestBootLibrary::catalogReview124LegacyProfileMatrix()
{
    namespace cat = io::catalog;
    const auto legacy = catalogReview123();
    QCOMPARE(legacy.catalogParts.size(), size_t(184));
    const auto dtm = io::readResource(libraryStore::bundledDtmKeyDPath());
    const auto lacing = io::readResource(libraryStore::bundledLacingPath());
    QVERIFY(dtm && lacing);
    const auto withDtm = cat::previewPack(*dtm, legacy);
    QList<int> replacements;
    for (const auto &row : withDtm.rows)
        if (row.change == cat::Change::Conflict) replacements.append(row.line);
    QCOMPARE(replacements.size(), 3);
    const auto lacingBytes = *lacing;
    const auto laced = [&](const Library &before) { return cat::apply(before, cat::previewPack(lacingBytes, before)); };
    const auto reviewed = laced(cat::apply(legacy, withDtm, replacements));
    const std::array<Library,19> cases{
        legacy, laced(legacy), cat::apply(legacy, withDtm), reviewed, catalogReview124(),
        catalogReview126(), catalogReview127(), catalogReview129(), beforeCatalogReview130(), beforeCatalogReview133(),
        beforeCatalogReview134(), beforeCatalogReview135(), beforeCatalogReview136(),
        beforeFactoryPack(beforeFactoryPack(beforeFactoryPack(beforeCatalogReview142(), u"catalog-review-1-41-2026-12.1"), u"catalog-review-1-40-2026-12.1"), review138Version),
        beforeFactoryPack(beforeCatalogReview142(), u"catalog-review-1-41-2026-12.1"), beforeCatalogReview142(),
        beforeFactoryPack(beforeCatalogReview148(), u"catalog-review-1-45-2026-12.1"), beforeCatalogReview148(), libraryStore::defaultLibrary()};
    const std::array sizes{184,185,188,189,203,434,436,497,622,845,1001,1852,1967,1992,1998,2004,2020,2024,currentStockCount};
    QString error;
    const auto versionOf = [](const QJsonObject &p) { return p.value(u"packVersion").toString(); };
    for (size_t i = 0; i < cases.size(); ++i) {
        QCOMPARE(cases[i].catalogParts.size(), size_t(sizes[i]));
        QVERIFY2(libraryStore::saveUserLibrary(cases[i], &error), qPrintable(error));
        QFile disk(libraryStore::userLibraryPath());
        QVERIFY(disk.open(QIODevice::ReadOnly));
        const auto original = disk.readAll();
        disk.close();
        LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
        auto *page = dialog.findChild<CatalogPage *>();
        QVERIFY(page);
        QAction *all = nullptr;
        for (auto *button : page->findChildren<QPushButton *>()) {
            if (!button->menu()) continue;
            for (auto *action : button->menu()->actions())
                if (action->text() == u"Review All Missing Library Updates") all = action;
        }
        QVERIFY(all);
        bool observed = false;
        QTimer::singleShot(0, &dialog, [&] {
            auto *review = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(review);
            const auto close = qScopeGuard([&] { review->reject(); });
            if (const auto *notice = qobject_cast<QMessageBox *>(review)) {
                QCOMPARE(i, cases.size() - 1);
                QVERIFY(notice->text().contains(u"No missing records or changed values."_s));
            } else {
                auto *rows = named<QTableWidget>(*review,u"Import decisions"_s);
                auto *compare = named<QTableWidget>(*review,u"Existing and incoming values"_s);
                QVERIFY(rows && compare);
                int missing = 0, updates = 0;
                for (int j = 0; j < rows->rowCount(); ++j) {
                    const auto state = rows->item(j,2)->text();
                    if (state == u"Missing") ++missing;
                    if (state != u"Changed") continue;
                    ++updates;
                    QCOMPARE(rows->item(j,0)->checkState(), Qt::Unchecked);
                    QVERIFY(rows->item(j,4)->text().contains(u"[107]"_s));
                    rows->setCurrentCell(j, 3);
                    QVERIFY(compare->rowCount() > 0);
                }
                QCOMPARE(missing, currentStockCount - sizes[i]);
                QCOMPARE(updates, pendingFactoryChanges(cases[i]));
                QCOMPARE(compare->horizontalHeaderItem(1)->text(), u"Existing"_s);
                QCOMPARE(compare->horizontalHeaderItem(2)->text(), u"Incoming"_s);
                const auto out = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
                if (i == 2 && !out.isEmpty())
                    QVERIFY(review->grab().save(QDir(out).filePath(u"11-library-update-review.png"_s)));
            }
            observed = true;
        });
        all->trigger();
        QVERIFY(observed);
        QVERIFY(dialog.library() == cases[i]);
        QVERIFY(disk.open(QIODevice::ReadOnly));
        QCOMPARE(disk.readAll(), original);
    }
    const auto prior = beforeFactoryPack(cases.back(), u"catalog-review-1-51-2026-12.1");
    const auto fullyUpdated = beforeFactoryPack(prior, u"catalog-review-1-50-2026-12.1");
    QCOMPARE(std::count_if(fullyUpdated.catalogParts.begin(), fullyUpdated.catalogParts.end(),
        [&](const auto &part) { return versionOf(part) == u"catalog-review-1-24-2026-12.1"; }), 16);
    QCOMPARE(std::count_if(fullyUpdated.catalogParts.begin(), fullyUpdated.catalogParts.end(),
        [&](const auto &part) { return versionOf(part) == u"catalog-review-1-41-2026-12.1"; }), 9);
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}


void TestBootLibrary::stageTwoWritesSeparateCatalog()
{
    const auto production = libraryStore::userLibraryPath();
    QVERIFY(production.endsWith(u"/library.json"));
    const auto preview = QFileInfo(production).dir().filePath(u"library-catalog-review-1.6.json"_s);
    QVERIFY(QDir().mkpath(QFileInfo(production).absolutePath()));
    const QByteArray original = R"({"wireTypes":[{"id":"legacy","name":"Old wire"}]})";
    QFile file(production);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(original), original.size());
    file.close();
    QFile historical(preview);
    QVERIFY(historical.open(QIODevice::WriteOnly));
    QCOMPARE(historical.write(original), original.size());
    historical.close();
    QString error;
    auto catalog = libraryStore::loadUserLibrary(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(catalog.wireTypes.size(), size_t(1));
    QCOMPARE(catalog.wireTypes.front().name, u"Old wire"_s);
    QVERIFY(catalog.catalogParts.empty());
    QVERIFY(libraryStore::historicalLibraryPaths().contains(preview));
    catalog.bootParts = {testBoot()};
    QVERIFY2(libraryStore::saveUserLibrary(catalog, &error), qPrintable(error));
    QVERIFY(historical.open(QIODevice::ReadOnly));
    QCOMPARE(historical.readAll(), original);
    historical.close();
    QVERIFY(libraryStore::loadUserLibrary(&error) == catalog);
    QVERIFY(QFile::remove(preview));
    QVERIFY(QFile::remove(production));
    QVERIFY(QFile::remove(libraryStore::userLibraryBackupPath()));
}


void TestBootLibrary::unchangedLegacyMeasurementsKeepFullPrecision()
{
    Library input;
    input.wireTypes = {{u"wire"_s, u"Wire"_s, {{Gauge{0.123456789, GaugeSystem::Mm2}, 1.123456789}}, false, {}}};
    input.sleevings = {{u"sleeve"_s, u"Sleeve"_s, SleevingKind::HeatShrink, u"fine"_s,
        6.123456789, 3.123456789, false, {}}};
    PinPart terminal;
    terminal.partNumber = u"0007"_s;
    terminal.wireMin = Gauge{0.123456789, GaugeSystem::Mm2};
    terminal.insulationMinMm = 2.123456789;
    input.pinParts = {terminal};
    LibraryDialog dialog(input);
    dialog.accept();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QVERIFY(dialog.library() == input);
}

