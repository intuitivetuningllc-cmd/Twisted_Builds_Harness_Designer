// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"

void TestBootLibrary::sleevingFirstPlanningAndOptionalConstruction()
{
    // Preserve the accepted 1.18 two-record catalog fixture; the 1.20
    // full size range is exercised independently below.
    auto library=libraryStore::defaultLibrary();
    std::erase_if(library.catalogParts, [](const auto &r) {
        return r.value(u"family").toString()==u"RAYCHEM DR-25"
            && r.value(u"partNumber").toString()!=u"5039274019"
            && r.value(u"partNumber").toString()!=u"5039264026";
    });
    addCatalogSelectorParts(library);
    const auto ref=[&](QStringView pn){for(const auto &r:library.catalogParts)if(r.value(u"partNumber").toString()==pn)return catalogReference(r);return QString();};
    const auto quarter=ref(u"5039274019"),larger=ref(u"5039264026"),nomex=ref(u"170-03159");
    Library prior;for(const auto &path:libraryStore::bundledCatalogPaths()){
        const auto file = io::readResource(path); QVERIFY(file.has_value());auto preview=io::catalog::previewPack(*file,prior);QVERIFY(preview.error.isEmpty());prior=io::catalog::apply(prior,preview);
    }
    const auto update = io::readResource(libraryStore::bundledDr25Path()); QVERIFY(update.has_value());const auto preview=io::catalog::previewPack(*update,prior);
    QVERIFY(preview.error.isEmpty());QCOMPARE(preview.rows.size(),size_t(2));QList<int> replace;
    for(const auto &row:preview.rows)if(row.change==io::catalog::Change::Conflict)replace.append(row.line);
    QCOMPARE(replace.size(),1);const auto added=io::catalog::apply(prior,preview);const auto updated=io::catalog::apply(prior,preview,replace);
    QCOMPARE(added.catalogParts.size(),prior.catalogParts.size()+1);QCOMPARE(updated.catalogParts.size(),added.catalogParts.size());
    QCOMPARE(catalogPartByReference(added,quarter)->value(u"expandedMm").toDouble(),6.4);
    QCOMPARE(catalogPartByReference(updated,quarter)->value(u"expandedMm").toDouble(),6.35);

    QVERIFY(library.sleeving(quarter)&&library.sleeving(larger)&&library.sleeving(nomex));
    QCOMPARE(calc::checkSleeving(*library.sleeving(quarter),6.35,10),calc::SleevingFit::TooSmall);
    const auto dr=calc::recommendSleeving(library,library.sleeving(larger)->family,6.35,10);QVERIFY(dr.sleeving);QCOMPARE(dr.sleeving->id,larger);
    QVERIFY(calc::recommendSleeving(library,library.sleeving(nomex)->family,6.35,10).sleeving);
    Document doc;library.wireTypes.push_back(WireType{u"fixture-od"_s,u"Synthetic exact 0.250 inch"_s,{{Gauge{18,GaugeSystem::Awg},6.35}},false,{}});
    doc.model()->setUserLibrary(library);
    Harness h;h.info.units=Units::Inches;h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
    auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
    h.connectors={a,b};h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
    h.layoutSegments={testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200)};
    auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});wire.wireTypeId=u"fixture-od"_s;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
    doc.model()->reset(h);
    auto branch=h.layoutSegments.front();
    auto stack=calc::evaluateProtection(branch,library,{6.35,1,{}},10,true);
    QCOMPARE(calc::sleeveRecommendationIssue(stack,40,60),u"Add sleeving first."_s);
    SegmentPanel panel(&doc);panel.setSegment(branch.id);panel.show();
    auto *addLabel=named<QPushButton>(panel,u"Add Label"_s);QVERIFY(addLabel);
    const auto checkLabelRecommendation=[&](const QString &expectedReason,bool candidate){
        bool passed=false;
        QTimer::singleShot(0,&panel,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *text=named<LabelTextEdit>(*d,u"Label text"_s);auto *rec=named<QLabel>(*d,u"Recommended label"_s);
            auto *browse=named<QPushButton>(*d,u"Browse label stock catalog"_s);auto *stock=named<QComboBox>(*d,u"Label Type"_s);
            if(!text||!rec||!browse||!stock){d->reject();return;}
            text->setPlainText(u"FAN"_s);
            QString id;for(int i=0;i<stock->count();++i)if(stock->itemText(i).contains(u"(Recommended)"_s))id=stock->itemData(i).toString();
            bool shown=candidate?!id.isEmpty()&&rec->text().contains(u"estimated"_s):id.isEmpty()&&rec->text().contains(expectedReason);
            bool chooser=false;
            QTimer::singleShot(0,d,[&]{
                auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                auto *picker=named<CatalogPicker>(*pd,u"Label stock choices"_s);
                bool same=false,reason=false;if(picker){auto *list=results(*picker);int badges=0;
                    for(int i=0;list&&i<list->count();++i)if(list->item(i)->text().contains(u"(Recommended)"_s)){++badges;same=list->item(i)->data(Qt::UserRole).toString()==id;}
                    for(auto *label:pd->findChildren<QLabel *>())if(label->text().contains(expectedReason))reason=true;
                    chooser=candidate?badges==1&&same:badges==0&&reason;
                }pd->reject();
            });browse->click();passed=shown&&chooser&&stock->currentData().toString()==u"@none";d->reject();
        });addLabel->click();return passed;
    };
    QVERIFY(checkLabelRecommendation(u"Add sleeving first."_s,false));
    auto *family=named<QComboBox>(panel,u"Sleeving type"_s);
    QVERIFY(family);family->setCurrentIndex(family->findData(calc::sleevingFamilyName(*library.sleeving(larger))));emit family->activated(family->currentIndex());
    QPushButton *use=nullptr;for(auto *button:panel.findChildren<QPushButton *>())if(button->text()==u"Use Recommended Size")use=button;
    QVERIFY(use&&use->isEnabled());QVERIFY(doc.model()->find<LayoutSegment>(branch.id)->sleevingId.isEmpty());use->click();
    QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,larger);
    branch=*doc.model()->find<LayoutSegment>(branch.id);
    QVERIFY(checkLabelRecommendation({},true));
    const auto reminders=[&]{
        int n=0;for(const auto &p:calc::findProblems(doc.model()->harness(),doc.model()->library()))
            if(p.kind==calc::Problem::Kind::OptionalTapeReview||p.kind==calc::Problem::Kind::OptionalLacingReview)++n;
        return n;
    };
    QCOMPARE(reminders(),0);doc.undoStack()->undo();QCOMPARE(reminders(),0);doc.undoStack()->redo();QCOMPARE(reminders(),0);
    stack=calc::evaluateProtection(branch,library,{6.35,1,{}},10,true);
    auto od=calc::localProtectionDiameter(stack,40,60);QVERIFY(od.estimated&&od.maximumMm&&*od.maximumMm>6.35);
    QCOMPARE(stack.primaryMaximumUnderlayMm,std::optional(6.35));
    QPushButton *manage=nullptr;for(auto *btn:panel.findChildren<QPushButton *>())if(btn->text().startsWith(u"Manage Layers"_s))manage=btn;
    QVERIFY(manage);
    QTimer::singleShot(0,&panel,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        for(auto *check:d->findChildren<QCheckBox *>())if(check->text().contains(u"not required for this branch"_s))check->setChecked(true);
        d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    });manage->click();
    const auto reviewed=*doc.model()->find<LayoutSegment>(branch.id);QCOMPARE(reminders(),0);
    doc.undoStack()->undo();QCOMPARE(reminders(),0);doc.undoStack()->redo();QCOMPARE(reminders(),0);
    QTemporaryDir temp;QString err;auto path=temp.filePath(u"construction.tbh"_s);QVERIFY(doc.saveAs(path,&err));Document reopened;QVERIFY(reopened.open(path,&err));
    QCOMPARE(*reopened.model()->find<LayoutSegment>(branch.id),reviewed);
    family->setCurrentIndex(family->findData(calc::sleevingFamilyName(*library.sleeving(nomex))));emit family->activated(family->currentIndex());QVERIFY(use->isEnabled());use->click();
    QCOMPARE(reminders(),0);doc.undoStack()->undo();QCOMPARE(reminders(),0);
    // Actual installed-lacing dialog path, not a tie or a spool.
    QTimer::singleShot(0,&panel,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        QPushButton *add=nullptr;for(auto *btn:d->findChildren<QPushButton *>())if(btn->text()==u"Add Installed Lacing")add=btn;
        if(!add){d->reject();return;}
        QTimer::singleShot(0,d,[&]{
            auto *ld=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!ld)return;
            named<QLineEdit>(*ld,u"Installed lacing material"_s)->setText(u"Fixture installed lace"_s);
            named<QLineEdit>(*ld,u"Lacing peak diametrical build"_s)->setText(u"0.02"_s);
            named<QLineEdit>(*ld,u"Lacing build basis"_s)->setText(u"Synthetic test allowance"_s);
            ld->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });add->click();d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    });manage->click();
    const auto actualLace=*doc.model()->find<LayoutSegment>(branch.id);
    QCOMPARE(actualLace.protectionLayers.size(),size_t(1));QVERIFY(calc::isInstalledLacing(actualLace.protectionLayers.front()));
    int laceGuidanceRows=0;
    for(const auto &problem:calc::findProblems(doc.model()->harness(),doc.model()->library())){
        if(problem.layerId!=actualLace.protectionLayers.front().id)continue;
        ++laceGuidanceRows;
        QVERIFY(!problem.message.contains(u"Installed lacing peak build estimate."_s));
    }
    QCOMPARE(laceGuidanceRows,0);
    auto laceStack=calc::evaluateProtection(actualLace,library,{6.35,1,{}},10,true);
    QVERIFY(calc::localProtectionDiameter(laceStack,40,60).maximumMm>od.maximumMm);
    doc.undoStack()->undo();QVERIFY(doc.model()->find<LayoutSegment>(branch.id)->protectionLayers.empty());
    doc.undoStack()->redo();QVERIFY(calc::isInstalledLacing(doc.model()->find<LayoutSegment>(branch.id)->protectionLayers.front()));
    doc.undoStack()->undo();
    // Real bundled tesa tape with source thickness; synthetic local lace build.
    const auto tape=ref(u"51036-00060-02");
    ProtectionLayer layer;layer.id=u"tape"_s;layer.sleevingId=tape;layer.tapeOverlapPercent=0;
    auto withTape=branch;withTape.protectionLayers={layer};
    auto outer=calc::evaluateProtection(withTape,library,{6.35,1,{}},10,true);
    QCOMPARE(outer.primaryMaximumUnderlayMm,stack.primaryMaximumUnderlayMm);
    QVERIFY(calc::localProtectionDiameter(outer,40,60).maximumMm>od.maximumMm);
    withTape.protectionLayers.front().extra[u"belowPrimarySleeve"]=true;
    auto inner=calc::evaluateProtection(withTape,library,{6.35,1,{}},10,true);
    QVERIFY(inner.primaryMaximumUnderlayMm>stack.primaryMaximumUnderlayMm);
    ProtectionLayer lace;lace.id=u"lace"_s;lace.extra[u"installedLacingMaterial"]=u"Fixture lace"_s;lace.extra[u"installedLacingPeakBuildMm"]=0.4;lace.extra[u"installedLacingBuildBasis"]=u"Synthetic test"_s;
    withTape.protectionLayers.push_back(lace);
    auto laced=calc::evaluateProtection(withTape,library,{6.35,1,{}},10,true);
    QVERIFY(calc::localProtectionDiameter(laced,40,60).maximumMm>calc::localProtectionDiameter(inner,40,60).maximumMm);
    QCOMPARE(calc::localProtectionDiameter(laced,40,60).minimumMm,calc::localProtectionDiameter(inner,40,60).minimumMm);
    QJsonObject info{{u"constructionBasis"_s,stack.constructionBasis}};QVERIFY(calc::constructionMeasurementsCurrent(info,stack));QVERIFY(!calc::constructionMeasurementsCurrent(info,laced));
}


