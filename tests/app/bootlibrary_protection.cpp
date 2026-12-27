// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"

void TestBootLibrary::projectUnitsLacingClearFixture()
{
    auto library=libraryStore::defaultLibrary();
    const auto pack = io::readResource(u":/catalog/updates/lacing-materials-2026-12.json"_s);
    QVERIFY(pack.has_value());
    const auto preview=io::catalog::previewPack(*pack,library);
    QVERIFY2(preview.error.isEmpty(),qPrintable(preview.error));QCOMPARE(preview.rows.size(),size_t(1));
    library=io::catalog::apply(library,preview);addCatalogSelectorParts(library);
    const auto ref=[&](QStringView pn){for(const auto &r:library.catalogParts)
        if(r.value(u"partNumber").toString()==pn)return catalogReference(r);return QString();};
    const auto lace=ref(u"805060B"),tape=ref(u"51036-00060-02"),sleeve=ref(u"5039274019"),
        marker=ref(u"18057"),cover=ref(u"NB16104001");
    QVERIFY(!lace.isEmpty()&&!tape.isEmpty()&&!sleeve.isEmpty()&&!marker.isEmpty()&&!cover.isEmpty());
    const WireType wt{u"synthetic-lacing-clear-od"_s,u"Synthetic 4 mm circular bundle"_s,
        {{Gauge{18,GaugeSystem::Awg},4.0}},false,{}};
    library.wireTypes.push_back(wt);
    Harness h;h.info.units=Units::Millimeters;h.info.name=u"Lacing clear test"_s;
    h.info.description=u"Synthetic local geometry and installation inputs only."_s;
    h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
    auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
    h.connectors={a,b};h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
    h.layoutNodes[0].position={20,100};h.layoutNodes[1].position={620,100};
    auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200);branch.label=u"Lacing clear branch"_s;branch.sleevingId=sleeve;
    ProtectionLayer wrap;wrap.id=u"wrap"_s;wrap.sleevingId=tape;wrap.tapeOverlapPercent=0;branch.protectionLayers.push_back(wrap);
    ProtectionLayer manual;manual.id=u"lace"_s;manual.offsetMm=50;manual.lengthMm=60;
    manual.extra[u"installedLacingMaterial"]=u"Legacy manual 01561651"_s;branch.protectionLayers.push_back(manual);
    h.layoutSegments={branch};
    auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});
    wire.wireTypeId=wt.id;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
    LayoutAccessory label;label.id=u"label"_s;label.kind=AccessoryKind::Label;label.segmentId=branch.id;label.offsetMm=80;
    label.text=u"ABC\nD"_s;label.partNumber=u"18057"_s;label.extra[u"catalogRef"]=marker;
    calc::LabelSizingState ls;ls.printedMm=12;const auto lengths=calc::calculateLabelSizing(ls,{},nullptr,nullptr,false);QVERIFY(lengths);
    calc::storeLabelSizing(label,ls,*lengths);
    auto info=label.extra.value(u"labelSizing").toObject();
    info[u"legendText"]=label.text;info[u"fontFamily"]=u"Arial"_s;info[u"fontPointSize"]=12;
    info[u"printedSource"]=u"measured"_s;info[u"manualLegendMm"]=12;info[u"printWidthMm"]=12;
    label.extra[u"labelSizing"]=info;h.accessories={label};
    h.library.catalogParts=library.catalogParts;h.library.wireTypes={wt};
    QTemporaryDir temp;QVERIFY(temp.isValid());const auto out=qEnvironmentVariable("TBH_LACING_CLEAR_SCREENSHOT_DIR");
    const auto folder=out.isEmpty()?temp.path():out;QVERIFY(QDir().mkpath(folder));
    const auto missing=QDir(folder).filePath(u"Lacing_Clear_Missing.tbh"_s),ready=QDir(folder).filePath(u"Lacing_Clear_Ready.tbh"_s);
    QString error;QVERIFY2(io::writeTbhFile(missing,h,&error),qPrintable(error));
    Theme theme;MainWindow window(&theme);QVERIFY(window.openFile(missing));
    auto *doc=window.findChild<Document *>();auto *sel=window.findChild<SelectionModel *>();auto *layout=window.findChild<LayoutEditor *>();
    auto *props=window.findChild<PropertiesPanel *>();QVERIFY(doc&&sel&&layout&&props);
    for(auto *tabs:window.findChildren<QTabWidget *>())if(tabs->indexOf(layout)>=0)tabs->setCurrentWidget(layout);
    window.showMaximized();window.raise();window.activateWindow();QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto capture=[&](QWidget *w,const QString &file){if(out.isEmpty())return true;QTest::qWait(25);return w->grab().save(QDir(out).filePath(file));};
    const auto sceneCapture=[&](const QString &file){
        if(out.isEmpty())return true;
        QRectF bounds;for(auto *item:layout->view()->scene()->items())
            if(item->type()==LayoutSegmentItemType||item->type()==LayoutNodeItemType||item->type()==LayoutAccessoryItemType)bounds|=item->sceneBoundingRect();
        QImage image(1200,400,QImage::Format_ARGB32_Premultiplied);image.fill(window.palette().color(QPalette::Base));
        QPainter painter(&image);painter.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        layout->view()->scene()->render(&painter,QRectF(0,0,1200,400),bounds.adjusted(-35,-35,35,35),Qt::KeepAspectRatio);
        painter.end();return image.save(QDir(out).filePath(file));
    };
    const auto current=[&]{return *doc->model()->find<LayoutSegment>(branch.id);};
    const auto selectBranch=[&]{Selection s;s.layoutSegments.insert(branch.id);sel->setSelection(s);};
    const auto selectLabel=[&]{Selection s;s.accessories.insert(label.id);sel->setSelection(s);};
    const auto button=[&](QStringView prefix)->QPushButton *{
        for(auto *b:props->currentWidget()->findChildren<QPushButton *>())if(b->text().startsWith(prefix))return b;return nullptr;
    };
    selectBranch();QVERIFY(sceneCapture(u"lacing-clear-branch.png"_s));
    // Missing case: normal label edit, each independent input visible,
    // Browse carries the same list and Fit details button navigates.
    bool missingOk=false;selectLabel();auto *edit=button(u"Size Label / Clear Cover");QVERIFY(edit);
    QTimer::singleShot(0,&window,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);
        auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
        auto *review=named<QPushButton>(*d,u"Review clear cover inputs"_s);
        auto *browse=named<QPushButton>(*d,u"Browse clear protection catalog"_s);
        auto *tabs=d->findChild<QTabWidget *>();
        if(!rec||!use||!review||!browse||!tabs){d->reject();return;}
        auto *scroll=qobject_cast<QScrollArea *>(tabs->widget(0));if(scroll)scroll->ensureWidgetVisible(rec);
        const auto lines=rec->text();qInfo()<<"Missing clear"<<lines;
        const bool list=lines.contains(u"MEASURED MAXIMUM OD OVER LABEL OR MAXIMUM RADIAL LABEL BUILD INCLUDING OVERLAP")
            &&lines.contains(u"DOCUMENTED DIAMETRICAL SLIDE ALLOWANCE")&&lines.contains(u"DOCUMENTED DIAMETRICAL GRIP ALLOWANCE")
            &&lines.count(QChar(0x2022))>=5;
        const bool visible=list&&!use->isEnabled()&&review->isVisible()&&capture(d,u"clear-missing.png"_s);
        if(scroll)scroll->ensureWidgetVisible(browse);
        bool browseList=false;
        QTimer::singleShot(0,d,[&]{
            auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
            for(auto *label:pd->findChildren<QLabel *>())
                if(label->text().contains(u"DOCUMENTED DIAMETRICAL SLIDE ALLOWANCE")
                   &&label->text().contains(u"DOCUMENTED DIAMETRICAL GRIP ALLOWANCE"))browseList=label->text().count(QChar(0x2022))>=5;
            browseList &= capture(pd,u"clear-missing-browse.png"_s);pd->reject();
        });
        browse->click();
        review->click();missingOk=visible&&browseList&&tabs->currentIndex()==1&&capture(d,u"clear-fit-details.png"_s);
        d->reject();
    });
    edit->click();QVERIFY(missingOk);
    // Exercise actual Add and Edit, maker & exact PN search, no assumed
    // peak, legacy identity remains editable, then save the selected
    // catalog identity on the existing local interval.
    selectBranch();
    const auto lacingDialog=[&](bool adding,bool supplyPeak){
        auto *manage=button(u"Manage Layers");if(!manage)return false;
        bool success=false;
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *table=d->findChild<QTableWidget *>();QPushButton *action=nullptr;
            for(auto *b:d->findChildren<QPushButton *>())if(b->text()==(adding?u"Add Installed Lacing"_s:u"Edit"_s))action=b;
            if(!table||!action){d->reject();return;}
            if(!adding)table->selectRow(3);
            bool selected=false;
            QTimer::singleShot(0,d,[&]{
                auto *ld=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!ld)return;
                auto *mat=named<QLineEdit>(*ld,u"Installed lacing material"_s);auto *peak=named<QLineEdit>(*ld,u"Lacing peak diametrical build"_s);
                auto *basis=named<QLineEdit>(*ld,u"Lacing build basis"_s);auto *browse=named<QPushButton>(*ld,u"Browse installed lacing catalog"_s);
                if(!mat||!peak||!basis||!browse){ld->reject();return;}
                const bool legacy=adding||mat->text()==u"Legacy manual 01561651";
                bool picked=false;
                QTimer::singleShot(0,ld,[&]{
                    auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                    auto *picker=named<CatalogPicker>(*pd,u"Installed lacing choices"_s);
                    auto *box=pd->findChild<QDialogButtonBox *>();if(!picker||!box){pd->reject();return;}
                    auto *search=named<QLineEdit>(*picker,u"Search catalog choices"_s);auto *rows=results(*picker);
                    if(!search||!rows){pd->reject();return;}
                    search->setText(u"Alpha Wire"_s);const bool maker=rows->count()==1;
                    search->setText(u"805060B"_s);
                    picked=maker&&rows->count()==1&&selectChoice(*picker,lace)&&capture(pd,u"lacing-picker.png"_s);
                    if(picked)box->button(QDialogButtonBox::Ok)->click();else pd->reject();
                });
                browse->click();
                selected=legacy&&picked&&mat->text()==u"Alpha Wire 805060B"&&peak->text().isEmpty()
                    &&capture(ld,u"lacing-unknown-peak.png"_s);
                if(supplyPeak){peak->setText(u"0.4"_s);basis->setText(u"Synthetic local peak only"_s);}
                if(selected)ld->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();else ld->reject();
                if(ld->isVisible())ld->reject();
            });
            action->click();success=selected;
            if(success)d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();else d->reject();
        });
        manage->click();return success;
    };
    QVERIFY(lacingDialog(true,false));QCOMPARE(current().protectionLayers.size(),size_t(3));
    QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingCatalogRef").toString(),lace);
    QVERIFY(!current().protectionLayers.back().extra.contains(u"installedLacingPeakBuildMm"));
    doc->undoStack()->undo();QCOMPARE(current().protectionLayers.size(),size_t(2));
    QVERIFY(lacingDialog(false,true));QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingCatalogRef").toString(),lace);
    QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingPeakBuildMm").toDouble(),0.4);
    // Update label measurements for this exact construction, using the
    // real editor and the same synthetic input discipline as the 1.21 control.
    selectLabel();edit=button(u"Size Label / Clear Cover");QVERIFY(edit);bool staged=false;
    QTimer::singleShot(0,&window,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        bool valid=true;const auto put=[&](QString name,QString value){if(auto *e=named<QLineEdit>(*d,name))e->setText(value);else valid=false;};
        put(u"Measured uniform round substrate OD beneath marker"_s,u"6.2"_s);
        put(u"Measured pre-recovery printed height"_s,u"3"_s);put(u"Measured installed text height"_s,u"3"_s);
        put(u"Maximum radial label build including overlap"_s,u"0.25"_s);
        put(u"Measured maximum OD over label"_s,u"7.2"_s);
        put(u"Measured minimum OD at cover end A"_s,u"6.1"_s);put(u"Measured minimum OD at cover end B"_s,u"6.1"_s);
        put(u"Maximum OD tube must pass"_s,u"7.5"_s);put(u"Documented diametrical slide allowance"_s,u"0.2"_s);
        put(u"Documented diametrical grip allowance"_s,u"0.2"_s);put(u"Expected service temperature"_s,u"25"_s);
        put(u"Printer and media measurement reference"_s,u"Synthetic assembled tape and lacing example"_s);
        for(auto *c:d->findChildren<QCheckBox *>())if(c->text().startsWith(u"Installation process reviewed")||c->text().startsWith(u"Completed OD measurements"))c->setChecked(true);
        auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
        auto *box=d->findChild<QDialogButtonBox *>();qInfo()<<"Ready clear"<<(rec?rec->text():QString());
        valid &= rec&&rec->text().contains(u"NB16104001")&&use&&use->isEnabled()&&box&&box->button(QDialogButtonBox::Ok)->isEnabled();
        if(!valid){d->reject();return;}
        QTimer::singleShot(0,d,[]{if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
            if(auto *b=m->findChild<QPushButton *>(u"applyLabelSettings"_s))b->click();else m->reject();}});
        box->button(QDialogButtonBox::Ok)->click();staged=true;if(d->isVisible())d->reject();
    });
    edit->click();QVERIFY(staged);QVERIFY(doc->model()->harness().accessories.front().coverSleevingId.isEmpty());
    QVERIFY2(doc->saveAs(ready,&error),qPrintable(error));QVERIFY(window.openFile(ready));
    QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingCatalogRef").toString(),lace);
    QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingPeakBuildMm").toDouble(),0.4);
    QVERIFY(catalogPartByReference(doc->model()->library(),lace));
    // Reopen Ready, apply exact cover through actual lower button, save
    // separate copy and reopen. Unmodified customer file remains None.
    selectLabel();edit=button(u"Size Label / Clear Cover");QVERIFY(edit);bool applied=false;
    QTimer::singleShot(0,&window,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
        auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);auto *box=d->findChild<QDialogButtonBox *>();
        if(!rec||!use||!parts||!box||!use->isEnabled()||!rec->text().contains(u"NB16104001")||!parts->currentData().toString().isEmpty()){d->reject();return;}
        if(auto *tabs=d->findChild<QTabWidget *>())if(auto *scroll=qobject_cast<QScrollArea *>(tabs->widget(0)))scroll->ensureWidgetVisible(use);
        bool valid=capture(d,u"clear-ready.png"_s);use->click();
        valid &= parts->currentData().toString()==cover&&!use->isEnabled()&&rec->text().contains(u"ALREADY APPLIED");
        valid &= capture(d,u"clear-applied.png"_s);
        QTimer::singleShot(0,d,[&]{if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
            valid &= capture(m,u"clear-review.png"_s);if(auto *b=m->findChild<QPushButton *>(u"applyLabelSettings"_s))b->click();else m->reject();}});
        if(valid&&box->button(QDialogButtonBox::Ok)->isEnabled()){box->button(QDialogButtonBox::Ok)->click();applied=valid;}
        if(d->isVisible())d->reject();
    });
    edit->click();QVERIFY(applied);QCOMPARE(doc->model()->harness().accessories.front().coverSleevingId,cover);
    const auto appliedFile=temp.filePath(u"Applied.tbh"_s);QVERIFY(doc->saveAs(appliedFile,&error));QVERIFY(window.openFile(appliedFile));
    QCOMPARE(doc->model()->harness().accessories.front().coverSleevingId,cover);
    QCOMPARE(current().protectionLayers.back().extra.value(u"installedLacingCatalogRef").toString(),lace);
    selectLabel();edit=button(u"Size Label / Clear Cover");QVERIFY(edit);bool retained=false;
    QTimer::singleShot(0,&window,[&]{auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);retained=parts&&parts->currentData().toString()==cover&&capture(d,u"clear-reopened.png"_s);d->reject();});
    edit->click();QVERIFY(retained);
    // Actual Edit menu and Preferences action clicks on the same project.
    QVERIFY(window.openFile(ready));selectBranch();const auto beforeDefault=preferences::defaultUnits();
    preferences::setDefaultUnits(Units::Inches);
    auto *menuBar=window.menuBar();menuBar->setNativeMenuBar(false);
    QMenu *editMenu=nullptr;QAction *prefs=nullptr;
    for(auto *a:menuBar->actions())if(a->text().remove(u'&')==u"Edit")editMenu=a->menu();
    QVERIFY(editMenu);for(auto *a:editMenu->actions())if(a->text().remove(u'&').startsWith(u"Preferences"))prefs=a;
    QVERIFY(prefs);
    const auto preferencesClick=[&](Units currentUnits,Units newDefault,bool accept,QString file){
        bool handled=false;const auto initial=doc->model()->harness().info.units;const auto defaultBefore=preferences::defaultUnits();
        QTest::mouseClick(menuBar,Qt::LeftButton,Qt::NoModifier,menuBar->actionGeometry(editMenu->menuAction()).center());
        if(!editMenu->isVisible())return false;
        QTimer::singleShot(0,&window,[&]{
            auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
            auto *c=named<QComboBox>(*d,u"Units for current harness"_s);auto *n=named<QComboBox>(*d,u"Default units for new harnesses"_s);
            auto *box=d->findChild<QDialogButtonBox *>();
            if(!c||!n||!box){d->reject();return;}
            handled=comboUnits(c)==initial&&comboUnits(n)==defaultBefore;
            setComboUnits(c,currentUnits);setComboUnits(n,newDefault);
            handled &= file.isEmpty()||capture(d,file);
            box->button(accept?QDialogButtonBox::Ok:QDialogButtonBox::Cancel)->click();
        });
        // Qt's offscreen plugin can close a popup on press before it
        // receives the matching release. Keep the real menu and dialog.
        if (QGuiApplication::platformName() == u"offscreen") {
            editMenu->setActiveAction(prefs);
            QTest::keyClick(editMenu, Qt::Key_Return);
        } else {
            QTest::mouseClick(editMenu,Qt::LeftButton,Qt::NoModifier,editMenu->actionGeometry(prefs).center());
        }
        return handled;
    };
    const auto lengthShown=[&](Units u){
        selectBranch();
        // LayoutScene schedules its refresh at the next event-loop turn.
        // Check the actual painted caption as well as the Properties field.
        QCoreApplication::processEvents();QTest::qWait(60);
        auto *line=named<QLineEdit>(*props,u"Segment length"_s);
        QString caption;
        for(auto *item:layout->view()->scene()->items())
            if(item->type()==LayoutSegmentItemType)caption=static_cast<LayoutSegmentItem *>(item)->lengthCaption();
        qInfo()<<"Canvas units caption"<<caption;
        return line&&line->text()==formatLength(200,u,false)&&current().lengthMm==200
            &&caption.startsWith(formatLength(200,u));
    };
    QVERIFY(preferencesClick(Units::Millimeters,Units::Centimeters,true,{}));
    QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);QCOMPARE(doc->undoStack()->count(),0);
    QCOMPARE(preferences::defaultUnits(),Units::Centimeters);
    QVERIFY(preferencesClick(Units::Inches,Units::Centimeters,true,u"units-preferences-in.png"_s));
    QCOMPARE(doc->model()->harness().info.units,Units::Inches);QVERIFY(lengthShown(Units::Inches));
    QCOMPARE(preferences::defaultUnits(),Units::Centimeters);QVERIFY(sceneCapture(u"units-layout-in.png"_s));
    selectLabel();edit=button(u"Size Label / Clear Cover");QVERIFY(edit);bool labelIn=false;
    QTimer::singleShot(0,&window,[&]{auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *gap=named<QLineEdit>(*d,u"Distance"_s);labelIn=gap&&std::abs(parseLength(gap->text(),Units::Inches).value_or(0)-80)<1e-6;
        labelIn &= capture(d,u"units-label-in.png"_s);d->reject();});
    edit->click();QVERIFY(labelIn);
    QVERIFY(preferencesClick(Units::Millimeters,Units::Centimeters,true,u"units-preferences-mm.png"_s));
    QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);QVERIFY(lengthShown(Units::Millimeters));
    QVERIFY(sceneCapture(u"units-layout-mm.png"_s));
    doc->undoStack()->undo();QVERIFY(lengthShown(Units::Inches));doc->undoStack()->redo();QVERIFY(lengthShown(Units::Millimeters));
    QVERIFY(preferencesClick(Units::Inches,Units::Inches,false,{}));
    QCOMPARE(doc->model()->harness().info.units,Units::Millimeters);QCOMPARE(preferences::defaultUnits(),Units::Centimeters);
    QVERIFY(preferencesClick(Units::Centimeters,Units::Centimeters,true,{}));QVERIFY(lengthShown(Units::Centimeters));
    sel->setSelection({});auto *units=named<QComboBox>(*props,u"Harness units"_s);QVERIFY(units);
    QCOMPARE(comboUnits(units),Units::Centimeters);setComboUnits(units,Units::Millimeters);emit units->activated(units->currentIndex());
    QVERIFY(lengthShown(Units::Millimeters));
    QVERIFY(preferencesClick(Units::Inches,Units::Centimeters,true,{}));QVERIFY(lengthShown(Units::Inches));
    const auto inchFile=temp.filePath(u"Inches.tbh"_s);QVERIFY(doc->saveAs(inchFile,&error));QVERIFY(window.openFile(inchFile));
    QCOMPARE(doc->model()->harness().info.units,Units::Inches);QVERIFY(lengthShown(Units::Inches));QVERIFY(sceneCapture(u"units-reopened-in.png"_s));
    Document newDoc;newDoc.newHarness();QCOMPARE(newDoc.model()->harness().info.units,Units::Centimeters);
    preferences::setDefaultUnits(beforeDefault);
    qInfo()<<"Units verified mm -> in -> mm, cm, Cancel, Undo/Redo, Properties, saved-inches reopen; physical branch 200 mm";
}


