// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"

void TestBootLibrary::selectionsHeadersLabelsTiesRoundTrip()
{
    const Library starter=libraryStore::defaultLibrary();
    Document doc;
    doc.model()->setUserLibrary(starter);
    auto h=testing::sample();
    // Wire w1 links the first two selected board headers. Their fixed
    // pins must not produce phantom loose-terminal requirements.
    h.wires.resize(1);
    const auto cover=std::find_if(starter.catalogParts.begin(),starter.catalogParts.end(),[](const auto &p) {
        return p.value(u"partNumber").toString()==u"NB17592001";
    });
    QVERIFY(cover!=starter.catalogParts.end());
    LayoutAccessory label;
    label.id=u"label-stock"_s; label.kind=AccessoryKind::Label; label.segmentId=u"seg1"_s;
    label.offsetMm=123.456789; label.text=u"ECU A"_s; label.partNumber=u"USER-MARKER"_s;
    label.coverSleevingId=catalogReference(*cover); label.coverLengthMm=42.123456;
    label.notes=u"Keep notes"_s; label.extra[u"labelSizing"]=QJsonObject{{u"labelMm"_s,32.12345},{u"legendText"_s,label.text}};
    LayoutAccessory tie;
    tie.id=u"tie-stock"_s; tie.kind=AccessoryKind::Tie; tie.segmentId=u"seg1"_s; tie.offsetMm=222.123456; tie.notes=u"Keep tie notes"_s;
    h.accessories={label,tie};
    doc.model()->reset(h);
    ConnectorPanel connector(&doc);
    auto *pn=named<QLineEdit>(connector,u"Connector part number"_s);
    auto *status=named<QLabel>(connector,u"Physical connector preview"_s);
    auto *mates=named<QComboBox>(connector,u"Documented mating options"_s);
    QVERIFY(pn && pn->completer() && status && mates);
    const QStringList headers{u"6437288-2"_s,u"2-6437285-6"_s,u"2-6447232-4"_s};
    for (qsizetype i=0;i<headers.size();++i) {
        const QString part=headers[i];
        const QString id=h.connectors[size_t(i)].id;
        connector.setConnector(id);
        const Connector before=*doc.model()->find<Connector>(id);
        const auto *record=documentedConnector(starter,u"TE Connectivity"_s,part);
        QVERIFY(record && record->value(u"type").toString()==u"header");
        auto *items=pn->completer()->model();
        bool offered=false;
        for(int row=0;row<items->rowCount();++row)
            if(items->index(row,0).data(Qt::UserRole).toString()==part)
                offered=items->index(row,0).data().toString().contains(u"Board header"_s);
        QVERIFY(offered);
        auto choose=[&](bool accept) {
            bool warned=false;
            QTimer::singleShot(0,&connector,[&] {
                if(auto *message=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    warned = message->text().contains(u"34 positions documented"_s);
                    if (part == u"6437288-2") {
                        warned = warned && message->text().contains(u"Insert only"_s)
                            && message->text().contains(u"Only schematic positions"_s);
                        for (auto *button : message->buttons())
                            if (button->text() == u"Use drawing labels") warned = false;
                    } else {
                        warned = warned && message->text().contains(u"physical cavity map not yet available"_s);
                    }
                    if (accept && i==0) {
                        if (const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR"); !out.isEmpty())
                            warned=warned && message->grab().save(QDir(out).filePath(u"header-warning-1.9.png"_s));
                    }
                    if(!accept) {message->button(QMessageBox::Cancel)->click(); return;}
                    for(auto *button:message->buttons()) if(button->text()==u"Use schematic positions") {button->click();return;}
                    message->reject();
                }
            });
            if(!chooseHousingField(pn,part))return false;
            return warned;
        };
        const int count=doc.undoStack()->count();
        QVERIFY(choose(false));
        QCOMPARE(*doc.model()->find<Connector>(id),before);
        QCOMPARE(doc.undoStack()->count(),count);
        QVERIFY(choose(true));
        const Connector selected=*doc.model()->find<Connector>(id);
        QCOMPARE(selected.partNumber,part); QCOMPARE(selected.manufacturer,u"TE Connectivity"_s);
        QCOMPARE(selected.pins.size(),size_t(34)); QVERIFY(!selected.factory);
        QCOMPARE(selected.extra.value(u"catalogRef").toString(),catalogReference(*record));
        QCOMPARE(selected.extra.value(u"catalogType").toString(),u"header"_s);
        QVERIFY(selected.extra.value(u"cavityLabelsUnverified").toBool());
        if (part == u"6437288-2") {
            QVERIFY(status->text().contains(u"Insert only"_s));
            QVERIFY(status->text().contains(u"Reference only"_s));
            QVERIFY(status->text().contains(u"href='show-face'"_s));
        } else {
            QVERIFY(status->text().contains(u"exact catalog record found"_s));
            QVERIFY(status->text().contains(u"34 positions documented"_s));
        }
        QVERIFY(mates->findData(u"4-1437290-1"_s)>=0);
        QCOMPARE(doc.model()->harness().connectors.size(),h.connectors.size());
        QCOMPARE(doc.model()->harness().wires,h.wires);
        for(const auto &pin:selected.pins) QVERIFY(pin.terminalPartNumber.isEmpty());
        QCOMPARE(doc.undoStack()->count(),count+1);
        doc.undoStack()->undo(); QCOMPARE(*doc.model()->find<Connector>(id),before);
        doc.undoStack()->redo(); QCOMPARE(*doc.model()->find<Connector>(id),selected);
    }
    AccessoryPanel accessory(&doc);
    const auto chooseStock=[&](const QString &id,const QString &part,bool accept) {
        accessory.setAccessory(id);
        const auto kind=doc.model()->find<LayoutAccessory>(id)->kind;
        auto *button=named<QPushButton>(accessory,kind==AccessoryKind::Label?u"Choose Label Stock from Catalog…"_s:u"Choose Cable Tie from Catalog…"_s);
        if(!button) return false;
        bool offered=false;
        QTimer::singleShot(0,&accessory,[&] {
            auto *modal=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!modal) return;
            auto *parts=named<CatalogPicker>(*modal,u"Accessory catalog stock"_s);
            auto *info=named<QTextBrowser>(*modal,u"Accessory catalog source and stock information"_s);
            if(parts && info) {
                for(const auto *p:catalogAccessoryParts(doc.model()->library(),kind)) {
                    if(p->value(u"partNumber").toString()!=part) continue;
                    auto *search=named<QLineEdit>(*parts,u"Search catalog choices"_s);
                    auto *ok=modal->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
                    search->setText(part);
                    if(!choiceItem(*parts,catalogReference(*p)))continue;
                    offered=selectChoice(*parts,catalogReference(*p))&&ok->isEnabled()&&info->toPlainText().contains(part)&&info->toHtml().contains(u"https://"_s);
                    search->setText(kind==AccessoryKind::Tie?u"Hellermann cable"_s:u"TE 017383"_s);
                    if(kind==AccessoryKind::Tie)offered &= choiceItem(*parts,catalogReference(*p))!=nullptr;
                    search->setText(u"no-such-part"_s);
                    offered &= !ok->isEnabled()&&parts->chosenId().isEmpty();
                    search->setText(part);
                    offered &= !ok->isEnabled()&&selectChoice(*parts,catalogReference(*p))&&ok->isEnabled();
                    if(kind==AccessoryKind::Tie) offered=offered && info->toPlainText().contains(u"Package quantity: 100"_s);
                    if (accept) {
                        if (const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR"); !out.isEmpty()) {
                            QTest::qWait(30);
                            const auto imageName=kind==AccessoryKind::Label ? u"label-stock-1.9.png"_s : u"tie-stock-1.9.png"_s;
                            offered=offered && modal->grab().save(QDir(out).filePath(imageName));
                        }
                    }
                    if(accept && offered) {ok->click(); return;}
                }
            }
            modal->reject();
        });
        button->click();
        return offered;
    };
    QVERIFY(chooseStock(label.id,u"5273550001"_s,false));
    QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),label);
    QVERIFY(chooseStock(label.id,u"5273550001"_s,true));
    const auto first=*doc.model()->find<LayoutAccessory>(label.id);
    auto expectedLabel=label; expectedLabel.partNumber=u"5273550001"_s;
    expectedLabel.extra[u"catalogRef"]=first.extra.value(u"catalogRef");
    QVERIFY(catalogPartByReference(doc.model()->library(),first.extra.value(u"catalogRef").toString()));
    QCOMPARE(first,expectedLabel);
    QVERIFY(chooseStock(label.id,u"0173830001"_s,false)); QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),first);
    QVERIFY(chooseStock(label.id,u"0173830001"_s,true));
    const auto second=*doc.model()->find<LayoutAccessory>(label.id);
    expectedLabel.partNumber=u"0173830001"_s; expectedLabel.extra[u"catalogRef"]=second.extra.value(u"catalogRef");
    QCOMPARE(second,expectedLabel);
    QVERIFY(second.extra.value(u"catalogRef")!=first.extra.value(u"catalogRef"));
    doc.undoStack()->undo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),first);
    doc.undoStack()->redo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),second);
    auto *manual=named<QLineEdit>(accessory,u"Accessory part number"_s);
    QVERIFY(manual); manual->setText(u"CUSTOM-2"_s); emit manual->editingFinished();
    QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->partNumber,u"CUSTOM-2"_s);
    QVERIFY(!doc.model()->find<LayoutAccessory>(label.id)->extra.contains(u"catalogRef"));
    doc.undoStack()->undo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),second);
    QVERIFY(chooseStock(tie.id,u"111-01914"_s,false)); QCOMPARE(*doc.model()->find<LayoutAccessory>(tie.id),tie);
    QVERIFY(chooseStock(tie.id,u"111-01914"_s,true));
    const auto selectedTie=*doc.model()->find<LayoutAccessory>(tie.id);
    const auto *tieRecord=catalogPartByReference(doc.model()->library(),selectedTie.extra.value(u"catalogRef").toString());
    QVERIFY(tieRecord); QCOMPARE(tieRecord->value(u"packageQuantity").toInt(),100);
    auto expectedTie=tie; expectedTie.partNumber=u"111-01914"_s; expectedTie.extra[u"catalogRef"]=selectedTie.extra.value(u"catalogRef");
    QCOMPARE(selectedTie,expectedTie);
    doc.undoStack()->undo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(tie.id),tie);
    doc.undoStack()->redo(); QCOMPARE(*doc.model()->find<LayoutAccessory>(tie.id),selectedTie);
    const auto expectedHarness=doc.model()->harness();
    const auto problems=calc::findProblems(expectedHarness,doc.model()->library());
    QVERIFY(std::any_of(problems.begin(),problems.end(),[](const auto &problem){
        return problem.kind==calc::Problem::Kind::AccessoryReview&&problem.message.contains(u"Cable tie 111-01914"_s);
    }));
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QString error;
    QVERIFY2(doc.saveAs(temp.filePath(u"header-label-tie.tbh"_s),&error),qPrintable(error));
    Document reopened;
    reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(temp.filePath(u"header-label-tie.tbh"_s),&error),qPrintable(error));
    QCOMPARE(reopened.model()->harness().connectors,expectedHarness.connectors);
    QCOMPARE(reopened.model()->harness().accessories,expectedHarness.accessories);
    QCOMPARE(reopened.model()->harness().wires,expectedHarness.wires);
    for(const auto &c:reopened.model()->harness().connectors) {
        const auto *record=catalogConnectorRecord(reopened.model()->library(),c);
        QVERIFY(record && record->value(u"type").toString()==u"header");
    }
    const auto result=bom::buildBom(reopened.model()->harness(),reopened.model()->library());
    const auto has=[&](bom::PartCategory category,const QString &part) {
        return std::any_of(result.parts.begin(),result.parts.end(),[&](const auto &line) {
            return line.category==category && line.partNumber==part && line.quantity==1;
        });
    };
    for(const auto &part:headers) QVERIFY(has(bom::PartCategory::Connector,part));
    QVERIFY(has(bom::PartCategory::Label,u"0173830001"_s)); QVERIFY(has(bom::PartCategory::Tie,u"111-01914"_s));
    QVERIFY(std::none_of(result.parts.begin(),result.parts.end(),[](const auto &line) {return line.category==bom::PartCategory::Terminal;}));
    const auto csv=bom::sectionToCsv(result,bom::CsvSection::Parts,Units::Millimeters);
    QVERIFY(csv.contains(u"Label,0173830001,TE Connectivity"_s));
    QVERIFY(csv.contains(u"Tie / strain relief,111-01914,HellermannTyton"_s));
    for(const auto &part:headers) QVERIFY(csv.contains(part));
    QVERIFY(exportBuildPackage(*reopened.model(),temp.filePath(u"header-label-tie.pdf"_s),PdfExportOptions{},&error)>0);
}