void TestBootLibrary::fractionalTapeUnderlayRecommendation()
{
    // The only synthetic input is the exact circular 4 mm routed
    // conductor OD. Tape and both DR-25 identities are actual bundled data.
    auto library=libraryStore::defaultLibrary();addCatalogSelectorParts(library);
    const auto ref=[&](QStringView pn){for(const auto &r:library.catalogParts)if(r.value(u"partNumber").toString()==pn)return catalogReference(r);return QString();};
    const QString tapeId=ref(u"51036-00060-02"),quarterId=ref(u"5039274019"),largerId=ref(u"5039264026");
    const auto *tape=calc::tapeRecord(library,tapeId);
    const auto *quarter=library.sleeving(quarterId),*larger=library.sleeving(largerId);
    QVERIFY(tape&&quarter&&larger);
    QCOMPARE(tape->value(u"tapeThicknessMm").toDouble(),0.26);
    QCOMPARE(quarter->innerDiameterMm,6.35);QCOMPARE(quarter->recoveredDiameterMm,std::optional(3.18));
    QCOMPARE(larger->innerDiameterMm,9.52);QCOMPARE(larger->recoveredDiameterMm,std::optional(4.75));
    QCOMPARE(quarter->family,larger->family);

    library.wireTypes.push_back(WireType{u"fractional-fixture-od"_s,u"Synthetic exact 4 mm"_s,
        {{Gauge{18,GaugeSystem::Awg},4.0}},false,{}});
    Document doc;doc.model()->setUserLibrary(library);
    Harness h;h.info.units=Units::Inches;h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
    const auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
    h.connectors={a,b};h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
    auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200);
    branch.sleevingId=largerId; // existing manual selection must not silently change
    ProtectionLayer wrap;wrap.id=u"wrap"_s;wrap.sleevingId=tapeId;wrap.tapeOverlapPercent=20;
    wrap.extra[u"belowPrimarySleeve"]=true;wrap.sizing=ProtectionSizing::Manual;
    branch.protectionLayers={wrap};h.layoutSegments={branch};
    auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});
    wire.wireTypeId=u"fractional-fixture-od"_s;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
    doc.model()->reset(h);
    const auto &effective=doc.model()->library();
    const auto usage=calc::wiresBySegment(doc.model()->harness(),calc::LayoutGraph(doc.model()->harness()));
    const auto bundle=calc::bundleDiameter(doc.model()->harness(),effective,usage.value(branch.id));
    QCOMPARE(bundle.diameterMm,4.0);QVERIFY(bundle.estimatedWireIds.empty());
    const auto near=[](std::optional<double> value,double expected){return value&&std::abs(*value-expected)<1e-9;};
    auto stack=calc::evaluateProtection(branch,effective,bundle,10,true);
    QVERIFY(near(stack.primaryMinimumUnderlayMm,4.52));
    QVERIFY(near(stack.primaryMaximumUnderlayMm,5.04));
    QCOMPARE(stack.primaryFit,calc::SleevingFit::ShrinkTooLoose);
    QCOMPARE(calc::sleeveRecommendationIssue(stack,40,60),u"Assigned sleeve is outside its usable range."_s);
    const auto rec=calc::recommendSleeving(effective,quarter->family,*stack.primaryMaximumUnderlayMm,10,stack.primaryMinimumUnderlayMm);
    QVERIFY(rec.sleeving);QCOMPARE(rec.sleeving->id,quarterId);
    QVERIFY(std::abs(rec.requiredInnerDiameterMm-5.544)<1e-9);
    QCOMPARE(calc::checkSleeving(*larger,5.04,10),calc::SleevingFit::Fits);
    QCOMPARE(calc::checkSleeving(*larger,4.52,10),calc::SleevingFit::ShrinkTooLoose);
    // Both nominal endpoints, not a duplicated peak, are required in
    // the older quantity/global geometry path as well (zero anchors).
    const auto global=calc::evaluateProtection(branch,effective,bundle,10);
    QVERIFY(near(global.primaryMinimumUnderlayMm,4.52)&&near(global.primaryMaximumUnderlayMm,5.04));

    SegmentPanel panel(&doc);panel.setSegment(branch.id);panel.show();
    auto *caption=named<QLabel>(panel,u"Sleeving recommendation"_s);
    auto *fit=named<QLabel>(panel,u"Assigned sleeve fit"_s);
    auto *size=named<QComboBox>(panel,u"Sleeving size"_s);
    QPushButton *use=nullptr;for(auto *b:panel.findChildren<QPushButton *>())if(b->text()==u"Use Recommended Size")use=b;
    QVERIFY(caption&&fit&&size&&use);
    QVERIFY2(caption->text().contains(u"5039274019"_s)&&!caption->text().contains(u"5039264026"_s),qPrintable(caption->text()));
    QVERIFY(caption->text().contains(formatLength(4.52,Units::Inches))&&caption->text().contains(formatLength(5.04,Units::Inches)));
    QVERIFY(caption->text().contains(formatLength(5.544,Units::Inches)));
    QVERIFY(fit->text().contains(u"Assigned recovered diameter is too large for modeled underlay."_s));
    QCOMPARE(size->currentData().toString(),largerId);
    QVERIFY(use->isEnabled());QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,largerId);
    use->click();
    QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,quarterId);
    QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->protectionLayers.front(),wrap);
    QCOMPARE(size->currentData().toString(),quarterId);
    QVERIFY(caption->text().contains(u"Recommended size already assigned."_s));
    doc.undoStack()->undo();QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,largerId);
    doc.undoStack()->redo();QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,quarterId);

    // The accepted quarter-inch tube carries both corrected endpoints
    // into the existing annular planning model, and thus label perimeter
    // and clear-cover end contact use the low, not the pass-over high.
    const auto accepted=*doc.model()->find<LayoutSegment>(branch.id);
    stack=calc::evaluateProtection(accepted,effective,bundle,10,true);
    QCOMPARE(stack.primaryFit,calc::SleevingFit::Fits);
    const auto nominal=[](double d){return std::sqrt(d*d+4*0.89*(3.18+0.89));};
    const auto od=calc::localProtectionDiameter(stack,40,60);
    QVERIFY(od.estimated&&near(od.minimumMm,nominal(4.52))&&near(od.maximumMm,nominal(5.04)));
    LayoutAccessory label;label.offsetMm=50;
    QJsonObject info{{u"constructionBasis"_s,stack.constructionBasis},{u"radialBuildMm"_s,0.2},
        {u"installationPath"_s,u"local-only"_s}};
    label.extra[u"labelSizing"]=info;
    const auto geometry=calc::labelGeometry(label,stack,10,20);
    QVERIFY(geometry.perimeterEstimated&&near(geometry.usablePerimeterMm,std::numbers::pi*nominal(4.52)));
    QVERIFY(near(geometry.endAContactMm,nominal(4.52))&&near(geometry.endBContactMm,nominal(4.52)));
    QVERIFY(near(geometry.installationMaximumMm,nominal(5.04)+0.4));

    // Replacing a tape overlap changes the saved construction basis.
    // No completed measurement is silently reused.
    auto changed=accepted;changed.protectionLayers.front().tapeOverlapPercent=50;
    const auto changedStack=calc::evaluateProtection(changed,effective,bundle,10,true);
    QVERIFY(!calc::constructionMeasurementsCurrent(info,changedStack));
    // Lock retains the intentionally selected, now-unsupported larger
    // identity, while displaying the proposal and disabling acceptance.
    changed=branch;changed.protectionLocked=true;
    doc.undoStack()->push(new UpdateEntityCommand<LayoutSegment>(doc.model(),changed,u"Fixture lock"_s));
    QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,largerId);
    QVERIFY(!use->isEnabled());
    QVERIFY(caption->text().contains(u"5039274019"_s)&&caption->text().contains(u"Assignment locked."_s));
    doc.undoStack()->undo();QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->sleevingId,quarterId);
}