void TestBootLibrary::optionalMaterialsCustomerFixture()
{
    // Same source-backed sleeve-first construction and local peak
    // semantics as sleevingFirstPlanningAndOptionalConstruction.
    auto library=libraryStore::defaultLibrary();addCatalogSelectorParts(library);
    const auto ref=[&](QStringView pn){
        for(const auto &r:library.catalogParts)
            if(r.value(u"partNumber").toString()==pn)return catalogReference(r);
        return QString();
    };
    const auto sleeve=ref(u"5039264026"),different=ref(u"5039274019");
    QVERIFY(!sleeve.isEmpty()&&!different.isEmpty());
    const WireType wt{u"synthetic-optional-od"_s,u"Synthetic 5 mm circular bundle"_s,
        {{Gauge{18,GaugeSystem::Awg},5.0}},false,{}};
    library.wireTypes.push_back(wt);
    Harness h;h.info.units=Units::Millimeters;h.info.name=u"Optional materials test"_s;
    h.info.description=u"Synthetic test only - not an installed harness or material qualification."_s;
    h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
    auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
    h.connectors={a,b};
    h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
    h.layoutNodes[0].position={20,100};h.layoutNodes[1].position={620,100};
    auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200);
    branch.label=u"Required materials branch"_s;branch.sleevingId=sleeve;
    branch.extra[u"requiredTape"]=true; branch.extra[u"requiredLacing"]=true;
    h.layoutSegments={branch};
    auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});
    wire.wireTypeId=wt.id;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
    h.library.catalogParts=library.catalogParts;h.library.wireTypes={wt};
    QTemporaryDir temp;QVERIFY(temp.isValid());
    const auto out=qEnvironmentVariable("TBH_OPTIONAL_SCREENSHOT_DIR");
    const auto folder=out.isEmpty()?temp.path():out;
    QVERIFY(QDir().mkpath(folder));
    const auto initial=QDir(folder).filePath(u"CatalogReview121_Optional_Start.tbh"_s);
    const auto omitted=QDir(folder).filePath(u"CatalogReview121_Tape_Reviewed.tbh"_s);
    const auto laced=QDir(folder).filePath(u"CatalogReview121_Lacing_Saved.tbh"_s);
    QString error;QVERIFY2(io::writeTbhFile(initial,h,&error),qPrintable(error));
    Theme theme;MainWindow window(&theme);
    QVERIFY(window.openFile(initial));
    auto *doc=window.findChild<Document *>();auto *layout=window.findChild<LayoutEditor *>();
    auto *selection=window.findChild<SelectionModel *>();auto *problems=window.findChild<ProblemsPanel *>();
    auto *props=window.findChild<PropertiesPanel *>();
    auto *dock=window.findChild<QDockWidget *>(u"problemsDock"_s);
    QVERIFY(doc&&layout&&selection&&problems&&props&&dock);
    for(auto *tabs:window.findChildren<QTabWidget *>())if(tabs->indexOf(layout)>=0)tabs->setCurrentWidget(layout);
    window.showMaximized();window.raise();window.activateWindow();
    QVERIFY(QTest::qWaitForWindowExposed(&window));dock->show();
    window.resizeDocks({dock},{185},Qt::Vertical);
    const auto selectBranch=[&]{Selection s;s.layoutSegments.insert(branch.id);selection->setSelection(s);};
    selectBranch();QCoreApplication::processEvents();
    using Kind=calc::Problem::Kind;
    const auto rowFor=[&](Kind kind)->QListWidgetItem *{
        for(int i=0;i<problems->count();++i){auto *row=problems->item(i);
            if(row->data(Qt::UserRole).toInt()==int(kind)&&row->data(Qt::UserRole+1).toString()==branch.id)return row;
        }return nullptr;
    };
    const auto counts=[&](int tape,int lace){
        QCoreApplication::processEvents();
        int t=0,l=0;for(int i=0;i<problems->count();++i){auto *row=problems->item(i);
            if(row->data(Qt::UserRole+1).toString()!=branch.id)continue;
            t+=row->data(Qt::UserRole).toInt()==int(Kind::OptionalTapeReview);
            l+=row->data(Qt::UserRole).toInt()==int(Kind::OptionalLacingReview);
        }
        qInfo()<<"Optional reminders"<<t<<l;
        return t==tape&&l==lace;
    };
    const auto capture=[&](QWidget *w,const QString &name){
        if(out.isEmpty())return true;
        QTest::qWait(25);return w->grab().save(QDir(out).filePath(name));
    };
    const auto current=[&]{return *doc->model()->find<LayoutSegment>(branch.id);};
    const auto bomCsv=[&]{return bom::bomToCsv(bom::buildBom(doc->model()->harness(),doc->model()->library()),Units::Millimeters);};
    const auto originalBom=bomCsv();
    const auto noLayer=[&]{return current().protectionLayers.empty()&&bomCsv()==originalBom;};
    QVERIFY(counts(1,1));QVERIFY(noLayer());
    auto *tapeRow=rowFor(Kind::OptionalTapeReview);QVERIFY(tapeRow);
    problems->scrollToItem(tapeRow);problems->setCurrentItem(tapeRow);
    QCoreApplication::processEvents();
    QVERIFY(capture(dock,u"optional-problems-start.png"_s));
    if(!out.isEmpty()){
        auto *view=layout->view();QRectF bounds;
        for(auto *item:view->scene()->items())
            if(item->type()==LayoutSegmentItemType||item->type()==LayoutNodeItemType)bounds|=item->sceneBoundingRect();
        QVERIFY(!bounds.isEmpty());bounds=bounds.adjusted(-35,-35,35,35);
        QImage image(1200,340,QImage::Format_ARGB32_Premultiplied);
        image.fill(window.palette().color(QPalette::Base));QPainter painter(&image);
        painter.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        view->scene()->render(&painter,QRectF(0,0,image.width(),image.height()),bounds,Qt::KeepAspectRatio);painter.end();
        QVERIFY(image.save(QDir(out).filePath(u"optional-branch.png"_s)));
    }
    // Deliver the same mouse-origin context event Windows generates for
    // right-click. Exercise the real QListWidget -> QMenu -> QAction path,
    // not the model metadata or a direct invocation of the slot.
    const QPoint pos=problems->visualItemRect(tapeRow).center();
    QVERIFY(problems->viewport()->rect().contains(pos));
    bool chosen=false;
    QTimer::singleShot(0,problems,[&]{
        auto *menu=qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if(!menu)menu=problems->findChild<QMenu *>();
        if(!menu)return;
        for(auto *act:menu->actions())if(act->text()==u"Not required for this branch"){
            menu->setActiveAction(act);chosen=capture(menu,u"optional-tape-context.png"_s);
            QTest::keyClick(menu,Qt::Key_Return);return;
        }
        menu->close();
    });
    QContextMenuEvent context(QContextMenuEvent::Mouse,pos,problems->viewport()->mapToGlobal(pos));
    QApplication::sendEvent(problems->viewport(),&context);
    QVERIFY(chosen);QVERIFY(counts(0,1));
    QVERIFY(current().extra.value(u"optionalTapeNotRequired").toBool());
    QVERIFY(!current().extra.value(u"optionalLaceNotRequired").toBool());
    QVERIFY(noLayer());QVERIFY(capture(dock,u"optional-tape-omitted.png"_s));
    QCOMPARE(doc->undoStack()->count(),1);
    doc->undoStack()->undo();QVERIFY(counts(1,1));QVERIFY(noLayer());
    doc->undoStack()->redo();QVERIFY(counts(0,1));QVERIFY(noLayer());
    QVERIFY2(doc->saveAs(omitted,&error),qPrintable(error));
    QVERIFY(window.openFile(omitted));selectBranch();QVERIFY(counts(0,1));QVERIFY(noLayer());
    const auto manage=[&]()->QPushButton *{
        auto *panel=qobject_cast<SegmentPanel *>(props->currentWidget());
        if(!panel)return nullptr;
        for(auto *b:panel->findChildren<QPushButton *>())if(b->text().startsWith(u"Manage Layers"))return b;
        return nullptr;
    };
    const auto reviewChecks=[](QDialog &d){
        bool tape=false,lace=false;
        for(auto *c:d.findChildren<QCheckBox *>()){
            if(c->text()==u"Tape not required for this branch")tape=c->isChecked();
            if(c->text()==u"Lacing not required for this branch")lace=c->isChecked();
        }return tape&&!lace;
    };
    auto *manageButton=manage();QVERIFY(manageButton);
    bool revisited=false;
    QTimer::singleShot(0,&window,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        revisited=reviewChecks(*d)&&capture(d,u"optional-tape-review.png"_s);d->reject();
    });
    manageButton->click();QVERIFY(revisited);
    auto *size=named<QComboBox>(*props,u"Sleeving size"_s);QVERIFY(size);
    QCOMPARE(size->currentData().toString(),sleeve);
    // Same actual size activation route used by existing sleeve regression.
    size->setCurrentIndex(size->findData(sleeve));emit size->activated(size->currentIndex());
    QVERIFY(counts(0,1));QCOMPARE(doc->undoStack()->count(),0);
    const int alternative=size->findData(different);QVERIFY(alternative>=0);
    size->setCurrentIndex(alternative);emit size->activated(alternative);
    QCOMPARE(current().sleevingId,different);QVERIFY(counts(1,1));
    QVERIFY(!current().extra.value(u"optionalTapeNotRequired").toBool());
    QVERIFY(!current().extra.value(u"optionalLaceNotRequired").toBool());
    doc->undoStack()->undo();QCOMPARE(current().sleevingId,sleeve);QVERIFY(counts(0,1));
    // Commit both omission flags temporarily, then replace sleeve. Each
    // applicable reminder must return exactly once, not just one of them.
    manageButton=manage();QVERIFY(manageButton);
    QTimer::singleShot(0,&window,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        for(auto *c:d->findChildren<QCheckBox *>())if(c->text()==u"Lacing not required for this branch")c->setChecked(true);
        d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    });
    manageButton->click();QVERIFY(counts(0,0));
    size->setCurrentIndex(size->findData(different));emit size->activated(size->currentIndex());
    QVERIFY(counts(1,1));QVERIFY(capture(dock,u"optional-replacement-reminders.png"_s));
    doc->undoStack()->undo();QVERIFY(counts(0,0));
    doc->undoStack()->undo();QVERIFY(counts(0,1));QVERIFY(noLayer());
    const auto stack=[&]{const auto &h=doc->model()->harness();const auto &lib=doc->model()->library();
        return calc::evaluateProtection(current(),lib,calc::bundleDiameter(h,lib,
            calc::wiresBySegment(h,calc::LayoutGraph(h)).value(branch.id)),10,true);};
    const auto base=stack();QVERIFY(base.primaryFit==calc::SleevingFit::Fits);
    const auto baseline=calc::localProtectionDiameter(base,65,95);
    QVERIFY(baseline.maximumMm&&baseline.minimumMm);
    // Installed lacing, 50-110 mm from A; synthetic diametrical peak of
    // 0.4 mm. Material identification is deliberately a fixture token.
    const QString material=u"TEST-LACE-01 polyester cord (synthetic)"_s;
    const QString basis=u"Synthetic local peak test input, not measured hardware"_s;
    bool added=false;
    manageButton=manage();QVERIFY(manageButton);
    QTimer::singleShot(0,&window,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        QPushButton *add=nullptr;for(auto *b:d->findChildren<QPushButton *>())if(b->text()==u"Add Installed Lacing")add=b;
        if(!add){d->reject();return;}
        bool input=false;
        QTimer::singleShot(0,d,[&]{
            auto *ld=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!ld)return;
            auto *form=qobject_cast<QFormLayout *>(ld->layout());
            auto *mat=named<QLineEdit>(*ld,u"Installed lacing material"_s);
            auto *peak=named<QLineEdit>(*ld,u"Lacing peak diametrical build"_s);
            auto *why=named<QLineEdit>(*ld,u"Lacing build basis"_s);
            QLineEdit *offset=nullptr,*length=nullptr;QCheckBox *whole=nullptr;
            if(form)for(int i=0;i<form->rowCount();++i){
                auto *labelItem=form->itemAt(i,QFormLayout::LabelRole);auto *fieldItem=form->itemAt(i,QFormLayout::FieldRole);
                auto *label=labelItem?qobject_cast<QLabel *>(labelItem->widget()):nullptr;
                if(label&&fieldItem){if(label->text().startsWith(u"Offset ("))offset=qobject_cast<QLineEdit *>(fieldItem->widget());
                    if(label->text().startsWith(u"Coverage length ("))length=qobject_cast<QLineEdit *>(fieldItem->widget());}
            }
            for(auto *c:ld->findChildren<QCheckBox *>())if(c->text()==u"Whole branch")whole=c;
            if(!mat||!peak||!why||!offset||!length||!whole){ld->reject();return;}
            whole->setChecked(false);mat->setText(material);peak->setText(u"0.4"_s);why->setText(basis);
            offset->setText(u"50"_s);length->setText(u"60"_s);
            input=capture(ld,u"optional-lacing-input.png"_s);
            ld->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
            if(ld->isVisible())ld->reject();
        });
        add->click();
        auto *table=d->findChild<QTableWidget *>();
        added=input&&reviewChecks(*d)&&table&&table->rowCount()==3
            &&table->item(2,0)->text().contains(material)&&capture(d,u"optional-lacing-added.png"_s);
        if(added)d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();else d->reject();
    });
    manageButton->click();QVERIFY(added);
    QVERIFY(counts(0,0));QCOMPARE(current().protectionLayers.size(),size_t(1));
    const auto installed=current();QVERIFY(installed.extra.value(u"optionalTapeNotRequired").toBool());
    const auto &layer=installed.protectionLayers.front();
    QVERIFY(calc::isInstalledLacing(layer));QCOMPARE(layer.extra.value(u"installedLacingMaterial").toString(),material);
    QCOMPARE(layer.offsetMm,50.0);QCOMPARE(layer.lengthMm,std::optional(60.0));QVERIFY(!layer.fromNodeB);
    QCOMPARE(layer.extra.value(u"installedLacingPeakBuildMm").toDouble(),0.4);
    QCOMPARE(layer.extra.value(u"installedLacingBuildBasis").toString(),basis);
    QCOMPARE(bomCsv(),originalBom); // no implied spool length, no omitted-material line
    QVERIFY2(doc->saveAs(laced,&error),qPrintable(error));
    // Independently reopen, not just the current model, and inspect manager.
    QVERIFY(window.openFile(laced));selectBranch();QVERIFY(counts(0,0));QCOMPARE(current(),installed);
    QCOMPARE(bomCsv(),originalBom);
    const auto after=stack();
    const auto inside=calc::localProtectionDiameter(after,65,95),before=calc::localProtectionDiameter(after,10,40),
               beyond=calc::localProtectionDiameter(after,120,150);
    QVERIFY(inside.maximumMm&&inside.minimumMm&&before.maximumMm&&beyond.maximumMm);
    // Outside the interval: sqrt(5^2 + 4*1.02*(4.75+1.02)).
    // Inside: same minimum; maximum increases by exactly 0.4 mm.
    const double expected=std::sqrt(25+4*1.02*(4.75+1.02));
    QVERIFY(std::abs(*baseline.maximumMm-expected)<1e-9);
    QVERIFY(std::abs(*before.maximumMm-expected)<1e-9&&std::abs(*beyond.maximumMm-expected)<1e-9);
    QVERIFY(std::abs(*inside.maximumMm-expected-0.4)<1e-9&&std::abs(*inside.minimumMm-*baseline.minimumMm)<1e-9);
    QCOMPARE(after.layers.front().interval.startMm,50.0);QCOMPARE(after.layers.front().interval.endMm,110.0);
    qInfo()<<"Reopened local OD outside/inside/outside"<<*before.maximumMm<<*inside.maximumMm<<*beyond.maximumMm
        <<"minimum"<<*inside.minimumMm<<"no BOM material inferred";
    int warnings=0;for(const auto &problem:calc::findProblems(doc->model()->harness(),doc->model()->library()))
        if(problem.layerId==layer.id)warnings+=problem.message.count(u"Installed lacing peak build estimate."_s);
    QCOMPARE(warnings,0);
    bool reopened=false;manageButton=manage();QVERIFY(manageButton);
    QTimer::singleShot(0,&window,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *table=d->findChild<QTableWidget *>();QPushButton *edit=nullptr;
        for(auto *b:d->findChildren<QPushButton *>())if(b->text()==u"Edit")edit=b;
        if(!table||table->rowCount()!=3||!edit){d->reject();return;}
        table->selectRow(2);
        bool details=false;
        QTimer::singleShot(0,d,[&]{
            auto *ld=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!ld)return;
            auto *mat=named<QLineEdit>(*ld,u"Installed lacing material"_s);
            auto *peak=named<QLineEdit>(*ld,u"Lacing peak diametrical build"_s);
            auto *why=named<QLineEdit>(*ld,u"Lacing build basis"_s);
            details=mat&&peak&&why&&mat->text()==material&&parseLength(peak->text(),Units::Millimeters)==std::optional(0.4)
                &&why->text()==basis&&capture(ld,u"optional-lacing-reopened.png"_s);
            ld->reject();
        });
        edit->click();reopened=details&&reviewChecks(*d)&&table->item(2,0)->text().contains(material)
            &&capture(d,u"optional-lacing-reopened-manager.png"_s);d->reject();
    });
    manageButton->click();QVERIFY(reopened);
    QVERIFY(capture(dock,u"optional-lacing-problems.png"_s));
    qInfo()<<"Optional materials customer fixtures saved: start, tape reviewed, lacing saved.";
}