void TestBootLibrary::offlineProductPhotoBatch()
{
    const auto stock = libraryStore::defaultLibrary();
    QTemporaryDir local;
    QVERIFY(local.isValid());
    QUndoStack history;
    QWidget owner;
    owner.show();
    const auto hash = [](const QByteArray &bytes) {
        return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    };
    const auto photo = [&](const QJsonObject &part, int id, const QString &view = u"three-quarter"_s) {
        const auto file = u"fixture-%1.png"_s.arg(id);
        const auto path = local.filePath(file);
        QImage image(44, 26, QImage::Format_RGB32);
        image.fill(QColor::fromHsv(id * 7, 195, 220));
        if (!image.save(path)) return QJsonObject{};
        return QJsonObject{{u"category"_s, part.value(u"category")}, {u"manufacturer"_s, part.value(u"manufacturer")},
            {u"partNumber"_s, part.value(u"partNumber")}, {u"file"_s, file},
            {u"sha256"_s, hash(photoFile::read(path))}, {u"credit"_s, u"Automated fixture"_s},
            {u"permission"_s, u"owned"_s}, {u"scope"_s, u"Test profile only"_s}, {u"view"_s, view}};
    };
    QMap<QString, QJsonObject> categories;
    for (const auto &part : stock.catalogParts) categories.insert(part.value(u"category").toString(), part);
    QCOMPARE(categories.size(), 13);
    const auto dtm = *documentedConnector(stock, u"TE Connectivity"_s, u"DTM04-4P"_s);
    categories[u"connectors"_s] = dtm;
    const auto key = catalogPhotoKey(dtm);
    const auto overridePath = photoFile::root() + u'/' + key + u".png"_s;
    const auto remove = qScopeGuard([&] { QFile::remove(overridePath); });
    QVERIFY(catalogBatchPhotos(key).isEmpty());
    QJsonArray initial;
    int fileId = 1;
    for (const auto &part : categories) initial.append(photo(part, fileId++));
    initial.append(photo(dtm, fileId++, u"wire-entry"_s));
    auto malformed = photo(dtm, fileId++);
    malformed[u"partNumber"] = u"DTM04-4P-NONEXISTENT"_s;
    initial.append(malformed);
    malformed = photo(dtm, fileId++);
    malformed[u"file"] = u"../another-part.png"_s;
    initial.append(malformed);
    malformed = photo(dtm, fileId++);
    malformed[u"sha256"] = QString(64, u'0');
    initial.append(malformed);
    malformed = photo(dtm, fileId++, u"mating"_s);
    QFile broken(local.filePath(malformed.value(u"file").toString()));
    QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(broken.write("invalid", 7), 7);
    broken.close();
    malformed[u"sha256"] = hash("invalid");
    initial.append(malformed);
    malformed = photo(dtm, fileId++, u"mating"_s);
    QFile large(local.filePath(malformed.value(u"file").toString()));
    QVERIFY(large.open(QIODevice::WriteOnly));
    QVERIFY(large.resize(photoFile::maxBytes + 1));
    large.close();
    initial.append(malformed);
    initial.append(initial.at(0));
    const auto manifest = local.filePath(u"catalog-photos.json"_s);
    const auto review = [&](const QJsonArray &rows, const Library &library, int ready, int rejected, bool apply,
                            bool replace = false) {
        QFile file(manifest);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QVERIFY(file.write(QJsonDocument(QJsonObject{{u"version"_s,1},{u"photos"_s,rows}}).toJson()) > 0);
        file.close();
        bool seen = false;
        QTimer::singleShot(0, &owner, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (!seen || !apply) dialog->reject(); });
            auto *table = named<QTableWidget>(*dialog, u"Photo batch decisions"_s);
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            QVERIFY(table && buttons);
            QCOMPARE(table->rowCount(), int(rows.size()));
            int checked = 0, invalid = 0;
            for (int i = 0; i < table->rowCount(); ++i) {
                auto *check = table->item(i,0);
                const auto decision = table->item(i,4)->text();
                if (check->checkState() == Qt::Checked) ++checked;
                if (!check->flags().testFlag(Qt::ItemIsEnabled) && !decision.startsWith(u"Duplicate")) ++invalid;
                if (replace && decision.startsWith(u"Replace")) check->setCheckState(Qt::Checked);
            }
            QCOMPARE(checked, ready);
            QCOMPARE(invalid, rejected);
            seen = true;
            if (apply) QTest::mouseClick(buttons->button(QDialogButtonBox::Apply), Qt::LeftButton);
        });
        reviewCatalogPhotoBatch(manifest, library, &history, &owner, {});
        QVERIFY(seen);
    };
    review(initial, stock, 14, 5, false);
    QVERIFY(catalogBatchPhotos(key).isEmpty());
    const auto personal = photo(dtm, fileId++);
    QVERIFY(photoFile::store(overridePath, photoFile::read(local.filePath(personal.value(u"file").toString()))).isEmpty());
    review(initial, stock, 14, 5, true);
    QCOMPARE(history.count(), 1);
    for (const auto &part : categories) QVERIFY(catalogPhoto(part).local);
    QVERIFY(!catalogPhoto(dtm).batch);
    QCOMPARE(catalogBatchPhotos(key).size(), 2);
    QCOMPARE(catalogBatchPhotos(key).first().view, u"Three-quarter view"_s);
    QVERIFY(QFile::remove(overridePath));
    QVERIFY(catalogPhoto(dtm).batch);
    review(initial, stock, 0, 5, true);
    QCOMPARE(history.count(), 1);
    history.undo();
    QVERIFY(catalogBatchPhotos(key).isEmpty());
    history.redo();
    auto before = catalogPhoto(dtm).image;
    const auto replacement = photo(dtm, fileId++);
    review(QJsonArray{replacement}, stock, 0, 0, true);
    QCOMPARE(catalogPhoto(dtm).image, before);
    review(QJsonArray{replacement}, stock, 0, 0, true, true);
    QVERIFY(catalogPhoto(dtm).image != before);
    const auto other = *documentedConnector(stock, u"TE Connectivity"_s, u"DTM06-4S"_s);
    auto conflicting = replacement;
    conflicting[u"partNumber"] = other.value(u"partNumber");
    review(QJsonArray{conflicting}, stock, 0, 1, true);
    auto ambiguous = stock;
    ambiguous.catalogParts.push_back(dtm);
    review(QJsonArray{replacement}, ambiguous, 0, 1, true);
    removeCatalogBatchPhotos(key, &history, &owner, {});
    QVERIFY(catalogBatchPhotos(key).isEmpty());
    history.undo();
    QCOMPARE(catalogBatchPhotos(key).size(), 2);
    const auto csv = io::catalog::exportCsv(stock);
    QVERIFY(!csv.contains("Automated fixture") && !csv.contains(local.path().toUtf8()));
    while (history.canUndo()) history.undo();
    for (const auto &part : categories) QVERIFY(catalogBatchPhotos(catalogPhotoKey(part)).isEmpty());
}