void TestBootLibrary::dr25NominalCatalogRows()
{
    // The 1.20 records already contain the designation; no new pack or
    // migration is required. Exercise a persisted, fully installed library.
    const auto original = libraryStore::defaultLibrary();
    QString error;
    QVERIFY2(libraryStore::saveUserLibrary(original, &error), qPrintable(error));
    const auto loaded = libraryStore::loadUserLibrary(&error);
    QCOMPARE(loaded, original);
    LibraryDialog dialog(loaded);
    auto *page = dialog.findChild<CatalogPage *>();
    QVERIFY(page);
    auto *search = named<QLineEdit>(*page, u"Search parts and sources"_s);
    auto *table = named<QTableWidget>(*page, u"Catalog results"_s);
    auto *details = named<QTextBrowser>(*page, u"Catalog part details"_s);
    auto *tabs = dialog.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
    QVERIFY(search && table && details && tabs);
    const QMap<QString, QString> expected{
        {u"5039324007"_s,u"1/8"_s}, {u"5039294018"_s,u"3/16"_s},
        {u"5039274019"_s,u"1/4"_s}, {u"5039264026"_s,u"3/8"_s},
        {u"5039304024"_s,u"1/2"_s}, {u"5039254029"_s,u"3/4"_s},
        {u"5039244037"_s,u"1"_s}, {u"5039234011"_s,u"1-1/2"_s},
        {u"5039314011"_s,u"2"_s}, {u"5039364006"_s,u"3"_s},
        {u"4017984001"_s,u"4"_s}};
    int heatTab = -1, catalogTab = -1;
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i) == u"Heat Shrink") heatTab = i;
        if (tabs->widget(i)->property("categoryId").toString() == u"catalog") catalogTab = i;
    }
    QVERIFY(heatTab >= 0 && catalogTab >= 0);
    for (int tab : {catalogTab, heatTab}) {
        tabs->setCurrentIndex(tab);
        search->setText(u"DR-25"_s);
        QCOMPARE(table->rowCount(), 11);
        auto remaining = expected;
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto pn = table->item(row, 2)->text();
            QVERIFY(remaining.contains(pn));
            QCOMPARE(table->item(row, 3)->text(),
                     remaining.take(pn) + u" in - DR-25"_s);
        }
        QVERIFY(remaining.isEmpty());
        // Every exact part number still finds the same record.
        for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
            search->setText(it.key());
            QCOMPARE(table->rowCount(), 1);
            QCOMPARE(table->item(0, 2)->text(), it.key());
            QCOMPARE(table->item(0, 3)->text(), it.value() + u" in - DR-25"_s);
            table->selectRow(0);
            QVERIFY(details->toPlainText().contains(it.key()));
        }
    }
    search->setText(u"5039294018"_s);
    table->selectRow(0);
    QVERIFY(details->toPlainText().contains(u"DR-25-3/16-0-SP"_s));
    QCOMPARE(dialog.library(), original);
    QCOMPARE(libraryStore::loadUserLibrary(&error), original);
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}