void TestBootLibrary::catalogSpliceAndAdhesiveRoundTrip()
{
    Document doc;
    doc.model()->setUserLibrary(libraryStore::defaultLibrary());
    Harness harness;
    Splice splice;
    splice.id = u"splice-test"_s;
    splice.label = u"Bench splice"_s;
    harness.splices.push_back(splice);
    doc.model()->reset(harness);
    SplicePanel panel(&doc);
    panel.setSplice(splice.id);
    BomView bomPanel(&doc);
    const auto pick = [](QWidget &parent, const QString &button, const QString &number) {
        auto *control = [&]() -> QPushButton * {
            for (auto *candidate : parent.findChildren<QPushButton *>())
                if (candidate->text() == button) return candidate;
            return nullptr;
        }();
        QVERIFY(control);
        bool selected = false;
        QTimer::singleShot(0, &parent, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (!selected) dialog->reject(); });
            auto *picker = dialog->findChild<CatalogPicker *>();
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            QVERIFY(picker && buttons);
            auto *search = named<QLineEdit>(*picker,u"Search catalog choices"_s);
            QVERIFY(search);
            search->setText(number);
            auto *list = results(*picker);
            QCOMPARE(list->count(), 1);
            QVERIFY(selectChoice(*picker, list->item(0)->data(Qt::UserRole).toString()));
            QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
            selected = true;
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        control->click();
        QVERIFY(selected);
    };
    pick(panel, u"Choose Splice from Catalog…"_s, u"CN1020-000"_s);
    pick(bomPanel, u"Add Catalog Adhesive…"_s, u"583393-000"_s);
    const auto &assigned = doc.model()->harness();
    QCOMPARE(assigned.splices.front().partNumber, u"CN1020-000"_s);
    QCOMPARE(assigned.bomExtras.size(), size_t(1));
    QCOMPARE(assigned.bomExtras.front().partNumber, u"583393-000"_s);
    const auto bom = bom::buildBom(assigned, doc.model()->library());
    QVERIFY(std::any_of(bom.parts.begin(), bom.parts.end(), [](const auto &row) {
        return row.partNumber == u"CN1020-000" && row.quantity == 1;
    }));
    QCOMPARE(bom.extras.front().quantity, 1.0);
    QTemporaryDir directory;
    QString error;
    const auto output = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", directory.path());
    const auto filename = QDir(output).filePath(u"CatalogReview124_Terminations_Test.tbh"_s);
    QVERIFY2(doc.saveAs(filename, &error), qPrintable(error));
    Document reopened;
    reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(filename, &error), qPrintable(error));
    const auto &saved = reopened.model()->harness();
    QCOMPARE(saved.splices, assigned.splices);
    QCOMPARE(saved.bomExtras, assigned.bomExtras);
    for (const auto &id : {saved.splices.front().extra.value(u"catalogRef").toString(),
                          saved.bomExtras.front().extra.value(u"catalogRef").toString()}) {
        QVERIFY(!id.isEmpty());
        QVERIFY(catalogPartByReference(reopened.model()->library(), id));
    }
}


void TestBootLibrary::expandableCatalogProductPictures()
{
    const auto library = libraryStore::defaultLibrary();
    int illustrated = 0;
    QSet<QString> clampAssets;
    QList<QImage> clamps;
    for (const auto &part : library.catalogParts) {
        const auto picture = catalogProductPicture(part);
        if (picture.image.isNull()) continue;
        ++illustrated;
        QVERIFY(io::catalog::isWebUrl(picture.referenceUrl));
        QVERIFY(!picture.referenceLocator.isEmpty());
        QCOMPARE(picture.image.size(), QSize(880,460));
        if (part.value(u"type") == u"clamp"_s) {
            clampAssets.insert(picture.assetKey);
            for (const auto &other : clamps) QVERIFY(other != picture.image);
            clamps.push_back(picture.image);
        }
    }
    QCOMPARE(illustrated, 137);
    QCOMPARE(clampAssets.size(), 3);
    Theme theme;
    const auto originalTheme = theme.mode();
    const auto resetTheme = qScopeGuard([&] { theme.setMode(originalTheme); });
    LibraryDialog dialog(library);
    dialog.resize(1130, 720);
    dialog.show();
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
    auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
    QVERIFY(table && search && details);
    const auto select = [&](const QString &pn) {
        search->setText(pn);
        for (int i=0; i<table->rowCount(); ++i) {
            if (table->item(i,2)->text() != pn) continue;
            table->selectRow(i);
            return true;
        }
        return false;
    };
    const auto checkDialog = [&](const QString &pn) {
        QVERIFY(select(pn));
        const auto technical = details->document()->find(u"View technical reference illustration"_s);
        QVERIFY(technical.isNull());
        QVERIFY(details->document()->find(u"Enlarge verified pinout"_s).isNull());
        const auto record = std::find_if(library.catalogParts.begin(), library.catalogParts.end(), [&](const auto &part) {
            return part.value(u"partNumber").toString() == pn;
        });
        QVERIFY(record != library.catalogParts.end());
        bool inspected = false;
        QTimer driver;
        connect(&driver, &QTimer::timeout, &dialog, [&] {
            auto *preview = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!preview || preview == &dialog) return;
            driver.stop();
            const auto close = qScopeGuard([&] { preview->reject(); });
            QVERIFY(preview->windowTitle().contains(pn));
            auto *image = named<QWidget>(*preview, u"Product picture"_s);
            QVERIFY(image);
            preview->resize(410, 350);
            QTest::qWait(30);
            const int narrow = image->width();
            preview->resize(740, 480);
            QTest::qWait(30);
            QVERIFY(image->width() > narrow);
            QCOMPARE(image->grab().toImage().pixelColor(image->width()/2, image->height()/2).isValid(), true);
            inspected = true;
        });
        driver.start(10);
        showCatalogProductPicture(*record, &dialog);
        driver.stop();
        QVERIFY(inspected);
        QCOMPARE(table->item(table->selectedItems().front()->row(),2)->text(), pn);
    };
    theme.setMode(Theme::Mode::Light);
    checkDialog(u"151-01493"_s);
    theme.setMode(Theme::Mode::Dark);
    checkDialog(u"151-01493"_s);
    checkDialog(u"JS-12-00"_s);
    QVERIFY(select(u"DTM04-4P"_s));
    QVERIFY(!details->document()->find(u"Enlarge verified pinout"_s).isNull());
    QVERIFY(!details->toPlainText().contains(u"Jiffy Splice"));
    search->setText(u"no-exact-record-matches"_s);
    QCOMPARE(table->rowCount(), 0);
    QVERIFY(details->document()->find(u"View technical reference illustration"_s).isNull());
    QCOMPARE(dialog.library(), library);
}