void TestBootLibrary::dr25ExpandedReviewAndLegacy()
{
    auto raw=libraryStore::defaultLibrary();
    QSet<QString> expected{u"5039324007"_s,u"5039294018"_s,u"5039274019"_s,u"5039264026"_s,
        u"5039304024"_s,u"5039254029"_s,u"5039244037"_s,u"5039234011"_s,u"5039314011"_s,u"5039364006"_s,u"4017984001"_s};
    for(const auto &r:raw.catalogParts)if(r.value(u"family").toString()==u"RAYCHEM DR-25"){
        QVERIFY(expected.remove(r.value(u"partNumber").toString()));
        QVERIFY(r.value(u"expandedMm").toDouble()>r.value(u"recoveredMm").toDouble());
        QVERIFY(r.value(u"wallMm").toDouble()>0);
        QCOMPARE(r.value(u"verification").toString(),u"source-backed"_s);
    }
    QVERIFY(expected.isEmpty());
    struct Datum { const char *pn; double expanded, recovered, wall; };
    for(const auto &d:std::initializer_list<Datum>{
        {"5039324007",3.18,1.57,.76},{"5039294018",4.75,2.39,.83},
        {"5039274019",6.35,3.18,.89},{"5039264026",9.52,4.75,1.02},
        {"5039304024",12.7,6.35,1.21},{"5039254029",19.05,9.52,1.45},
        {"5039244037",25.4,12.7,1.78},{"5039234011",38.1,19.05,2.41},
        {"5039314011",50.8,25.4,2.79},{"5039364006",76.2,38.1,3.18},{"4017984001",101.6,50.8,3.55}}){
        const auto it=std::find_if(raw.catalogParts.begin(),raw.catalogParts.end(),[&](const auto &r){return r.value(u"partNumber").toString()==QString::fromLatin1(d.pn);});
        QVERIFY(it!=raw.catalogParts.end());QCOMPARE(it->value(u"expandedMm").toDouble(),d.expanded);
        QCOMPARE(it->value(u"recoveredMm").toDouble(),d.recovered);QCOMPARE(it->value(u"wallMm").toDouble(),d.wall);
        if(d.expanded!=6.35&&d.expanded!=9.52){QCOMPARE(it->value(u"serviceMinC").toDouble(),-75.0);QCOMPARE(it->value(u"serviceMaxC").toDouble(),150.0);QCOMPARE(it->value(u"installationC").toDouble(),175.0);QCOMPARE(it->value(u"purchaseUnit").toString(),u"reel"_s);}
    }
    const auto pack = io::readResource(libraryStore::bundledDr25ExpandedPath()); QVERIFY(pack.has_value());
    const auto nine=io::catalog::previewPack(*pack,{});
    QVERIFY2(nine.error.isEmpty(),qPrintable(nine.error));QCOMPARE(nine.rows.size(),size_t(9));
    Library old=raw;
    for(const auto &row:nine.rows)std::erase_if(old.catalogParts,[&](const auto &p){return catalogReference(p)==catalogReference(row.incoming);});
    QCOMPARE(old.catalogParts.size(),size_t(currentStockCount - 9));
    old.catalogVersions.removeAll(u"dr25-expanded-2026-12.1"_s);
    for(auto &r:old.catalogParts)if(r.value(u"partNumber").toString()==u"5039274019"){r[u"locked"]=true;r[u"notes"]=u"Preserve existing custom sleeve"_s;}
    QString err;QVERIFY(libraryStore::saveUserLibrary(old,&err));
    LibraryDialog dialog(libraryStore::loadUserLibrary(&err));QCOMPARE(dialog.library(),old);

    bool correct=false,applied=false;int phase=0;
    QTimer driver,deadline;deadline.setSingleShot(true);
    connect(&deadline,&QTimer::timeout,&dialog,[]{if(auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget()))d->reject();});
    connect(&driver,&QTimer::timeout,&dialog,[&]{
        if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){applied=m->text().contains(u"9 record(s) added, 0 changed"_s);m->accept();return;}
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *rows=named<QTableWidget>(*d,u"Import decisions"_s);auto *buttons=d->findChild<QDialogButtonBox *>();if(!rows||!buttons||phase>1)return;
        correct=rows->rowCount()==9;
        for(int i=0;i<rows->rowCount();++i)correct &= rows->item(i,0)->checkState()==Qt::Checked;
        ++phase;QTimer::singleShot(0,buttons->button(phase==1?QDialogButtonBox::Cancel:QDialogButtonBox::Apply),&QPushButton::click);
    });
    driver.start(10);deadline.start(20000);dialog.findChild<CatalogPage *>()->reviewMissingPacks({libraryStore::bundledDr25ExpandedPath()});QVERIFY(correct&&phase==1&&dialog.library()==old);
    dialog.findChild<CatalogPage *>()->reviewMissingPacks({libraryStore::bundledDr25ExpandedPath()});driver.stop();deadline.stop();QVERIFY(correct&&applied&&phase==2);
    QVERIFY(libraryStore::loadUserLibrary(&err)==old);
    dialog.accept();QVERIFY(libraryStore::saveUserLibrary(dialog.library(),&err));
    const auto updated=libraryStore::loadUserLibrary(&err);QCOMPARE(updated.catalogParts.size(),size_t(currentStockCount));
    for(const auto &r:old.catalogParts)QVERIFY(std::find(updated.catalogParts.begin(),updated.catalogParts.end(),r)!=updated.catalogParts.end());
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));

    // Only the documented old identity may be recovered, and only in a
    // referring project. Arbitrary missing IDs are not guessed.
    Document doc;doc.model()->setUserLibrary(raw);
    QVERIFY(!doc.model()->library().sleeving(u"seed-hs2-1-2"_s));
    Harness h;h.info.units=Units::Inches;h.settings.packingFactor=1;
    h.layoutNodes={testing::node(u"a"_s,LayoutNodeType::Branch,{}),testing::node(u"b"_s,LayoutNodeType::Branch,{})};
    auto branch=testing::segment(u"legacy"_s,u"a"_s,u"b"_s,254);
    branch.sleevingId=u"seed-hs2-1-2"_s;branch.protectionLocked=true;
    h.layoutNodes.push_back(testing::node(u"c"_s,LayoutNodeType::Branch,{}));
    auto missing=testing::segment(u"missing"_s,u"b"_s,u"c"_s,127);
    missing.sleevingId=u"unknown-customer-sleeve"_s;
    h.layoutSegments={branch,missing};
    QTemporaryDir temp;QVERIFY(temp.isValid());const auto path=temp.filePath(u"legacy.tbh"_s);
    QVERIFY(io::writeTbhFile(path,h,&err));QVERIFY(doc.open(path,&err));
    const auto *seed=doc.model()->library().sleeving(branch.sleevingId);
    QVERIFY(seed&&seed->approximate&&seed->family==u"Heat shrink 2:1");
    QCOMPARE(seed->innerDiameterMm,12.7);QCOMPARE(seed->recoveredDiameterMm,std::optional(6.35));
    QVERIFY(!seed->extra.contains(u"catalogRef"));
    QCOMPARE(*doc.model()->find<LayoutSegment>(branch.id),branch);
    QVERIFY(!doc.model()->userLibrary().sleeving(branch.sleevingId));
    QVERIFY(!doc.model()->library().sleeving(missing.sleevingId));
    const auto bomRows=bom::buildBom(doc.model()->harness(),doc.model()->library()).sleeving;
    bool generic=false,unresolved=false;
    for(const auto &line:bomRows){
        if(line.sleevingId==branch.sleevingId){generic=true;QVERIFY(line.known);QCOMPARE(line.family,u"Heat shrink 2:1"_s);QCOMPARE(line.lengthMm,254.0);}
        if(line.sleevingId==missing.sleevingId){unresolved=true;QVERIFY(!line.known);QCOMPARE(line.lengthMm,127.0);}
    }
    QVERIFY(generic&&unresolved);
    SegmentPanel panel(&doc);panel.setSegment(branch.id);panel.show();
    auto *family=named<QComboBox>(panel,u"Sleeving type"_s),*size=named<QComboBox>(panel,u"Sleeving size"_s);
    auto *fit=named<QLabel>(panel,u"Assigned sleeve fit"_s);
    QVERIFY(family&&size&&fit&&!family->isEnabled()&&fit->text().contains(u"Approximate sleeve dimensions"_s));
    panel.setSegment(missing.id);QVERIFY(family->isEnabled());
    QCOMPARE(size->currentData().toString(),missing.sleevingId);QVERIFY(fit->text().contains(u"Missing sleeve record"_s));
    QString drFamily;QString exact;
    for(const auto &part:doc.model()->library().sleevings)if(part.sizeLabel==u"5039304024"){drFamily=calc::sleevingFamilyName(part);exact=part.id;}
    QVERIFY(!exact.isEmpty());family->setCurrentIndex(family->findData(drFamily));emit family->activated(family->currentIndex());
    QCOMPARE(doc.model()->find<LayoutSegment>(missing.id)->sleevingId,missing.sleevingId);
    size->setCurrentIndex(size->findData(exact));emit size->activated(size->currentIndex());
    QCOMPARE(doc.model()->find<LayoutSegment>(missing.id)->sleevingId,exact);
    doc.undoStack()->undo();QCOMPARE(doc.model()->find<LayoutSegment>(missing.id)->sleevingId,missing.sleevingId);
    doc.undoStack()->redo();QCOMPARE(doc.model()->find<LayoutSegment>(missing.id)->sleevingId,exact);
    QVERIFY(doc.saveAs(temp.filePath(u"saved.tbh"_s),&err));Document reopened;
    QVERIFY(reopened.open(temp.filePath(u"saved.tbh"_s),&err));QCOMPARE(*reopened.model()->find<LayoutSegment>(branch.id),branch);
    QVERIFY(reopened.model()->library().sleeving(branch.sleevingId));
    QCOMPARE(reopened.model()->find<LayoutSegment>(missing.id)->sleevingId,exact);
    auto custom=raw;auto customSeed=*seed;customSeed.family=u"Owner's retained native sleeve"_s;custom.sleevings.push_back(customSeed);
    HarnessModel precedence;precedence.setUserLibrary(custom);precedence.reset(h);
    QCOMPARE(precedence.library().sleeving(branch.sleevingId)->family,customSeed.family);
}