void TestBootLibrary::localProductPhotosRemainDormant()
{
    const auto library = libraryStore::defaultLibrary();
    const auto *housing = documentedConnector(library, u"TE Connectivity"_s, u"DTM04-4P"_s);
    QVERIFY(housing);
    const auto name = QCoreApplication::applicationName();
    QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QDir photoStore(photoFile::root());
    QVERIFY(QDir().mkpath(photoStore.path()));
    const auto path = photoStore.filePath(catalogPhotoKey(*housing) + u".png"_s);
    const auto restore = qScopeGuard([&] {
        QFile::remove(path);
        QCoreApplication::setApplicationName(name);
    });
    QImage original(200, 100, QImage::Format_RGB32);
    original.fill(Qt::red);
    QVERIFY(original.save(path));
    QFile stored(path);
    QVERIFY(stored.open(QIODevice::ReadOnly));
    const auto bytes = stored.readAll();
    stored.close();
    QCOMPARE(catalogPhoto(*housing).image.pixelColor(20, 20), QColor(Qt::red));

    LibraryDialog dialog(library);
    dialog.show();
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
    auto *pinout = named<QPushButton>(*page, u"Enlarge verified pinout"_s);
    auto *status = named<QLabel>(*page, u"Pinout status"_s);
    QVERIFY(table && search && pinout && status);
    const auto select = [&](const QString &number) {
        search->setText(number);
        int row = 0;
        while (row < table->rowCount() && table->item(row, 2)->text() != number) ++row;
        QVERIFY(row < table->rowCount());
        table->selectRow(row);
        QVERIFY(!page->findChild<CatalogPhotoPane *>());
    };
    select(u"DTM04-4P"_s);
    QVERIFY(!pinout->isHidden());
    select(u"HDP26-24-91SN-P064"_s);
    QVERIFY(!pinout->isHidden());
    QCOMPARE(pinout->accessibleName(), u"Enlarge insert reference"_s);
    QVERIFY(status->text().contains(u"Insert only") && status->text().contains(u"unverified"));
    select(u"151-01493"_s);
    QVERIFY(status->parentWidget()->isHidden());
    search->setText(u"no-exact-record-matches"_s);
    QCOMPARE(table->rowCount(), 0);
    QVERIFY(status->text().isEmpty());
    QCOMPARE(dialog.library(), library);

    Harness harness;
    harness.info.name = u"CatalogReview1.30 connector references"_s;
    auto connector = testing::connector(u"dtm-reference-sample"_s, 4);
    connector.label = u"C101"_s;
    connector.manufacturer = housing->value(u"manufacturer").toString();
    connector.partNumber = housing->value(u"partNumber").toString();
    connector.extra[u"catalogRef"] = catalogReference(*housing);
    harness.connectors.push_back(connector);
    Document doc;
    doc.model()->setUserLibrary(library);
    doc.model()->reset(harness);
    QTemporaryDir inputs;
    QVERIFY(inputs.isValid());
    QString error;
    const auto output = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", inputs.path());
    const auto project = QDir(output).filePath(u"CatalogReview130_Connector_References.tbh"_s);
    QVERIFY2(doc.saveAs(project, &error), qPrintable(error));
    Document reopened;
    reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(project, &error), qPrintable(error));
    bool enlarged = false, returned = false;
    QTimer::singleShot(0, &dialog, [&] {
        auto *viewer = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        QVERIFY(viewer);
        const auto close = qScopeGuard([&] { viewer->reject(); });
        QVERIFY(!viewer->findChild<CatalogPhotoPane *>());
        auto *face = viewer->findChild<QGraphicsView *>();
        auto *largerFace = named<QPushButton>(*viewer, u"Enlarge pinout…"_s);
        QVERIFY(face && largerFace);
        QTimer::singleShot(0, viewer, [&] {
            if (auto *full = qobject_cast<QDialog *>(QApplication::activeModalWidget()); full && full != viewer) {
                enlarged = full->findChild<QGraphicsView *>() == face;
                full->reject();
            }
        });
        largerFace->click();
        returned = viewer->findChild<QGraphicsView *>() == face;
    });
    showConnectorPreview(&reopened, connector.id, nullptr);
    QVERIFY(enlarged && returned);
    QCOMPARE(reopened.model()->harness().connectors, harness.connectors);
    QVERIFY(stored.open(QIODevice::ReadOnly));
    QCOMPARE(stored.readAll(), bytes);
}


void TestBootLibrary::importFilterRemoveAndUndo()
{
    BootPart straight = testBoot();
    BootPart tee = straight;
    tee.kind = BootKind::TBreakout;
    tee.partNumber = u"TEST-2"_s;
    tee.family = u"Series B"_s;
    tee.datasheets = {u"Test drawing"_s};
    tee.verified = true;
    tee.openings.push_back({u"C"_s, {}, {}, {}});

    Library initial;
    initial.bootParts = {straight};
    LibraryDialog dialog(initial);
    auto *page = dialog.findChild<BootPartsPage *>();
    auto *tabs = dialog.findChild<QTabWidget *>();
    QVERIFY(page);
    QVERIFY(tabs);
    auto *group = qobject_cast<QTabWidget *>(page->parentWidget()->parentWidget());
    QVERIFY(group);
    QCOMPARE(tabs->tabText(tabs->indexOf(group)), u"Boots & Backshells"_s);
    tabs->setCurrentWidget(group);
    group->setCurrentWidget(page);
    QString summary;
    const QByteArray malformed = io::writeBootPartsCsv({tee}) + "boot,BROKEN,\"unclosed\r\n";
    QVERIFY(!dialog.importPartsCsv(malformed, &summary));
    QVERIFY(summary.contains(u"unclosed quoted field"_s));
    QVERIFY(page->parts() == initial.bootParts);
    QVERIFY2(dialog.importPartsCsv(io::writeBootPartsCsv({tee}), &summary), qPrintable(summary));

    auto *table = named<QTableWidget>(*page, u"Boot catalog"_s);
    auto *search = named<QLineEdit>(*page, u"Search boots"_s);
    auto *kind = named<QComboBox>(*page, u"Filter boots by kind"_s);
    auto *status = named<QComboBox>(*page, u"Filter boots by verification"_s);
    auto *undo = named<QPushButton>(*page, u"Undo boot catalog edit"_s);
    QVERIFY(table && search && kind && status && undo);
    QCOMPARE(table->rowCount(), 2);
    search->setText(u"series b"_s);
    QCOMPARE(table->rowCount(), 1);
    kind->setCurrentIndex(kind->findData(int(BootKind::Straight)));
    QCOMPARE(table->rowCount(), 0);
    kind->setCurrentIndex(kind->findData(-1));
    search->clear();
    status->setCurrentIndex(status->findData(1));
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->item(0, 1)->text(), tee.partNumber);
    table->selectRow(0);
    QPushButton *remove = nullptr;
    for (QPushButton *button : page->findChildren<QPushButton *>()) {
        if (button->text() == u"Remove Boot"_s)
            remove = button;
    }
    QVERIFY(remove && remove->isEnabled());
    remove->click();
    QCOMPARE(table->rowCount(), 0);
    undo->click();
    QCOMPARE(table->rowCount(), 1);

    dialog.accept();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QVERIFY(dialog.library().bootParts == (std::vector<BootPart>{straight, tee}));
    QCOMPARE(initial.bootParts.size(), size_t(1));
}


void TestBootLibrary::editBootClearsVerification()
{
    BootPart part = testBoot();
    part.datasheets = {u"Test drawing"_s};
    part.verified = true;
    BootPartsPage page({part});
    auto *table = named<QTableWidget>(page, u"Boot catalog"_s);
    QVERIFY(table);
    table->selectRow(0);
    QPushButton *edit = nullptr;
    for (auto *button : page.findChildren<QPushButton *>()) {
        if (button->text() == u"Edit Boot"_s)
            edit = button;
    }
    QVERIFY(edit && edit->isEnabled());
    QTimer::singleShot(0, &page, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        for (auto *field : dialog->findChildren<QLineEdit *>()) {
            if (field->text() == part.family) {
                field->selectAll();
                QTest::keyClicks(field, "Edited family");
                if (auto *buttons = dialog->findChild<QDialogButtonBox *>())
                    buttons->button(QDialogButtonBox::Ok)->click();
                break;
            }
        }
        if (dialog->isVisible())
            dialog->reject();
    });
    edit->click();
    QCOMPARE(page.parts().size(), size_t(1));
    QCOMPARE(page.parts().front().family, u"Edited family"_s);
    QVERIFY(!page.parts().front().verified);
}