void TestBootLibrary::propertiesDockFullDr25Range()
{
    auto library=libraryStore::defaultLibrary();addCatalogSelectorParts(library);
    const auto ref=[&](QStringView pn){for(const auto &r:library.catalogParts)if(r.value(u"partNumber").toString()==pn)return catalogReference(r);return QString();};
    const auto half=ref(u"5039304024"),threeQuarter=ref(u"5039254029"),one=ref(u"5039244037"),tape=ref(u"51036-00060-02");
    QVERIFY(!half.isEmpty()&&!threeQuarter.isEmpty()&&!one.isEmpty()&&!tape.isEmpty());
    constexpr double bare=10.414;
    WireType wt{u"synthetic-041"_s,u"Synthetic exact 0.41-inch circular bundle"_s,{{Gauge{18,GaugeSystem::Awg},bare}},false,{}};
    library.wireTypes.push_back(wt);
    Harness h;h.info.units=Units::Inches;h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
    auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
    h.connectors={a,b};h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
    h.layoutNodes[0].position=QPointF(20,100);h.layoutNodes[1].position=QPointF(420,100);
    auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,254);branch.label=u"0.41 inch synthetic - select this branch"_s;
    h.layoutSegments={branch};
    auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});wire.wireTypeId=wt.id;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
    // Include catalog candidates as project snapshots so the test is independent of profile.
    h.library.catalogParts=library.catalogParts;h.library.wireTypes={wt};
    auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");auto tag=qEnvironmentVariable("TBH_LABEL_DISPLAY_TAG", "native");
    QString err;if(!out.isEmpty()&&tag==u"native"){QVERIFY(QDir().mkpath(out));QVERIFY(io::writeTbhFile(QDir(out).filePath(u"CatalogReview120_DR25_Test.tbh"_s),h,&err));}
    Theme theme;MainWindow window(&theme);
    auto *doc=window.findChild<Document *>();auto *selection=window.findChild<SelectionModel *>();
    auto *dock=window.findChild<QDockWidget *>(u"propertiesDock"_s);
    auto *scroll=dock?qobject_cast<QScrollArea *>(dock->widget()):nullptr;
    auto *props=scroll?qobject_cast<PropertiesPanel *>(scroll->widget()):nullptr;
    QVERIFY(doc&&selection&&dock&&scroll&&props);
    doc->model()->setUserLibrary(library);doc->model()->reset(h);
    window.resize(1100,750);window.show();QVERIFY(QTest::qWaitForWindowExposed(&window));
    Selection selected;selected.layoutSegments.insert(branch.id);selection->setSelection(selected);
    auto *panel=qobject_cast<SegmentPanel *>(props->currentWidget());QVERIFY(panel);
    auto *family=named<QComboBox>(*panel,u"Sleeving type"_s);auto *size=named<QComboBox>(*panel,u"Sleeving size"_s);
    auto *caption=named<QLabel>(*panel,u"Sleeving recommendation"_s);auto *summary=named<QLabel>(*panel,u"Branch layer summary"_s);
    QPushButton *use=nullptr;for(auto *b:panel->findChildren<QPushButton *>())if(b->text()==u"Use Recommended Size")use=b;
    QVERIFY(family&&size&&caption&&summary&&use);
    const auto &effective=doc->model()->library();const auto drFamily=calc::sleevingFamilyName(*effective.sleeving(threeQuarter));
    family->setCurrentIndex(family->findData(drFamily));emit family->activated(family->currentIndex());
    QVERIFY2(caption->text().contains(u"5039304024"_s)&&use->isEnabled(),qPrintable(caption->text()));
    QCheckBox *maximum=nullptr;
    for(auto *check:panel->findChildren<QCheckBox *>()) if(check->text()==u"Maximum protection ranking") maximum=check;
    QVERIFY(maximum&&!maximum->isChecked());maximum->setChecked(true);
    QVERIFY2(caption->text().contains(u"5039254029"_s)&&use->isEnabled(),qPrintable(caption->text()));
    QVERIFY(doc->model()->find<LayoutSegment>(branch.id)->sleevingId.isEmpty());
    use->click();QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,threeQuarter);
    branch=*doc->model()->find<LayoutSegment>(branch.id);
    const auto bundle=calc::bundleDiameter(h,effective,calc::wiresBySegment(h,calc::LayoutGraph(h)).value(branch.id));
    QVERIFY(std::abs(bundle.diameterMm-bare)<1e-9);
    auto stack=calc::evaluateProtection(branch,effective,bundle,10,true);
    QVERIFY(stack.primaryFit==calc::SleevingFit::Fits);
    QCOMPARE(calc::recommendSleeving(effective,drFamily,bare,10,{},calc::SleevingSizingPolicy::LargestSnugRecovery).sleeving->id,threeQuarter);
    const auto initial=calc::localProtectionDiameter(stack,40,60);
    QVERIFY(initial.estimated&&initial.minimumMm&&initial.maximumMm);
    ProtectionLayer wrap;wrap.id=u"tape"_s;wrap.sleevingId=tape;wrap.tapeOverlapPercent=80;wrap.extra[u"belowPrimarySleeve"]=true;
    branch.protectionLayers={wrap};
    doc->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(doc->model(),branch,u"Test construction change"_s));
    QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,threeQuarter);
    QVERIFY(caption->text().contains(u"5039244037"_s)&&use->isEnabled());
    QVERIFY(summary->text().contains(u"tesa"_s,Qt::CaseInsensitive)&&summary->text().contains(u"51036-00060-02"_s)&&!summary->text().contains(tape));
    use->click();QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,one);
    const auto accepted=*doc->model()->find<LayoutSegment>(branch.id);
    stack=calc::evaluateProtection(accepted,effective,bundle,10,true);
    QVERIFY(stack.primaryMinimumUnderlayMm&&stack.primaryMaximumUnderlayMm);
    QVERIFY(*stack.primaryMinimumUnderlayMm>bare&&*stack.primaryMaximumUnderlayMm>=*stack.primaryMinimumUnderlayMm);
    LayoutAccessory label;label.offsetMm=50;
    const auto geometry=calc::labelGeometry(label,stack,10,20);
    QVERIFY(geometry.substrate.estimated&&geometry.substrate.minimumMm&&geometry.substrate.maximumMm);
    QVERIFY(*geometry.substrate.minimumMm>*initial.minimumMm);
    QVERIFY(!geometry.installationMaximumMm); // no marker build/path measurement
    QVERIFY(!calc::recommendedClearCover(effective,geometry,{},20));
    const auto *marker=catalogPartByReference(effective,ref(u"18057"));QVERIFY(marker);
    QVERIFY(calc::markerDiameterCheck(*marker,geometry).state!=calc::LabelFitState::Fits);
    doc->undoStack()->undo();QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,threeQuarter);
    doc->undoStack()->redo();QCOMPARE(doc->model()->find<LayoutSegment>(branch.id)->sleevingId,one);
    // Real dock, actual current page and scrollbar: horizontal overflow must
    // not be hidden. Exercise resizing, including long manufacturer text.
    auto longLayer=accepted;ProtectionLayer lace;lace.id=u"lace"_s;
    lace.extra[u"installedLacingMaterial"]=u"Representative long manufacturer and extra long installed lacing description for the constrained Properties panel"_s;
    lace.extra[u"installedLacingPeakBuildMm"]=0.4;lace.extra[u"installedLacingBuildBasis"]=u"Synthetic allowance"_s;
    longLayer.protectionLayers.push_back(lace);
    doc->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(doc->model(),longLayer,u"Test long layer"_s));
    for(int width:{540,360,420,360}){
        window.resizeDocks({dock},{width},Qt::Horizontal);QTest::qWait(70);
        qInfo()<<"Properties dock"<<tag<<"platform"<<QApplication::platformName()<<"screen"<<window.screen()->geometry().size()
               <<"DPR"<<window.devicePixelRatioF()<<"requested"<<width<<"dock"<<dock->width()<<"viewport"<<scroll->viewport()->width()
               <<"horizontal maximum"<<scroll->horizontalScrollBar()->maximum();
        QCOMPARE(scroll->horizontalScrollBar()->maximum(),0);
        for(auto *widget:panel->findChildren<QWidget *>()){
            if(!widget->isVisibleTo(panel)||!(qobject_cast<QLabel *>(widget)||qobject_cast<QPushButton *>(widget)||qobject_cast<QComboBox *>(widget)||qobject_cast<QLineEdit *>(widget)))continue;
            const auto left=widget->mapTo(scroll->viewport(),QPoint(0,0)).x();
            QVERIFY2(left>=0&&left+widget->width()<=scroll->viewport()->width()+1,qPrintable(widget->accessibleName()));
            if(auto *lab=qobject_cast<QLabel *>(widget);lab&&lab->wordWrap())
                QVERIFY2(lab->height()>=lab->heightForWidth(lab->width()),qPrintable(lab->text()));
            if(auto *button=qobject_cast<QPushButton *>(widget))
                QVERIFY2(button->width()>=button->minimumSizeHint().width(),qPrintable(button->text()));
        }
        if(!out.isEmpty()&&width==360)QVERIFY(dock->grab().save(QDir(out).filePath(u"properties-1.20-%1.png"_s.arg(tag))));
    }
    // No close prompt; tests use a disposable profile.
    doc->undoStack()->setClean();
}

