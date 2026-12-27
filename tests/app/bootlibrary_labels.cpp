// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootLibraryTest.h"
#include "BootLibraryTestHelpers.h"

void TestBootLibrary::labelSizingActualDialogRoundTrip()
{
    const auto library=libraryStore::defaultLibrary();
    Document doc;doc.model()->setUserLibrary(library);
    auto h=testing::sample();h.info.units=Units::Millimeters;
    LayoutAccessory label;label.id=u"size-label"_s;label.kind=AccessoryKind::Label;label.segmentId=u"seg1"_s;
    label.offsetMm=150;label.text=u"Club racing Conn"_s;label.notes=u"Keep"_s;
    for(const auto &p:library.catalogParts){
        if(p.value(u"partNumber").toString()==u"18057"){label.partNumber=u"18057"_s;label.extra[u"catalogRef"]=catalogReference(p);}
        if(p.value(u"partNumber").toString()==u"NB17592001")label.coverSleevingId=catalogReference(p);
    }
    QVERIFY(!label.coverSleevingId.isEmpty()&&!label.partNumber.isEmpty());
    h.accessories={label};doc.model()->reset(h);
    const auto exercise=[&](Document &d,int step,bool accept){
        AccessoryPanel panel(&d);panel.setAccessory(label.id);
        QPushButton *button=nullptr;
        for(auto *b:panel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))button=b;
        if(!button)return false;
        bool checked=false;
        QTimer driver;driver.setInterval(10);
        QTimer deadline;deadline.setSingleShot(true);
        connect(&deadline,&QTimer::timeout,&panel,[&]{if(auto *m=qobject_cast<QDialog *>(QApplication::activeModalWidget()))m->reject();});
        connect(&driver,&QTimer::timeout,&panel,[&]{
            if(auto *message=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                if(message->findChild<QPushButton *>(u"applyLabelSettings"_s))message->findChild<QPushButton *>(u"applyLabelSettings"_s)->click();else message->reject();
                return;
            }
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto *printed=named<QLineEdit>(*dialog,u"Printed text length"_s);
            auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
            auto *factor=named<QDoubleSpinBox>(*dialog,u"Label multiplier"_s);
            auto *coverFactor=named<QDoubleSpinBox>(*dialog,u"Clear-cover multiplier"_s);
            auto *lm=named<QComboBox>(*dialog,u"Label length mode"_s);
            auto *cm=named<QComboBox>(*dialog,u"Cover length mode"_s);
            auto *manualLabel=named<QLineEdit>(*dialog,u"Manual finished label length"_s);
            auto *manualCover=named<QLineEdit>(*dialog,u"Manual finished cover length"_s);
            auto *finished=named<QLabel>(*dialog,u"Finished label length"_s);
            auto *cover=named<QLabel>(*dialog,u"Finished cover length"_s);
            auto *end=named<QLabel>(*dialog,u"Cover overhang per end"_s);
            auto *stock=named<QLabel>(*dialog,u"Label stock capacity"_s);
            auto *fit=named<QLabel>(*dialog,u"Independent cover fit status"_s);
            auto *ok=dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
            if(!printed||!source||!factor||!coverFactor||!lm||!cm||!manualLabel||!manualCover||!finished||!cover||!end||!stock||!fit){dialog->reject();return;}
            if(checked)return;
            driver.stop();
            // The existing measured-length regression explicitly selects
            // measured/manual instead of the new unsized font default.
            source->setCurrentIndex(1);
            const auto number=[](QLabel *v){return QLocale().toDouble(v->text().section(u' ',0,0));};
            bool valid=factor->value()==1.25&&coverFactor->value()==1.25;
            if(step==0){
                valid &= lm->currentIndex()==0&&cm->currentIndex()==0;
                printed->setText(u"-"_s);valid &= !ok->isEnabled();
                printed->setText(u"32"_s);
                valid &= number(finished)==40&&number(cover)==50&&number(end)==5;
                valid &= stock->text().contains(u"unknown"_s,Qt::CaseInsensitive)&&fit->text().contains(u"Unknown"_s,Qt::CaseInsensitive);
                if(const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");!out.isEmpty()&&accept){
                    QTest::qWait(30);
                    valid &= dialog->grab().save(QDir(out).filePath(u"label-sizing-1.10.png"_s));
                }
            }else if(step==1){
                valid &= lm->currentIndex()==0&&cm->currentIndex()==0&&number(finished)==40;
                printed->setText(u"40"_s);
                valid &= number(finished)==50&&number(cover)==62.5;
                lm->setCurrentIndex(1);manualLabel->setText(u"60"_s);
                valid &= number(cover)==75;
                cm->setCurrentIndex(1);manualCover->setText(u"59"_s);
                valid &= !ok->isEnabled();
                manualCover->setText(u"85"_s);
                valid &= number(finished)==60&&number(cover)==85;
            }else if(step==2){
                valid &= lm->currentIndex()==1&&cm->currentIndex()==1&&number(finished)==60&&number(cover)==85;
                printed->setText(u"45"_s);valid &= number(finished)==60&&number(cover)==85;
            }else if(step==3){
                printed->setText(u"2"_s);
                valid &= lm->currentIndex()==0&&cm->currentIndex()==0&&number(finished)==2.5&&number(cover)==3.125&&number(end)==0.3125;
                printed->setText(u"12"_s);
                valid &= !ok->isEnabled();
                printed->setText(u"2"_s);
            }else if(step==4){
                valid &= lm->currentIndex()==1&&cm->currentIndex()==1&&number(finished)==40&&number(cover)==50;
                printed->setText(u"36"_s);valid &= number(finished)==40&&number(cover)==50;
                lm->setCurrentIndex(0);cm->setCurrentIndex(0);
                valid &= number(finished)==45&&number(cover)==56.25;
            }else if(step==5){
                auto *projectLabel=named<QDoubleSpinBox>(*dialog,u"Project label multiplier"_s);
                auto *projectCover=named<QDoubleSpinBox>(*dialog,u"Project clear-cover multiplier"_s);
                auto *useDefault=named<QCheckBox>(*dialog,u"Use project label multiplier"_s);
                if(!projectLabel||!projectCover||!useDefault){dialog->reject();return;}
                printed->setText(u"32"_s);
                projectLabel->setValue(1.5);projectCover->setValue(1.5);
                valid &= factor->value()==1.5&&coverFactor->value()==1.5&&number(finished)==48&&number(cover)==72;
                useDefault->setChecked(false);factor->setValue(1.125);
                valid &= number(finished)==36&&number(cover)==54;
            }else if(step==6){
                valid=factor->value()==1.125&&coverFactor->value()==1.5&&lm->currentIndex()==0&&cm->currentIndex()==0;
                valid &= number(finished)==36&&number(cover)==54;
                printed->setText(u"48"_s);valid &= number(finished)==54&&number(cover)==81;
            }
            checked=valid&&ok->isEnabled();
            driver.stop();
            if(accept&&checked){QTimer confirm;confirm.setInterval(10);
                connect(&confirm,&QTimer::timeout,&panel,[&]{if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))if(auto *yes=m->findChild<QPushButton *>(u"applyLabelSettings"_s))yes->click();});
                confirm.start();ok->click();confirm.stop();
            }else dialog->reject();
        });
        deadline.start(8000);driver.start();button->click();driver.stop();deadline.stop();return checked;
    };
    QVERIFY(exercise(doc,0,false));QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),label);
    QVERIFY(exercise(doc,0,true));
    auto sized=*doc.model()->find<LayoutAccessory>(label.id);
    QCOMPARE(sized.coverLengthMm,50.0);QCOMPARE(sized.partNumber,label.partNumber);QCOMPARE(sized.notes,label.notes);
    QVERIFY(calc::labelSizingState(sized).labelAutomatic&&calc::labelSizingState(sized).coverAutomatic);
    doc.undoStack()->undo();QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),label);
    doc.undoStack()->redo();QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),sized);
    QTemporaryDir temp;QVERIFY(temp.isValid());QString error;
    const auto path=temp.filePath(u"label.tbh"_s);
    QVERIFY2(doc.saveAs(path,&error),qPrintable(error));
    Document reopened;reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(path,&error),qPrintable(error));
    QCOMPARE(*reopened.model()->find<LayoutAccessory>(label.id),sized);
    QVERIFY(exercise(reopened,1,true));
    auto manual=*reopened.model()->find<LayoutAccessory>(label.id);
    QCOMPARE(manual.coverLengthMm,85.0);
    QVERIFY(!calc::labelSizingState(manual).labelAutomatic&&!calc::labelSizingState(manual).coverAutomatic);
    QVERIFY2(reopened.saveAs(path,&error),qPrintable(error));
    Document again;again.model()->setUserLibrary({});
    QVERIFY2(again.open(path,&error),qPrintable(error));
    QCOMPARE(*again.model()->find<LayoutAccessory>(label.id),manual);
    QVERIFY(exercise(again,2,false));QCOMPARE(*again.model()->find<LayoutAccessory>(label.id),manual);
    Document imperial;imperial.model()->setUserLibrary(library);
    auto inches=h;inches.info.units=Units::Inches;imperial.model()->reset(inches);
    QVERIFY(exercise(imperial,3,true));
    QVERIFY(std::abs(imperial.model()->find<LayoutAccessory>(label.id)->coverLengthMm-3.125*25.4)<1e-9);
    Document legacy;legacy.model()->setUserLibrary(library);
    auto legacyHarness=h;auto legacyLabel=sized;
    auto oldInfo=legacyLabel.extra.value(u"labelSizing").toObject();
    oldInfo.remove(u"labelMode");oldInfo.remove(u"coverMode");legacyLabel.extra[u"labelSizing"]=oldInfo;
    legacyHarness.accessories={legacyLabel};legacy.model()->reset(legacyHarness);
    QVERIFY(exercise(legacy,4,false));QCOMPARE(*legacy.model()->find<LayoutAccessory>(label.id),legacyLabel);
    QVERIFY(exercise(legacy,4,true));
    QCOMPARE(legacy.model()->find<LayoutAccessory>(label.id)->coverLengthMm,56.25);

    Document defaultsDoc;defaultsDoc.model()->setUserLibrary(library);
    auto multi=h;
    auto dependent=sized;dependent.id=u"dependent"_s;dependent.offsetMm=75;
    auto legacyOther=legacyLabel;legacyOther.id=u"legacy"_s;legacyOther.offsetMm=225;
    auto overrideOther=sized;overrideOther.id=u"override"_s;overrideOther.offsetMm=225;
    auto overrideInfo=overrideOther.extra.value(u"labelSizing").toObject();
    overrideInfo[u"labelMultiplier"]=1.25;overrideInfo[u"coverMultiplier"]=1.25;
    overrideOther.extra[u"labelSizing"]=overrideInfo;
    multi.accessories={label,dependent,legacyOther,overrideOther};defaultsDoc.model()->reset(multi);
    QVERIFY(exercise(defaultsDoc,5,true));
    QCOMPARE(calc::labelSizingDefaults(defaultsDoc.model()->harness().settings),(calc::LabelSizingFactors{1.5,1.5}));
    QCOMPARE(defaultsDoc.model()->find<LayoutAccessory>(dependent.id)->coverLengthMm,72.0);
    QCOMPARE(*defaultsDoc.model()->find<LayoutAccessory>(legacyOther.id),legacyOther);
    QCOMPARE(*defaultsDoc.model()->find<LayoutAccessory>(overrideOther.id),overrideOther);
    const auto updated=*defaultsDoc.model()->find<LayoutAccessory>(label.id);
    QCOMPARE(updated.coverLengthMm,54.0);
    QCOMPARE(calc::labelSizingState(updated).labelFactor,std::optional(1.125));
    defaultsDoc.undoStack()->undo();QCOMPARE(defaultsDoc.model()->harness().accessories,multi.accessories);
    QCOMPARE(calc::labelSizingDefaults(defaultsDoc.model()->harness().settings),calc::LabelSizingFactors{});
    defaultsDoc.undoStack()->redo();
    const auto defaultsPath=temp.filePath(u"defaults.tbh"_s);
    QVERIFY2(defaultsDoc.saveAs(defaultsPath,&error),qPrintable(error));
    Document defaultsReopened;defaultsReopened.model()->setUserLibrary({});
    QVERIFY2(defaultsReopened.open(defaultsPath,&error),qPrintable(error));
    QVERIFY(exercise(defaultsReopened,6,false));
    AccessoryPanel sidebar(&defaultsReopened);sidebar.setAccessory(label.id);
    QVERIFY(!named<QLineEdit>(sidebar,u"Cover length"_s));
    auto *part=named<QLineEdit>(sidebar,u"Accessory part number"_s);
    QVERIFY(part);part->setText(u"OTHER-STOCK"_s);emit part->editingFinished();
    const auto sidebarState=calc::labelSizingState(*defaultsReopened.model()->find<LayoutAccessory>(label.id));
    QVERIFY(sidebarState.coverAutomatic&&sidebarState.labelAutomatic);
    QCOMPARE(sidebarState.coverMm,std::optional(54.0));
}


void TestBootLibrary::labelSizingBoundedCorrections()
{
    auto library=libraryStore::defaultLibrary();
    QString coverRef,stockRef;
    for(const auto &part:library.catalogParts){
        if(part.value(u"partNumber").toString()==u"NB17592001")coverRef=catalogReference(part);
        if(part.value(u"partNumber").toString()==u"0173830001")stockRef=catalogReference(part);
    }
    QVERIFY(!coverRef.isEmpty()&&!stockRef.isEmpty());
    Document doc;doc.model()->setUserLibrary(library);
    auto h=testing::sample();h.info.units=Units::Inches;
    h.wires.clear(); // isolated measured fit: no derived underlay to disagree
    LayoutAccessory fresh;fresh.id=u"cr112-label"_s;fresh.kind=AccessoryKind::Label;fresh.segmentId=u"seg1"_s;
    fresh.offsetMm=150;fresh.text=u"This\nis the\narea"_s;fresh.partNumber=u"0173830001"_s;fresh.extra[u"catalogRef"]=stockRef;
    h.accessories={fresh};doc.model()->reset(h);
    const auto before=doc.model()->harness();
    const int undoBefore=doc.undoStack()->count();
    AccessoryPanel panel(&doc);panel.setAccessory(fresh.id);
    QPushButton *sizeButton=nullptr;
    for(auto *b:panel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))sizeButton=b;
    QVERIFY(sizeButton&&!named<QLineEdit>(panel,u"Cover length"_s));
    bool checked=false;double expectedWidth=0;
    const QString screenshotDir=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
    QTimer::singleShot(0,&panel,[&]{
        auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *tabs=dialog->findChild<QTabWidget *>();
        auto *parts=named<QComboBox>(*dialog,u"Clear heat-shrink part"_s);
        auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
        auto *lm=named<QComboBox>(*dialog,u"Label length mode"_s);
        auto *cm=named<QComboBox>(*dialog,u"Cover length mode"_s);
        auto *font=named<QComboBox>(*dialog,u"Font"_s);
        auto *points=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
        auto *manual=named<QLineEdit>(*dialog,u"Manual finished label length"_s);
        auto *finished=named<QLabel>(*dialog,u"Finished label length"_s);
        auto *finishedCover=named<QLabel>(*dialog,u"Finished cover length"_s);
        auto *warning=named<QLabel>(*dialog,u"Label sizing validation"_s);
        auto *badge=named<QLabel>(*dialog,u"Independent cover fit status"_s);
        auto *stock=named<QLabel>(*dialog,u"Label stock capacity"_s);
        auto *max=named<QLineEdit>(*dialog,u"Measured maximum OD over label"_s);
        auto *min=named<QLineEdit>(*dialog,u"Measured minimum OD at cover ends"_s);
        auto *clearance=named<QLineEdit>(*dialog,u"Maximum OD tube must pass"_s);
        auto *temp=named<QLineEdit>(*dialog,u"Expected service temperature"_s);
        auto *build=named<QLineEdit>(*dialog,u"Maximum radial label build including overlap"_s);
        auto *ok=dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        if(!tabs||!parts||!source||!lm||!cm||!font||!points||!manual||!finished||!finishedCover||!warning||!badge||!stock||!max||!min||!clearance||!temp||!build){dialog->reject();return;}
        auto *lengthScroll=qobject_cast<QScrollArea *>(tabs->widget(0));
        auto *fitScroll=qobject_cast<QScrollArea *>(tabs->widget(1));
        if(!lengthScroll||!fitScroll){dialog->reject();return;}
        bool valid=true;
        const auto check=[&](bool result,const char *step){
            if(!result)qWarning()<<"CR112 dialog check failed:"<<step;
            valid &= result;
        };
        check(lengthScroll->isAncestorOf(parts)&&fitScroll->isAncestorOf(max)&&fitScroll->isAncestorOf(min)&&fitScroll->isAncestorOf(clearance)&&fitScroll->isAncestorOf(temp)&&fitScroll->isAncestorOf(build),"tab ownership");
        check(tabs->currentIndex()==0&&source->currentIndex()==0&&lm->currentIndex()==0&&cm->currentIndex()==0&&parts->currentData().toString().isEmpty(),"fresh modes");
        check(parts->findData(coverRef)>=0&&badge->text().contains(u"no cover fit check applies"_s),"unassigned cover");
        const auto number=[](QLabel *v){return QLocale().toDouble(v->text().section(u' ',0,0));};
        const auto checkAutomatic=[&]{
            const auto measured=suggestLabelText(fresh.text,font->currentData().toString(),points->value());
            expectedWidth=measured.sizeMm.width();
            return measured.usable&&std::abs(number(finished)-expectedWidth/25.4*1.25)<1e-5
                &&std::abs(number(finishedCover)-expectedWidth/25.4*1.25*1.25)<1e-5;
        };
        check(checkAutomatic(),"initial font calculation");const double initial=expectedWidth;
        points->setValue(15);check(checkAutomatic()&&expectedWidth>initial,"updated font calculation");
        // Screenshot-like near boundary: 0.00084 mm (~0.000033 in) below
        // current font-derived width, then a substantial mismatch.
        lm->setCurrentIndex(1);
        manual->setText(QLocale().toString((expectedWidth-0.00084)/25.4,'g',17));
        check(!ok->isEnabled()&&warning->text().contains(u"The text is longer than the fixed label length"_s)
            &&warning->text().contains(u"Required text length:"_s)&&warning->text().contains(u"available fixed label length:"_s)
            &&warning->text().contains(u"along the harness"_s)&&!warning->text().contains(u"circumference"_s),"near-equal axial warning");
        const QString nearWarning=warning->text();
        manual->setText(QLocale().toString(expectedWidth/25.4/2,'g',17));
        check(!ok->isEnabled()&&warning->text()!=nearWarning&&warning->text().contains(u"fixed label length"_s),"short manual length warning");
        manual->setText(QLocale().toString((expectedWidth-0.00084)/25.4,'g',17));
        if(!screenshotDir.isEmpty()){
            lengthScroll->ensureWidgetVisible(warning);QTest::qWait(30);
            valid &= dialog->grab().save(QDir(screenshotDir).filePath(u"label-axial-warning-1.12.png"_s));
        }
        lm->setCurrentIndex(0);check(ok->isEnabled()&&manual->text().isEmpty()&&checkAutomatic(),"return to Automatic");
        // A confirmation has its own nested event loop. Back retains all
        // draft state and does not push a command.
        const auto confirm=[&](const QString &expectedCover,const QString &reason,bool apply,const QString &image=QString()){
            if(!ok->isEnabled())return false;
            bool observed=false;
            QTimer driver;driver.setSingleShot(true);
            connect(&driver,&QTimer::timeout,dialog,[&]{
                auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                if(!box)return;
                auto *yes=box->findChild<QPushButton *>(u"applyLabelSettings"_s);
                auto *back=box->findChild<QPushButton *>(u"backToLabelEdit"_s);
                // QMessageBox ignores the window title on macOS by design.
                // Assert the visible question text on every platform.
                // https://doc.qt.io/qt-6/qmessagebox.html#setWindowTitle
                observed=yes&&back&&box->text()==u"Apply label and cover settings?"&&yes->text()==u"Apply settings"&&back->text()==u"Back to edit"
                    &&box->informativeText().contains(expectedCover)&&box->informativeText().contains(reason)
                    &&!box->informativeText().contains(u"Unknown or incompatible fits remain"_s);
#ifndef Q_OS_MACOS
                observed &= box->windowTitle()==u"Apply label and cover settings?";
#endif
                if(!observed)qWarning()<<"Confirmation content mismatch:"<<box->windowTitle()<<box->text()<<box->informativeText()
                    <<(yes?yes->text():QStringLiteral("missing Apply"))<<(back?back->text():QStringLiteral("missing Back"));
                if(!image.isEmpty()&&observed){QTest::qWait(20);observed &= box->grab().save(QDir(screenshotDir).filePath(image));}
                if(yes&&back)(apply&&observed?yes:back)->click();else box->reject();
            });
            driver.start(0);ok->click();driver.stop();
            if(!apply){
                const bool retained=dialog->isVisible()&&doc.model()->harness()==before&&doc.undoStack()->count()==undoBefore;
                if(!retained)qWarning()<<"Back draft/document mismatch:"<<dialog->isVisible()<<doc.undoStack()->count()<<undoBefore;
                observed &= retained;
            }
            return observed;
        };
        check(confirm(u"None (unassigned)"_s,u"no cover fit check applies"_s,false),"unassigned confirmation and Back");
        parts->setCurrentIndex(parts->findData(coverRef));emit parts->activated(parts->currentIndex());
        check(parts->currentData().toString()==coverRef&&badge->text().contains(u"NB17592001"_s)&&badge->text().contains(u"Unknown"_s),"exact selection and unknown fit");
        check(confirm(u"NB17592001"_s,u"Unknown:"_s,false),"unknown confirmation and Back");
        // Both supported sizes fit horizontally. Tab changes and live
        // measurements must retain exact selected identity.
        dialog->resize(650,600);tabs->setCurrentIndex(1);QTest::qWait(30);
        check(fitScroll->horizontalScrollBar()->maximum()==0&&max->isVisible()&&parts->currentData().toString()==coverRef,"Fit details at narrow size");
        // Verify complete caption geometry as well as absence of horizontal
        // scrolling; inspecting first Windows screenshots caught clipped
        // second lines in side-by-side wrapped captions.
        auto *form=qobject_cast<QFormLayout *>(fitScroll->widget()->layout());
        check(form!=nullptr,"Fit details form");
        if(form)for(auto *field:{build,max,min,clearance,temp}){
            auto *caption=qobject_cast<QLabel *>(form->labelForField(field));
            // Use the actual QLabel's layout metrics (including rounding,
            // mnemonics and style margins), rather than a separate font
            // advance/height estimate that varies by platform style.
            const bool fits=caption&&caption->width()>=caption->sizeHint().width()
                &&caption->height()>=caption->sizeHint().height();
            if(!fits&&caption)qWarning()<<caption->text()<<caption->size()<<caption->sizeHint();
            check(fits,"unclipped Fit details caption");
        }
        const auto inches=[](double mm){return QLocale().toString(mm/25.4,'g',17);};
        max->setText(inches(12));min->setText(inches(10));clearance->setText(inches(13));temp->setText(u"25"_s);
        auto *slide=named<QLineEdit>(*dialog,u"Documented diametrical slide allowance"_s);
        auto *grip=named<QLineEdit>(*dialog,u"Documented diametrical grip allowance"_s);
        QCheckBox *process=nullptr;for(auto *c:dialog->findChildren<QCheckBox *>())if(c->text().startsWith(u"Installation process reviewed"_s))process=c;
        if(!slide||!grip||!process){dialog->reject();return;}
        slide->setText(inches(0.25));grip->setText(inches(0.25));process->setChecked(true);
        check(parts->currentData().toString()==coverRef,"measurements retain exact cover");
        if(!screenshotDir.isEmpty()){
            fitScroll->verticalScrollBar()->setValue(0);QTest::qWait(30);
            valid &= dialog->grab().save(QDir(screenshotDir).filePath(u"label-fit-details-1.12.png"_s));
        }
        tabs->setCurrentIndex(0);lengthScroll->ensureWidgetVisible(parts);QTest::qWait(30);
        check(lengthScroll->horizontalScrollBar()->maximum()==0&&parts->currentData().toString()==coverRef
            &&badge->text().contains(u"Documented sizing checks pass"_s),"Lengths at narrow size and documented fit");
        if(!screenshotDir.isEmpty()){
            QTest::qWait(30);valid &= dialog->grab().save(QDir(screenshotDir).filePath(u"label-cover-lengths-1.12.png"_s));
        }
        check(confirm(u"NB17592001"_s,u"Documented sizing checks pass"_s,false),"documented fit confirmation and Back");
        clearance->setText(inches(25));
        check(badge->text().contains(u"Outside guaranteed sizing window"_s),"incompatible cover fit");
        check(confirm(u"NB17592001"_s,u"Outside guaranteed sizing window"_s,false,
            screenshotDir.isEmpty()?QString():u"label-apply-back-1.12.png"_s),"incompatible confirmation and Back");
        clearance->setText(inches(13));
        checked=valid&&ok->isEnabled();
        if(checked){
            checked=confirm(u"NB17592001"_s,u"Documented sizing checks pass"_s,true);
            if(!checked)qWarning()<<"CR112 dialog check failed: Apply settings confirmation";
        }
        if(!ok->isEnabled())qWarning()<<"CR112 dialog check failed: final lengths or fit inputs invalid"<<warning->text()<<badge->text();
        if(dialog->isVisible()){checked=false;dialog->reject();}
    });
    sizeButton->click();QVERIFY(checked);
    const auto applied=*doc.model()->find<LayoutAccessory>(fresh.id);
    const auto state=calc::labelSizingState(applied);
    QVERIFY(state.labelAutomatic&&state.coverAutomatic&&state.printedMm);
    QCOMPARE(applied.coverSleevingId,coverRef);
    QCOMPARE(*state.printedMm,expectedWidth);
    QCOMPARE(applied.coverLengthMm,expectedWidth*1.25*1.25);
    QCOMPARE(doc.undoStack()->count(),undoBefore+1);
    doc.undoStack()->undo();QCOMPARE(doc.model()->harness(),before);
    doc.undoStack()->redo();QCOMPARE(*doc.model()->find<LayoutAccessory>(fresh.id),applied);
    QTemporaryDir tempDir;QVERIFY(tempDir.isValid());QString error;
    auto path=tempDir.filePath(u"cr112.tbh"_s);
    QVERIFY2(doc.saveAs(path,&error),qPrintable(error));
    Document reopened;reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(path,&error),qPrintable(error));
    QCOMPARE(*reopened.model()->find<LayoutAccessory>(fresh.id),applied);
    AccessoryPanel again(&reopened);again.setAccessory(fresh.id);
    QPushButton *againButton=nullptr;
    for(auto *b:again.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))againButton=b;
    QVERIFY(againButton);
    bool retained=false;
    QTimer::singleShot(0,&again,[&]{
        auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *parts=named<QComboBox>(*dialog,u"Clear heat-shrink part"_s);
        auto *lm=named<QComboBox>(*dialog,u"Label length mode"_s);
        auto *cm=named<QComboBox>(*dialog,u"Cover length mode"_s);
        auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
        auto *points=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
        auto *cover=named<QLabel>(*dialog,u"Finished cover length"_s);
        if(parts&&lm&&cm&&source&&points&&cover){
            retained=parts->currentData().toString()==coverRef&&lm->currentIndex()==0&&cm->currentIndex()==0&&source->currentIndex()==0&&points->value()==15;
            const auto old=cover->text();points->setValue(16);retained &= cover->text()!=old&&parts->currentData().toString()==coverRef;
        }
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
    });
    againButton->click();QVERIFY(retained);
    QCOMPARE(*reopened.model()->find<LayoutAccessory>(fresh.id),applied);

    // Synthetic test-only stock to exercise the known-width path; no
    // manufacturer capacity is invented in the shipped catalog.
    QJsonObject fixture{{u"schemaVersion"_s,1},{u"category"_s,u"labels-markers"_s},{u"type"_s,u"marker"_s},
        {u"manufacturer"_s,u"Test fixture"_s},{u"partNumber"_s,u"TEST-STOCK"_s},{u"verification"_s,u"reviewed"_s},
        {u"printableLengthMm"_s,100},{u"printableWidthMm"_s,1}};
    library.catalogParts.push_back(fixture);
    Document stockDoc;stockDoc.model()->setUserLibrary(library);
    auto stockHarness=h;stockHarness.accessories.front().partNumber=u"TEST-STOCK"_s;
    stockHarness.accessories.front().extra[u"catalogRef"]=catalogReference(fixture);
    stockDoc.model()->reset(stockHarness);
    AccessoryPanel stockPanel(&stockDoc);stockPanel.setAccessory(fresh.id);
    QPushButton *stockButton=nullptr;
    for(auto *b:stockPanel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))stockButton=b;
    QVERIFY(stockButton);
    bool distinct=false;
    QTimer::singleShot(0,&stockPanel,[&]{
        auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!dialog)return;
        auto *stock=named<QLabel>(*dialog,u"Label stock capacity"_s);
        auto *warning=named<QLabel>(*dialog,u"Label sizing validation"_s);
        distinct=stock&&warning&&stock->text().contains(u"TEST-STOCK"_s)
            &&warning->text().contains(u"TEXT EXCEEDS THE PRINTABLE HEIGHT OF THIS LABEL."_s);
        dialog->reject();
    });
    stockButton->click();QVERIFY(distinct);
}


void TestBootLibrary::labelFontHardLines()
{
    const auto width=[](const QString &text,double pt=12){return suggestLabelText(text,u"Arial"_s,pt);};
    const auto wide=width(u"WWW"_s),narrow=width(u"iii"_s);
    QVERIFY(wide.usable&&narrow.usable);QVERIFY(wide.sizeMm.width()>narrow.sizeMm.width());
    const auto stacked=width(u"WWW\niii"_s);
    QVERIFY(stacked.usable);QCOMPARE(stacked.sizeMm.width(),wide.sizeMm.width());
    QVERIFY(stacked.sizeMm.height()>wide.sizeMm.height());
    const auto blanks=width(u"WWW\n\niii\n"_s);
    QCOMPARE(blanks.sizeMm.width(),wide.sizeMm.width());
    QVERIFY(blanks.sizeMm.height()>stacked.sizeMm.height());
    // Actual proportional metrics are platform-font dependent. Doubling the
    // physical point size should double width/height (allow font rounding).
    const auto doubled=width(u"WWW\n\niii\n"_s,24);
    QVERIFY(std::abs(doubled.sizeMm.width()/blanks.sizeMm.width()-2)<0.03);
    QVERIFY(std::abs(doubled.sizeMm.height()/blanks.sizeMm.height()-2)<0.03);
    QVERIFY(width(u"WWW   "_s).sizeMm.width()>wide.sizeMm.width());
    QVERIFY(width(u"A\tB"_s).usable);
    const auto literal=width(u"<&> \\ \"quoted\""_s);QVERIFY(literal.usable&&!literal.preview.isNull());
    QVERIFY(!width(u"  \n\t"_s).usable);QVERIFY(!width(u"word"_s,0).usable);
    const auto missing=suggestLabelText(u"ABC"_s,u"Nonexistent test font 97db"_s,12);
    QVERIFY(missing.usable&&missing.resolvedFamily!=u"Nonexistent test font 97db");
    const auto unavailable=width(QString::fromUcs4(U"A\U0010ffff"));
    QVERIFY(unavailable.missingGlyphs&&!unavailable.usable);
    QCOMPARE(normalizeLabelText(u" A \r\n\rB\r\n"_s),u" A \n\nB\n"_s);
    const auto example=width(u"This is\nFor Wrap\nAround Text"_s);
    QVERIFY(example.usable);
    // One physical axis is the maximum of three independently shaped lines,
    // never the sum. The other includes every baseline row.
    const auto line1=width(u"This is"_s),line2=width(u"For Wrap"_s),line3=width(u"Around Text"_s);
    QCOMPARE(example.sizeMm.width(),std::max({line1.sizeMm.width(),line2.sizeMm.width(),line3.sizeMm.width()}));
    QVERIFY(std::abs(example.sizeMm.height()-(line1.sizeMm.height()+line2.sizeMm.height()+line3.sizeMm.height()))<1e-8);
    if(const auto path=qEnvironmentVariable("TBH_FONT_METRICS_FILE");!path.isEmpty()){
        QFile file(path);QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray bytes=QStringLiteral("%1;%2;%3\n").arg(example.resolvedFamily).arg(example.sizeMm.width(),0,'g',17).arg(example.sizeMm.height(),0,'g',17).toUtf8();
        QCOMPARE(file.write(bytes),bytes.size());
    }
}


void TestBootLibrary::multilineLabelEditorAndOutputs()
{
    const auto lib=libraryStore::defaultLibrary();
    Document doc;doc.model()->setUserLibrary(lib);
    auto h=testing::sample();h.info.units=Units::Millimeters;
    LayoutAccessory label;
    label.id=u"multiline-label"_s;label.kind=AccessoryKind::Label;label.segmentId=u"seg1"_s;
    label.offsetMm=150;label.partNumber=u"LBL-LINES"_s;label.notes=u"keep notes"_s;
    for(const auto &p:lib.catalogParts)if(p.value(u"partNumber").toString()==u"NB17592001")label.coverSleevingId=catalogReference(p);
    QVERIFY(!label.coverSleevingId.isEmpty());
    // Actual drawing/PDF fixture: spread scene positions without changing
    // any physical segment lengths, so the tag is not stacked at the origin.
    for(size_t i=0;i<h.layoutNodes.size();++i)
        h.layoutNodes[i].position=QPointF(500+qreal(i%3)*1500,500+qreal(i/3)*1500);
    h.accessories={label};doc.model()->reset(h);
    AccessoryPanel panel(&doc);panel.setAccessory(label.id);panel.resize(360,550);panel.show();panel.activateWindow();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));
    auto *sidebar=named<LabelTextEdit>(panel,u"Label text"_s);
    auto *coverSelector=named<QComboBox>(panel,u"Label cover"_s);
    QVERIFY(sidebar&&coverSelector&&!named<QLineEdit>(panel,u"Cover length"_s));
    QPushButton *sizeButton=nullptr;
    for(auto *b:panel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))sizeButton=b;
    QVERIFY(sizeButton);
    sidebar->setFocus();
    QTest::keyClicks(sidebar,u"This is"_s);QTest::keyClick(sidebar,Qt::Key_Return);
    QTest::keyClicks(sidebar,u"For Wrap"_s);QTest::keyClick(sidebar,Qt::Key_Enter,Qt::KeypadModifier);
    QTest::keyClicks(sidebar,u"Around Text"_s);
    const QString three=u"This is\nFor Wrap\nAround Text"_s;
    QCOMPARE(sidebar->labelText(),three);QVERIFY(sidebar->hasFocus());
    QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->text,QString());
    sidebar->undo();QVERIFY(sidebar->labelText()!=three);
    sidebar->redo();QCOMPARE(sidebar->labelText(),three);
    QTest::keyClick(sidebar,Qt::Key_Tab);QVERIFY(!sidebar->hasFocus());
    QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->text,three);
    if(auto *focus=QApplication::focusWidget())QTest::keyClick(focus,Qt::Key_Backtab,Qt::ShiftModifier);
    QVERIFY(sidebar->hasFocus());
    const auto before=*doc.model()->find<LayoutAccessory>(label.id);
    const int undoBefore=doc.undoStack()->count();
    bool checked=false;
    // Open actual sizing dialog. Return/keypad Enter insert hard lines, do
    // not apply; escape cancels only the dialog draft.
    QTimer::singleShot(0,&panel,[&]{
        auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *edit=named<LabelTextEdit>(*dialog,u"Label text"_s);
        auto *font=named<QComboBox>(*dialog,u"Font"_s);
        auto *size=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
        auto *width=named<QLabel>(*dialog,u"Suggested printed text length"_s);
        auto *height=named<QLabel>(*dialog,u"Suggested text block height"_s);
        auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
        if(edit&&font&&size&&width&&height&&source){
            const bool defaults=edit->labelText()==three&&font->currentData().toString()==u"Arial"&&size->value()==12&&source->currentIndex()==0;
            const auto initialWidth=width->text(),initialHeight=height->text();
            dialog->activateWindow();QTest::qWait(20);
            QTest::mouseClick(edit->viewport(),Qt::LeftButton);
            edit->setFocus();edit->moveCursor(QTextCursor::End);QCoreApplication::processEvents();
            QTest::keyClick(edit,Qt::Key_Return);QTest::keyClick(edit,Qt::Key_Enter,Qt::KeypadModifier);
            const bool enter=edit->hasFocus()&&edit->labelText()==three+u"\n\n"_s&&QApplication::activeModalWidget()==dialog;
            const bool dimensions=width->text()==initialWidth&&height->text()!=initialHeight;
            dialog->resize(700,600);QCoreApplication::processEvents();const bool resize=width->text()==initialWidth;
            QTest::keyClick(edit,Qt::Key_Tab);QCoreApplication::processEvents();const bool tab=!edit->hasFocus();
            if(auto *focus=QApplication::focusWidget())QTest::keyClick(focus,Qt::Key_Backtab,Qt::ShiftModifier);
            QCoreApplication::processEvents();const bool backtab=edit->hasFocus();
            QTest::keyClick(edit,Qt::Key_Escape);
            const bool escape=!dialog->isVisible();
            checked=defaults&&enter&&dimensions&&resize&&tab&&backtab&&escape;
            qInfo()<<"multiline dialog keyboard checks"<<defaults<<enter<<dimensions<<resize<<tab<<backtab<<escape;
            if(escape)return;
        }
        dialog->reject();
    });
    sizeButton->click();QVERIFY(checked);
    QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),before);
    QCOMPARE(doc.undoStack()->count(),undoBefore);

    const QString pasted=u" A<&>\\,\t \r\n\r\nB \"q\" \r\n"_s;
    const QString exact=normalizeLabelText(pasted);
    checked=false;
    QTimer driver;driver.setInterval(10);
    connect(&driver,&QTimer::timeout,&panel,[&]{
        if(auto *message=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
            if(auto *yes=message->findChild<QPushButton *>(u"applyLabelSettings"_s))yes->click();else message->reject();
            return;
        }
        auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if(!dialog||checked)return;
        auto *edit=named<LabelTextEdit>(*dialog,u"Label text"_s);
        auto *font=named<QComboBox>(*dialog,u"Font"_s);
        auto *size=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
        auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
        auto *printed=named<QLineEdit>(*dialog,u"Printed text length"_s);
        auto *width=named<QLabel>(*dialog,u"Suggested printed text length"_s);
        auto *height=named<QLabel>(*dialog,u"Suggested text block height"_s);
        auto *finished=named<QLabel>(*dialog,u"Finished label length"_s);
        auto *cover=named<QLabel>(*dialog,u"Finished cover length"_s);
        auto *stock=named<QLabel>(*dialog,u"Label stock capacity"_s);
        auto *ok=dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        if(!edit||!font||!size||!source||!printed||!width||!height||!finished||!cover||!stock){dialog->reject();return;}
        // Clipboard paste exercises CRLF normalization, tabs, literal
        // punctuation, leading/trailing spaces and trailing blank line.
        edit->selectAll();QApplication::clipboard()->setText(pasted);edit->paste();
        bool valid=edit->labelText()==exact;
        const auto initial=width->text();size->setValue(18);valid &= width->text()!=initial;
        const int initialFont=font->currentIndex();
        bool alternate=false;
        for(int i=0;i<font->count();++i){
            if(i==initialFont)continue;
            const auto candidate=suggestLabelText(exact,font->itemData(i).toString(),18);
            if(candidate.usable&&std::abs(candidate.sizeMm.width()-suggestLabelText(exact,font->currentData().toString(),18).sizeMm.width())>0.01){
                const auto oldWidth=width->text();font->setCurrentIndex(i);
                alternate=width->text()!=oldWidth;break;
            }
        }
        valid &= alternate;
        font->setCurrentIndex(initialFont);
        source->setCurrentIndex(1);printed->setText(u"32"_s);size->setValue(15);
        valid &= printed->text()==u"32"&&finished->text().startsWith(u"40 "_s)&&cover->text().startsWith(u"50 "_s);
        source->setCurrentIndex(0);const auto suggestion=suggestLabelText(exact,font->currentData().toString(),size->value());
        valid &= suggestion.usable&&std::abs(QLocale().toDouble(printed->text())-suggestion.sizeMm.width())<0.0001&&stock->text().contains(u"wrap"_s,Qt::CaseInsensitive);
        source->setCurrentIndex(1);valid &= printed->text()==u"32";
        source->setCurrentIndex(0);
        checked=valid&&ok->isEnabled();
        driver.stop();
        if(!checked){dialog->reject();return;}
        // A second timer is needed while OK enters the nested
        // confirmation event loop; the current timer cannot reenter.
        QTimer confirm;confirm.setInterval(10);
        connect(&confirm,&QTimer::timeout,&panel,[&]{
            if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                if(auto *yes=m->findChild<QPushButton *>(u"applyLabelSettings"_s))yes->click();
        });
        confirm.start();ok->click();confirm.stop();
        if(dialog->isVisible()){checked=false;dialog->reject();}
    });
    QTimer timeout;timeout.setSingleShot(true);
    connect(&timeout,&QTimer::timeout,&panel,[&]{if(auto *m=qobject_cast<QDialog *>(QApplication::activeModalWidget()))m->reject();});
    timeout.start(10000);driver.start();sizeButton->click();driver.stop();timeout.stop();
    QVERIFY(checked);
    const auto applied=*doc.model()->find<LayoutAccessory>(label.id);
    QCOMPARE(applied.text,exact);QCOMPARE(applied.notes,label.notes);
    const auto metadata=applied.extra.value(u"labelSizing").toObject();
    QCOMPARE(metadata.value(u"legendText").toString(),exact);QCOMPARE(metadata.value(u"fontPointSize").toDouble(),15.0);
    QCOMPARE(metadata.value(u"printedSource").toString(),u"font"_s);
    QCOMPARE(metadata.value(u"manualLegendMm").toDouble(),32.0);
    QVERIFY(metadata.value(u"suggestedHeightMm").toDouble()>0);
    const auto measured=metadata.value(u"legendMm").toDouble();
    QVERIFY(std::abs(applied.coverLengthMm-measured*1.25*1.25)<1e-9);
    doc.undoStack()->undo();QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),before);
    doc.undoStack()->redo();QCOMPARE(*doc.model()->find<LayoutAccessory>(label.id),applied);

    // Explicit None and reattach must not silently discard the exact length.
    const auto oldCover=applied.coverSleevingId;
    coverSelector->setCurrentIndex(0);emit coverSelector->activated(0);
    QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->coverLengthMm,0.0);
    const int index=coverSelector->findData(oldCover);QVERIFY(index>0);
    coverSelector->setCurrentIndex(index);emit coverSelector->activated(index);
    QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->coverLengthMm,applied.coverLengthMm);
    QCOMPARE(doc.model()->find<LayoutAccessory>(label.id)->text,exact);
    auto *part=named<QLineEdit>(panel,u"Accessory part number"_s);QVERIFY(part);
    part->setText(u"LBL-LINES-2"_s);emit part->editingFinished();
    const auto final=*doc.model()->find<LayoutAccessory>(label.id);
    QCOMPARE(final.coverLengthMm,applied.coverLengthMm);

    QTemporaryDir temp;QVERIFY(temp.isValid());QString error;
    const QString path=temp.filePath(u"multiline.tbh"_s);
    QVERIFY2(doc.saveAs(path,&error),qPrintable(error));
    Document reopened;reopened.model()->setUserLibrary({});
    QVERIFY2(reopened.open(path,&error),qPrintable(error));
    QCOMPARE(*reopened.model()->find<LayoutAccessory>(label.id),final);
    AccessoryPanel reopenedPanel(&reopened);reopenedPanel.setAccessory(label.id);
    QPushButton *reopenedSize=nullptr;
    for(auto *b:reopenedPanel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))reopenedSize=b;
    QVERIFY(reopenedSize);
    bool reopenVerified=false;
    QTimer::singleShot(0,&reopenedPanel,[&]{
        auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *edit=named<LabelTextEdit>(*dialog,u"Label text"_s);
        auto *font=named<QComboBox>(*dialog,u"Font"_s);
        auto *size=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s);
        auto *source=named<QComboBox>(*dialog,u"Printed length source"_s);
        auto *printed=named<QLineEdit>(*dialog,u"Printed text length"_s);
        if(edit&&font&&size&&source&&printed){
            reopenVerified=edit->labelText()==exact&&font->currentData().toString()==u"Arial"&&size->value()==15&&source->currentIndex()==0;
            source->setCurrentIndex(1);reopenVerified &= printed->text()==u"32";
            source->setCurrentIndex(0);
            edit->setPlainText(u"   "_s);
            reopenVerified &= !dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->isEnabled();
            source->setCurrentIndex(1);reopenVerified &= printed->text()==u"32";
        }
        dialog->reject();
    });
    reopenedSize->click();QVERIFY(reopenVerified);
    QCOMPARE(*reopened.model()->find<LayoutAccessory>(label.id),final);
    const auto bom=bom::buildBom(reopened.model()->harness(),reopened.model()->library());
    const auto csv=bom::sectionToCsv(bom,bom::CsvSection::Parts,Units::Millimeters);
    const auto records=io::readCsvRecords(csv.toUtf8(),&error);
    QVERIFY(error.isEmpty());
    int matches=0;
    for(const auto &record:records)if(record.cells.size()==5&&record.cells[1]==final.partNumber){
        ++matches;QCOMPARE(record.cells[3],u"1"_s);QCOMPARE(record.cells[4],exact);
    }
    QCOMPARE(matches,1);

    Document missingFontDoc;missingFontDoc.model()->setUserLibrary(lib);
    auto missingHarness=reopened.model()->harness();
    auto &missingLabel=missingHarness.accessories.front();
    auto missingInfo=missingLabel.extra.value(u"labelSizing").toObject();
    missingInfo[u"fontFamily"]=u"Nonexistent test font 97db"_s;
    missingInfo[u"resolvedFontFamily"]=u"Prior saved font"_s;
    missingLabel.extra[u"labelSizing"]=missingInfo;
    missingFontDoc.model()->reset(missingHarness);
    AccessoryPanel missingPanel(&missingFontDoc);missingPanel.setAccessory(label.id);
    QPushButton *missingSize=nullptr;
    for(auto *b:missingPanel.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"))missingSize=b;
    QVERIFY(missingSize);
    bool disclosed=false;
    QTimer::singleShot(0,&missingPanel,[&]{
        auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *status=named<QLabel>(*dialog,u"Resolved font and layout status"_s);
        auto *basis=named<QLabel>(*dialog,u"Saved measurement basis"_s);
        disclosed=status&&basis&&status->text().contains(u"actual resolved font"_s)&&basis->text().contains(u"earlier wording/font/layout"_s);
        dialog->reject();
    });
    missingSize->click();QVERIFY(disclosed);
    QCOMPARE(*missingFontDoc.model()->find<LayoutAccessory>(label.id),missingLabel);

    // A schematic tag has full hard-line bounds and no elision, with
    // appropriate selection geometry and branch-side clearance.
    LayoutAccessory tag=final;tag.text=three;
    LayoutAccessoryItem item(tag);item.setPlacement(QPointF(),QPointF(1,0),4);
    const QRectF multiline=item.tagRect();QVERIFY(multiline.height()>35&&multiline.top()>2);
    QVERIFY(item.boundingRect().contains(multiline)&&item.shape().contains(multiline.center()));
    tag.text=u"Around Text"_s;item.setAccessory(tag);QVERIFY(item.tagRect().height()<multiline.height());
    tag.text=three;item.setAccessory(tag);item.setPlacement(QPointF(),QPointF(0,1),4);QVERIFY(item.tagRect().left()>2);

    // Native evidence at the exact tested revision, including the PDF.
    const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
    const QString pdf=out.isEmpty()?temp.filePath(u"multiline-label.pdf"_s):QDir(out).filePath(u"multiline-label-1.11.pdf"_s);
    QVERIFY2(exportBuildPackage(*reopened.model(),pdf,PdfExportOptions{},&error)>0,qPrintable(error));
    if(!out.isEmpty()){
        QTimer::singleShot(0,&panel,[&]{
            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto *edit=named<LabelTextEdit>(*dialog,u"Label text"_s);
            if(edit){
                edit->setPlainText(three);
                if(auto *pt=named<QDoubleSpinBox>(*dialog,u"Size (pt)"_s))pt->setValue(12);
                dialog->resize(850,720);QTest::qWait(30);
                checked=dialog->grab().save(QDir(out).filePath(u"multiline-label-sizing-1.11.png"_s));
                dialog->resize(650,600);QTest::qWait(30);
                checked &= dialog->grab().save(QDir(out).filePath(u"multiline-label-resized-1.11.png"_s));
            }
            dialog->reject();
        });
        checked=false;sizeButton->click();QVERIFY(checked);
        QGraphicsScene scene;auto *drawn=new LayoutAccessoryItem(tag);
        scene.addItem(drawn);drawn->setPlacement(QPointF(),QPointF(1,0),4);
        QImage image(640,300,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::white);
        QPainter painter(&image);scene.render(&painter,QRectF(0,0,640,300),drawn->boundingRect().adjusted(-10,-10,10,10));painter.end();
        QVERIFY(image.save(QDir(out).filePath(u"multiline-layout-tag-1.11.png"_s)));
    }
}


void TestBootLibrary::labelCreationUnifiedDraftAndInitialVisibility()
{
    auto library=libraryStore::defaultLibrary();
    QString stockRef,coverRef;
    for(const auto &p:library.catalogParts){
        if(p.value(u"partNumber").toString()==u"5273550001")stockRef=catalogReference(p);
        if(p.value(u"partNumber").toString()==u"NB17592001")coverRef=catalogReference(p);
    }
    QVERIFY(!stockRef.isEmpty()&&!coverRef.isEmpty());
    const QJsonObject narrow{{u"schemaVersion"_s,1},{u"category"_s,u"labels-markers"_s},{u"type"_s,u"marker"_s},
        {u"manufacturer"_s,u"Test fixture"_s},{u"partNumber"_s,u"TEST-NARROW"_s},{u"verification"_s,u"source-backed"_s},
        {u"printableLengthMm"_s,100},{u"printableWidthMm"_s,1}};
    library.catalogParts.push_back(narrow);
    Document doc;doc.model()->setUserLibrary(library);auto h=testing::sample();h.info.units=Units::Millimeters;
    h.wires.clear();h.accessories.clear();h.layoutSegments.front().label=u"Existing branch name"_s;
    const auto branch=h.layoutSegments.front();QVERIFY(branch.lengthMm>100);doc.model()->reset(h);
    SegmentPanel panel(&doc);panel.setSegment(branch.id);panel.resize(400,650);panel.show();
    auto *add=named<QPushButton>(panel,u"Add Label"_s);auto *name=named<QLineEdit>(panel,u"Branch name"_s);
    QVERIFY(add&&name&&name->text()==branch.label);
    const int undoBefore=doc.undoStack()->count();
    bool first=false;
    QTimer::singleShot(0,&panel,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *distance=named<QLineEdit>(*d,u"Distance"_s);auto *text=named<LabelTextEdit>(*d,u"Label text"_s);
        first=distance&&text&&QLocale().toDouble(distance->text())==branch.lengthMm/2&&doc.model()->harness().accessories.empty();
        QTest::keyClick(d,Qt::Key_Escape);if(d->isVisible())d->reject();
    });
    add->click();QVERIFY(first);QCOMPARE(doc.undoStack()->count(),undoBefore);QVERIFY(doc.model()->harness().accessories.empty());
    bool checked=false;
    QTimer::singleShot(0,&panel,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *tabs=d->findChild<QTabWidget *>();auto *scroll=tabs?qobject_cast<QScrollArea *>(tabs->widget(0)):nullptr;
        auto *text=named<LabelTextEdit>(*d,u"Label text"_s);auto *font=named<QComboBox>(*d,u"Font"_s);
        auto *size=named<QDoubleSpinBox>(*d,u"Size (pt)"_s);auto *warning=named<QLabel>(*d,u"Label sizing validation"_s);
        auto *distance=named<QLineEdit>(*d,u"Distance"_s);auto *source=named<QComboBox>(*d,u"Printed length source"_s);
        auto *printed=named<QLineEdit>(*d,u"Printed text length"_s);auto *lm=named<QComboBox>(*d,u"Label length mode"_s);
        auto *cm=named<QComboBox>(*d,u"Cover length mode"_s);auto *ml=named<QLineEdit>(*d,u"Manual finished label length"_s);
        auto *mc=named<QLineEdit>(*d,u"Manual finished cover length"_s);auto *stock=named<QComboBox>(*d,u"Label Type"_s);
        auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);auto *stockInfo=named<QLabel>(*d,u"Label stock capacity"_s);
        auto *stockQuery=named<QLineEdit>(*d,u"Search Label Type"_s),*coverQuery=named<QLineEdit>(*d,u"Search Protection layer"_s);
        auto *finished=named<QLabel>(*d,u"Finished label length"_s);auto *cover=named<QLabel>(*d,u"Finished cover length"_s);
        auto *margin=named<QLabel>(*d,u"Label margin per end"_s);auto *overhang=named<QLabel>(*d,u"Cover overhang per end"_s);
        auto *lf=named<QDoubleSpinBox>(*d,u"Label multiplier"_s);auto *cf=named<QDoubleSpinBox>(*d,u"Clear-cover multiplier"_s);
        auto *buttons=d->findChild<QDialogButtonBox *>();
        if(!scroll||!text||!font||!size||!warning||!distance||!source||!printed||!lm||!cm||!ml||!mc||!stock||!parts||!stockQuery||!coverQuery||!stockInfo||!finished||!cover||!margin||!overhang||!lf||!cf||!buttons){d->reject();return;}
        bool valid=true;const auto check=[&](bool condition,const char *what){if(!condition)qWarning()<<"CR114 label:"<<what;valid &= condition;};
        auto *ok=buttons->button(QDialogButtonBox::Ok);
        QTest::qWait(30); // initial layout, no scroll/resize/ensureWidgetVisible
        const auto area=d->screen()->availableGeometry(),screen=d->screen()->geometry();
        const bool normal=area.width()>=1000&&area.height()>=650;
        qInfo()<<"CR114 native first-open screen"<<screen<<"work area"<<area<<"DPR"<<d->screen()->devicePixelRatio()
               <<"dialog"<<d->size()<<"scroll"<<scroll->verticalScrollBar()->maximum()<<"normal"<<normal;
        if(qEnvironmentVariableIsSet("TBH_EXPECT_NORMAL_LABEL_VISIBILITY"))check(normal,"requested normal display available");
        check(buttons->isVisible()&&d->rect().contains(QRect(buttons->mapTo(d,QPoint()),buttons->size())),"accessible buttons");
        if(normal){
            check(scroll->verticalScrollBar()->maximum()==0&&scroll->horizontalScrollBar()->maximum()==0,"no outer scroll on first open");
            for(auto *widget:std::initializer_list<QWidget *>{text,font,size,warning,distance,source,printed,lm,cm,ml,mc,stockQuery,stock,coverQuery,parts,finished,cover,margin,overhang,lf,cf})
                check(scroll->viewport()->rect().contains(QRect(widget->mapTo(scroll->viewport(),QPoint()),widget->size())),"essential first-tab control visible");
        }
        check(warning->mapToGlobal(QPoint()).y()>font->mapToGlobal(QPoint(0,font->height())).y()&&
              warning->mapToGlobal(QPoint()).y()<source->mapToGlobal(QPoint()).y(),"warning directly below font row");
        check(lm->currentIndex()==0&&cm->currentIndex()==0&&!ml->isEnabled()&&!mc->isEnabled(),"fresh independent Automatic modes");
        check(font->currentData().toString()==u"Arial"&&size->value()==12&&parts->currentData().toString().isEmpty(),"Arial 12 and no automatic cover");
        const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
        if(!out.isEmpty()){
            const auto suffix=qEnvironmentVariable("TBH_LABEL_DISPLAY_TAG",u"default"_s);
            check(d->grab().save(QDir(out).filePath(u"label-first-open-1.17-%1.png"_s.arg(suffix))),"first-open screenshot");
        }
        auto *from=named<QComboBox>(*d,u"From connector"_s);if(!from){d->reject();return;}from->setCurrentIndex(0);
        text->setPlainText(u"ABC\nDEF"_s);source->setCurrentIndex(1);printed->setText(u"32"_s);
        distance->setText(QLocale().toString(branch.lengthMm-24,'g',15)); // 40 label fits; 50 cover overhangs
        check(ok->isEnabled()&&warning->text().contains(u"Centered finished label fits"_s)&&cover->text().contains(u"suggested"_s),"None permits label-only near end");
        cm->setCurrentIndex(1);mc->setText(u"10"_s);
        check(ok->isEnabled(),"None does not impose a manual cover requirement");
        cm->setCurrentIndex(0);
        parts->setCurrentIndex(parts->findData(coverRef));emit parts->activated(parts->currentIndex());
        check(!ok->isEnabled()&&warning->text().contains(u"CLEAR COVER EXTENDS PAST THE END"_s),"actual selected cover overrun");
        parts->setCurrentIndex(parts->findData(QString()));emit parts->activated(parts->currentIndex());
        check(ok->isEnabled(),"cleared cover immediately restores valid label");
        distance->setText(QLocale().toString(branch.lengthMm-19,'g',15));
        check(!ok->isEnabled()&&warning->text().contains(u"LABEL EXTENDS PAST THE END"_s),"actual label overrun with None");
        distance->setText(QLocale().toString(branch.lengthMm/2,'g',15));
        const auto chooseStock=[&](const QString &id){
            bool chosen=false;QTimer::singleShot(0,d,[&]{
                auto *pickerDialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pickerDialog)return;
                auto *picker=named<CatalogPicker>(*pickerDialog,u"Label stock choices"_s);
                auto *box=pickerDialog->findChild<QDialogButtonBox *>();
                if(picker)if(auto *query=named<QLineEdit>(*picker,u"Search catalog choices"_s))
                    query->setText(id==stockRef?u"5273550001"_s:u"TEST-NARROW"_s);
                if(picker&&box&&selectChoice(*picker,id)){chosen=true;box->button(QDialogButtonBox::Ok)->click();}else pickerDialog->reject();
            });auto *browse=named<QPushButton>(*d,u"Browse label stock catalog"_s);if(browse)browse->click();return chosen;
        };
        check(chooseStock(catalogReference(narrow))&&warning->text().contains(u"TEXT EXCEEDS THE PRINTABLE HEIGHT OF THIS LABEL."_s),"draft stock changes capacity warning");
        check(chooseStock(stockRef)&&stock->currentText().contains(u"5273550001"_s)&&!stockInfo->text().contains(u"TEST-NARROW"_s),"exact replacement stock used for fit");
        auto *browseCover=named<QPushButton>(*d,u"Browse clear protection catalog"_s);
        bool coverChosen=false;
        if(browseCover){
            QTimer::singleShot(0,d,[&]{
                auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                auto *picker=named<CatalogPicker>(*pd,u"Clear protection choices"_s);auto *box=pd->findChild<QDialogButtonBox *>();
                if(picker)if(auto *query=named<QLineEdit>(*picker,u"Search catalog choices"_s))query->setText(u"rt 375"_s);
                if(picker&&box&&selectChoice(*picker,coverRef)){coverChosen=true;box->button(QDialogButtonBox::Ok)->click();}else pd->reject();
            });browseCover->click();
        }
        check(coverChosen&&parts->currentData().toString()==coverRef&&ok->isEnabled(),"searchable exact cover at midpoint");
        check(doc.model()->harness().accessories.empty()&&doc.undoStack()->count()==undoBefore,"no creation before Apply");
        bool backChecked=false;
        QTimer::singleShot(0,d,[&]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
            auto *back=box->findChild<QPushButton *>(u"backToLabelEdit"_s);backChecked=back!=nullptr;if(back)back->click();else box->reject();}});
        if(ok->isEnabled())ok->click();
        check(backChecked&&d->isVisible()&&text->labelText()==u"ABC\nDEF"&&parts->currentData().toString()==coverRef&&doc.model()->harness().accessories.empty(),"Back retains uncommitted draft");
        checked=valid&&ok->isEnabled();
        if(!checked){d->reject();return;}
        QTimer::singleShot(0,d,[]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
            if(auto *apply=box->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else box->reject();}});ok->click();
        if(d->isVisible())d->reject();
    });
    add->click();QVERIFY(checked);QCOMPARE(doc.model()->harness().accessories.size(),size_t(1));
    const auto a=doc.model()->harness().accessories.front();
    QCOMPARE(a.partNumber,u"5273550001"_s);QCOMPARE(a.extra.value(u"catalogRef").toString(),stockRef);QCOMPARE(a.coverSleevingId,coverRef);
    QCOMPARE(a.offsetMm,branch.lengthMm/2);QCOMPARE(a.coverLengthMm,50.0);QCOMPARE(a.text,u"ABC\nDEF"_s);
    QCOMPARE(doc.model()->find<LayoutSegment>(branch.id)->label,branch.label);QCOMPARE(doc.undoStack()->count(),undoBefore+1);
    doc.undoStack()->undo();QVERIFY(doc.model()->harness().accessories.empty());doc.undoStack()->redo();QCOMPARE(doc.model()->harness().accessories.front(),a);
    QTemporaryDir dir;QVERIFY(dir.isValid());QString error;const auto path=dir.filePath(u"new-label.tbh"_s);
    QVERIFY2(doc.saveAs(path,&error),qPrintable(error));Document copy;QVERIFY2(copy.open(path,&error),qPrintable(error));QCOMPARE(copy.model()->harness().accessories.front(),a);
    int labels=0;for(const auto &p:bom::buildBom(copy.model()->harness(),copy.model()->library()).parts)
        if(p.category==bom::PartCategory::Label&&p.partNumber==a.partNumber)labels+=p.quantity;
    QCOMPARE(labels,1);
    AccessoryPanel existing(&copy);existing.setAccessory(a.id);
    QPushButton *editButton=nullptr;for(auto *b:existing.findChildren<QPushButton *>())if(b->text().startsWith(u"Size Label / Clear Cover"_s))editButton=b;
    QVERIFY(editButton);bool retained=false;
    QTimer::singleShot(0,&existing,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *stock=named<QComboBox>(*d,u"Label Type"_s);auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);
        auto *distance=named<QLineEdit>(*d,u"Distance"_s);auto *warning=named<QLabel>(*d,u"Label sizing validation"_s);
        auto *tabs=d->findChild<QTabWidget *>();auto *scroll=tabs?qobject_cast<QScrollArea *>(tabs->widget(0)):nullptr;
        auto *buttons=d->findChild<QDialogButtonBox *>();
        if(!stock||!parts||!distance||!warning||!scroll||!buttons){d->reject();return;}
        QTest::qWait(30);const auto room=d->screen()->availableGeometry();
        retained=stock->currentText().contains(u"5273550001"_s)&&parts->currentData().toString()==coverRef;
        if(room.width()>=1000&&room.height()>=650)retained &= scroll->verticalScrollBar()->maximum()==0&&scroll->horizontalScrollBar()->maximum()==0;
        if(const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");!out.isEmpty()){
            const auto tag=qEnvironmentVariable("TBH_LABEL_DISPLAY_TAG",u"default"_s);
            retained &= d->grab().save(QDir(out).filePath(u"label-existing-first-open-1.17-%1.png"_s.arg(tag)));
        }
        parts->setCurrentIndex(parts->findData(QString()));emit parts->activated(parts->currentIndex());distance->setText(QLocale().toString(branch.lengthMm-24,'g',15));
        auto *ok=buttons->button(QDialogButtonBox::Ok);retained &= ok->isEnabled()&&warning->text().contains(u"Centered finished label fits"_s);
        if(!retained){d->reject();return;}
        QTimer::singleShot(0,d,[]{if(auto *box=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
            if(auto *apply=box->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else box->reject();}});ok->click();
        if(d->isVisible())d->reject();
    });
    editButton->click();QVERIFY(retained);
    const auto noCover=copy.model()->harness().accessories.front();
    QCOMPARE(noCover.offsetMm,branch.lengthMm-24);QVERIFY(noCover.coverSleevingId.isEmpty());QCOMPARE(noCover.coverLengthMm,0.0);
    const auto labelOnlyBom=bom::buildBom(copy.model()->harness(),copy.model()->library());
    QVERIFY(std::none_of(labelOnlyBom.sleeving.begin(),labelOnlyBom.sleeving.end(),[&](const auto &line){return line.sleevingId==coverRef;}));
    copy.undoStack()->undo();QCOMPARE(copy.model()->harness().accessories.front(),a);
}


void TestBootLibrary::labelMaterialsExistingProfile()
{
    auto old=libraryStore::defaultLibrary();
    QJsonObject custom;
    for(const auto &r:old.catalogParts)if(r.value(u"partNumber").toString()==u"18057")custom=r;
    QVERIFY(!custom.isEmpty());
    std::erase_if(old.catalogParts,[](const auto &r){return r.value(u"packVersion").toString()==u"label-materials-2026-12.1";});
    old.catalogVersions.removeAll(u"label-materials-2026-12.1"_s);
    QCOMPARE(old.catalogParts.size(),size_t(currentStockCount - 14));
    // A preexisting exact imported marker with local reviewed notes must
    // never be substituted in the missing-only action.
    custom.remove(u"packVersion");custom[u"locked"]=true;custom[u"notes"]=u"My installed marker evidence"_s;
    old.catalogParts.push_back(custom);
    QString error;QVERIFY2(libraryStore::saveUserLibrary(old,&error),qPrintable(error));
    LibraryDialog dialog(libraryStore::loadUserLibrary(&error));
    auto *page=dialog.findChild<CatalogPage *>();QVERIFY(page);

    bool reviewed=false,applied=false;int phase=0;
    QTimer driver,deadline;
    connect(&deadline,&QTimer::timeout,&dialog,[]{if(auto *m=qobject_cast<QDialog *>(QApplication::activeModalWidget()))m->reject();});
    connect(&driver,&QTimer::timeout,&dialog,[&]{
        if(auto *m=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
            applied=m->text().contains(u"13 record(s) added, 0 changed"_s);m->accept();return;
        }
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *rows=named<QTableWidget>(*d,u"Import decisions"_s);auto *buttons=d->findChild<QDialogButtonBox *>();
        if(!rows||!buttons||phase>1)return;
        reviewed=rows->rowCount()==13;
        for(int i=0;i<rows->rowCount();++i)
            reviewed &= rows->item(i,0)->checkState()==Qt::Checked&&!rows->item(i,3)->text().contains(u"18057"_s);
        ++phase;QTimer::singleShot(0,buttons->button(phase==1?QDialogButtonBox::Cancel:QDialogButtonBox::Apply),&QPushButton::click);
    });
    driver.start(10);deadline.start(5000);page->reviewMissingPacks({libraryStore::bundledLabelMaterialsPath()});
    QVERIFY(reviewed&&phase==1&&dialog.library()==old);
    page->reviewMissingPacks({libraryStore::bundledLabelMaterialsPath()});driver.stop();deadline.stop();
    QVERIFY(reviewed&&applied&&phase==2);
    QVERIFY(libraryStore::loadUserLibrary(&error)==old);
    dialog.accept();QVERIFY2(libraryStore::saveUserLibrary(dialog.library(),&error),qPrintable(error));
    auto saved=libraryStore::loadUserLibrary(&error);QCOMPARE(saved.catalogParts.size(),size_t(currentStockCount));
    QVERIFY(std::find(saved.catalogParts.begin(),saved.catalogParts.end(),custom)!=saved.catalogParts.end());
    for(const auto &r:old.catalogParts)QVERIFY(std::find(saved.catalogParts.begin(),saved.catalogParts.end(),r)!=saved.catalogParts.end());
    std::erase_if(saved.catalogParts,[](const auto &r){return r.value(u"partNumber").toString()==u"1805444";});
    QVERIFY2(libraryStore::saveUserLibrary(saved,&error),qPrintable(error));
    LibraryDialog reopened(libraryStore::loadUserLibrary(&error));page=reopened.findChild<CatalogPage *>();QVERIFY(page);
bool unchecked=false;
    QTimer::singleShot(0,&reopened,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *rows=named<QTableWidget>(*d,u"Import decisions"_s);
        unchecked=rows&&rows->rowCount()==1&&rows->item(0,0)->checkState()==Qt::Unchecked&&rows->item(0,3)->text().contains(u"1805444"_s);
        d->reject();
    });page->reviewMissingPacks({libraryStore::bundledLabelMaterialsPath()});QVERIFY(unchecked&&reopened.library()==saved);
    QVERIFY(libraryStore::loadUserLibrary(&error)==saved);
    QVERIFY(QFile::remove(libraryStore::userLibraryPath()));
}


void TestBootLibrary::labelMaterialSearchAndConnectorGap()
{
    auto library=libraryStore::defaultLibrary();
    const auto ref=[&](QStringView number){
        for(const auto &r:library.catalogParts)if(r.value(u"partNumber").toString()==number)return catalogReference(r);
        return QString();
    };
    const auto markerRef=ref(u"18057"),coverRef=ref(u"NB16104001");
    QVERIFY(!markerRef.isEmpty()&&!coverRef.isEmpty());
    // Check external-schema round trip and the ten exact color/width records.
    Library materials;
    for(const auto &r:library.catalogParts)if(r.value(u"packVersion").toString()==u"label-materials-2026-12.1")materials.catalogParts.push_back(r);
    QCOMPARE(materials.catalogParts.size(),size_t(14));
    auto imported=io::catalog::apply({},io::catalog::previewCsv(io::catalog::exportCsv(materials),{}));
    QCOMPARE(imported.catalogParts,materials.catalogParts);
    for(const auto &r:materials.catalogParts){
        if(r.value(u"manufacturer").toString()==u"DYMO"){
            QVERIFY(r.value(u"widthMm").isDouble()&&!r.contains(u"expandedMm")&&!r.contains(u"wallMm"));
            if(r.value(u"widthMm").toDouble()==24)QVERIFY(!r.contains(u"applicationMinMm")&&!r.contains(u"applicationMaxMm"));
        }
    }
    Document doc;doc.model()->setUserLibrary(library);Harness h;
    auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
    h.info.units=Units::Millimeters;h.connectors={a,b};
    h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
    h.layoutSegments={testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200)};
    h.layoutSegments.front().sleevingId=ref(u"5039264026");
    doc.model()->reset(h);
    SegmentPanel panel(&doc);panel.setSegment(u"seg"_s);panel.resize(500,650);panel.show();QVERIFY(QTest::qWaitForWindowExposed(&panel));
    auto *add=named<QPushButton>(panel,u"Add Label"_s);QVERIFY(add);
    bool checked=false;
    QTimer::singleShot(0,&panel,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *stock=named<QComboBox>(*d,u"Label Type"_s),*cover=named<QComboBox>(*d,u"Clear heat-shrink part"_s);
        auto *from=named<QComboBox>(*d,u"From connector"_s),*source=named<QComboBox>(*d,u"Printed length source"_s);
        auto *text=named<LabelTextEdit>(*d,u"Label text"_s);auto *warning=named<QLabel>(*d,u"Label sizing validation"_s);
        auto *gap=named<QLineEdit>(*d,u"Distance"_s),*printed=named<QLineEdit>(*d,u"Printed text length"_s);
        auto *buttons=d->findChild<QDialogButtonBox *>();auto *ok=buttons?buttons->button(QDialogButtonBox::Ok):nullptr;
        auto *stockQuery=named<QLineEdit>(*d,u"Search Label Type"_s),*coverQuery=named<QLineEdit>(*d,u"Search Protection layer"_s);
        if(!stock||!cover||stock->isEditable()||cover->isEditable()||!stockQuery||!coverQuery||!from||!source||!text||!warning||!gap||!printed||!ok){d->reject();return;}
        QTest::qWait(30);
        bool valid=true;
        const auto check=[&](bool yes,const char *why){if(!yes){valid=false;qWarning()<<"CR115"<<why<<warning->text();}};
        auto *tabs=d->findChild<QTabWidget *>();
        const auto search=[&](QComboBox *combo,const QString &query,const QString &wanted,bool select){
            auto *line=combo==stock?stockQuery:coverQuery;auto *c=line->findChild<QCompleter *>();if(!c||!line->text().isEmpty())return false;
            QTest::mouseClick(line,Qt::LeftButton,Qt::NoModifier,line->rect().center());QTest::keyClicks(line,query);QCoreApplication::processEvents();
            if(line->text()!=query)return false;
            QModelIndex index;for(int i=0;i<c->completionModel()->rowCount();++i){
                const auto at=c->completionModel()->index(i,0);if(at.data(Qt::UserRole).toString()==wanted)index=at;
            }
            if(!index.isValid()){c->popup()->hide();return false;}
            if(select){
                auto *popup=c->popup();
                if(!popup->isVisible())return false;
                // The popup model is the actual completion model. Use
                // its visual row, not a combo index or direct signal.
                popup->scrollTo(index);QCoreApplication::processEvents();
                const auto rect=popup->visualRect(index);
                if(rect.isEmpty())return false;
                QTest::mouseClick(popup->viewport(),Qt::LeftButton,Qt::NoModifier,rect.center());
                QCoreApplication::processEvents();
                if(combo->currentData().toString()!=wanted)qWarning()<<"Material selection result"<<combo->currentData()<<combo->currentText()<<wanted;
                return combo->currentData().toString()==wanted;
            }
            QTest::keyClick(line,Qt::Key_Escape);QCoreApplication::processEvents();return line->text().isEmpty();
        };
        check(stockQuery->text().isEmpty()&&coverQuery->text().isEmpty()&&stock->currentText().contains(u"None"_s),"first-open queries genuinely blank; None separate");
        QTest::mouseClick(stockQuery,Qt::LeftButton);QTest::keyClicks(stockQuery,u"das"_s);
        check(stockQuery->text()==u"das"&&stock->currentData().toString()==u"@none","first-open customer mouse typing");
        QTest::keyClick(stockQuery,Qt::Key_Escape);QCoreApplication::processEvents();
        text->setPlainText(u"FAN"_s);
        auto *browseStock=named<QPushButton>(*d,u"Browse label stock catalog"_s);
        auto *browseCover=named<QPushButton>(*d,u"Browse clear protection catalog"_s);
        const auto browseBadge=[&](QPushButton *button,const QString &pickerName,const QString &expected,const QString &reason){
            bool correct=false;if(!button)return false;
            QTimer::singleShot(0,d,[&]{
                auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                auto *picker=named<CatalogPicker>(*pd,pickerName);
                if(picker){
                    auto *list=results(*picker);QStringList tagged;
                    for(int i=0;list&&i<list->count();++i)if(list->item(i)->text().contains(u"(Recommended)"_s))tagged<<list->item(i)->data(Qt::UserRole).toString();
                    bool explains=reason.isEmpty();
                    for(auto *label:pd->findChildren<QLabel *>())if(label->text().contains(reason))explains=true;
                    correct=explains&&(expected.isEmpty()?tagged.isEmpty():tagged==QStringList{expected});
                }
                pd->reject();
            });button->click();return correct;
        };
        check(browseBadge(browseStock,u"Label stock choices"_s,{},u"MISSING COMPLETED SLEEVE OD DATA"_s),"missing geometry Browse explains and no arbitrary badge");
        check(browseBadge(browseCover,u"Clear protection choices"_s,{},u"SELECT/REVIEW LABEL SIZE"_s),"missing clear geometry Browse explains");
        // Tab from the enabled cover-length mode; disabled Manual is skipped.
        auto *coverMode=named<QComboBox>(*d,u"Cover length mode"_s);
        if(coverMode){
            d->activateWindow();coverMode->setFocus(Qt::TabFocusReason);QCoreApplication::processEvents();
            QTest::keyClick(coverMode,Qt::Key_Tab);QCoreApplication::processEvents();
            check(d->focusWidget()==stockQuery||stockQuery->hasFocus(),"Tab reaches label search");
            QTest::keyClicks(stockQuery,u"das"_s);
            check(stockQuery->text()==u"das"&&stock->currentData().toString()==u"@none","customer first typing does not append None");
            QTest::keyClick(stockQuery,Qt::Key_Escape);QCoreApplication::processEvents();
            check(stockQuery->text().isEmpty(),"Escape clears unmatched query");
        }else valid=false;
        for(const auto &q:{u"clear"_s,u"375"_s,u"RT375"_s,u"RT-375"_s,u"Raychem"_s,u"3/8"_s,u"RT375 3/8"_s,u"SH RT-375"_s})
            check(search(cover,q,coverRef,false),"eligible direct cover alias");
        check(search(cover,u"RNF"_s,ref(u"ES97544001"),false),"RNF family");
        check(search(cover,u"1/4"_s,ref(u"NB15964001"),false)&&search(cover,u"1/2"_s,ref(u"NB15944001"),false),"fraction sizes");
        for(const auto &q:{u"DYMO"_s,u"white"_s,u"18057"_s})check(search(stock,q,markerRef,false),"DYMO white search");
        check(search(stock,u"yellow"_s,ref(u"18058"),false),"DYMO yellow distinct");
        auto *points=named<QDoubleSpinBox>(*d,u"Size (pt)"_s);
        check(stock->palette().color(QPalette::ButtonText)==stock->palette().color(QPalette::Disabled,QPalette::ButtonText)
            &&cover->palette().color(QPalette::ButtonText)==cover->palette().color(QPalette::Disabled,QPalette::ButtonText)
            &&stock->isEnabled()&&cover->isEnabled()&&browseStock&&browseStock->isEnabled(),"muted but enabled None");
        if(browseStock&&points){
            // Browse and confirm the actual exact 18058 record, then use
            // desktop points, not a native printer size.
            bool chosen=false;
            QTimer::singleShot(0,d,[&]{
                auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                auto *picker=named<CatalogPicker>(*pd,u"Label stock choices"_s);
                auto *box=pd->findChild<QDialogButtonBox *>();
                if(picker)if(auto *query=named<QLineEdit>(*picker,u"Search catalog choices"_s))query->setText(u"18058"_s);
                if(picker&&box&&selectChoice(*picker,ref(u"18058"))){chosen=true;box->button(QDialogButtonBox::Ok)->click();}else pd->reject();
            });
            browseStock->click();
            text->setPlainText(u"ENGINE SPEED\nSIGNAL\nRETURN"_s);points->setValue(43);
            check(chosen&&stock->currentData().toString()==ref(u"18058")
                &&warning->text().contains(u"ESTIMATED: TEXT EXCEEDS THE PRINTABLE HEIGHT"_s),"selected 18058 43-point three-line estimated print warning");
            check(stock->palette().color(QPalette::ButtonText)==d->palette().color(QPalette::ButtonText),"assigned normal contrast");
            points->setValue(12);
            // Tab from the preceding Browse button into the cover editor.
            d->activateWindow();browseStock->setFocus(Qt::TabFocusReason);QCoreApplication::processEvents();
            QTest::keyClick(browseStock,Qt::Key_Tab);QCoreApplication::processEvents();
            // Offscreen platforms may not report global active focus;
            // the dialog's remembered focus widget is the tab target.
            check(d->focusWidget()==coverQuery||coverQuery->hasFocus(),"Tab reaches protection field");
            QTest::keyClicks(coverQuery,u"RT375"_s);
            check(coverQuery->text()==u"RT375"&&cover->currentData().toString().isEmpty(),"Tab first typing clean and unassigned");
            QTest::keyClick(coverQuery,Qt::Key_Escape);QCoreApplication::processEvents();
            check(cover->currentText().contains(u"None"_s)&&coverQuery->text().isEmpty(),"Escape restores blank query and no cover");
        }else valid=false;
        check(search(stock,u"18057"_s,markerRef,true),"exact material popup selection");
        check(stockQuery->text().isEmpty()&&stock->currentData().toString()==markerRef,"explicit autocomplete selection resets only query");
        QTest::mouseClick(stockQuery,Qt::LeftButton);
        QApplication::clipboard()->setText(u"yellow"_s);QTest::keyClick(stockQuery,Qt::Key_V,Qt::ControlModifier);QCoreApplication::processEvents();
        check(stockQuery->text()==u"yellow"&&stock->currentData().toString()==markerRef,"paste starts blank and retains assignment");
        QTest::keyClick(stockQuery,Qt::Key_Escape);QCoreApplication::processEvents();
        check(stockQuery->text().isEmpty()&&stock->currentData().toString()==markerRef,"live popup Escape retains assignment");
        QTest::mouseClick(stockQuery,Qt::LeftButton);QTest::keyClicks(stockQuery,u"18058"_s);
        for(int i=0;i<5;++i)QTest::keyClick(stockQuery,Qt::Key_Backspace);
        check(stockQuery->text().isEmpty()&&stock->currentData().toString()==markerRef,"clearing query does not clear assignment");
        QTest::keyClicks(stockQuery,u"DYMO"_s);
        QTest::mouseClick(gap,Qt::LeftButton);QCoreApplication::processEvents();
        check(stock->currentData().toString()==markerRef,"abandoning query retains assignment");
        // Return to the query if the platform kept the completion popup open.
        if(!stockQuery->text().isEmpty()){QTest::keyClick(stockQuery,Qt::Key_Escape);QCoreApplication::processEvents();}


        check(cover->currentData().toString().isEmpty(),"typing cover queries does not assign");
        check(search(cover,u"NB16104001"_s,coverRef,true),"exact cover popup selection");
        cover->setCurrentIndex(cover->findData(QString()));emit cover->activated(cover->currentIndex());
        text->setPlainText(u"ABC\nD"_s);source->setCurrentIndex(1);printed->setText(u"8"_s);
        from->setCurrentIndex(1);gap->setText(u"20"_s);
        const auto put=[&](QString caption,QString value){auto *edit=named<QLineEdit>(*d,caption);if(!edit){valid=false;return;}edit->setText(value);};
        put(u"Measured uniform round substrate OD beneath marker"_s,u"6.35"_s);
        put(u"Measured pre-recovery printed height"_s,u"145.873724"_s);
        put(u"Measured installed text height"_s,u"145.873724"_s);
        check(!ok->isEnabled()&&warning->text().contains(u"THE HARNESS DOES NOT HAVE ENOUGH CIRCUMFERENCE"_s)&&
            warning->text().contains(u"TEXT EXCEEDS THE PRINTABLE HEIGHT"_s),"independent confirmed print and installed failure with None");
        put(u"Measured installed text height"_s,QString());
        check(warning->text().contains(u"TEXT EXCEEDS THE PRINTABLE HEIGHT"_s)&&!warning->text().contains(u"THE HARNESS DOES NOT HAVE ENOUGH CIRCUMFERENCE"_s),"unknown transform doesn't hide print failure");
        put(u"Measured pre-recovery printed height"_s,u"3"_s);put(u"Measured installed text height"_s,u"3"_s);
        put(u"Maximum radial label build including overlap"_s,u"0.25"_s);
        put(u"Measured maximum OD over label"_s,u"6.85"_s);
        put(u"Measured minimum OD at cover end A"_s,u"6.35"_s);put(u"Measured minimum OD at cover end B"_s,u"6.35"_s);
        put(u"Maximum OD tube must pass"_s,u"7.2"_s);
        put(u"Documented diametrical slide allowance"_s,u"0.2"_s);put(u"Documented diametrical grip allowance"_s,u"0.2"_s);
        put(u"Expected service temperature"_s,u"25"_s);
        for(auto *c:d->findChildren<QCheckBox *>())if(c->text().startsWith(u"Installation process reviewed"_s))c->setChecked(true);
        printed->setText(u"12"_s);check(gap->text()==u"20"_s,"fixed nearest-edge gap after length change");
        auto *recommend=named<QLabel>(*d,u"Recommended clear protection"_s);
        auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
        check(recommend&&recommend->text().contains(u"NB16104001"_s)&&use&&use->isEnabled(),"3/8 chosen by guaranteed sizing window");
        const auto checkBadge=[&](QComboBox *combo,QLineEdit *query,const QString &id,const QString &pn){
            int badges=0;for(int i=0;i<combo->count();++i)if(combo->itemText(i).contains(u"(Recommended)"_s)){++badges;if(combo->itemData(i).toString()!=id)return false;}
            if(badges!=1||!query->text().isEmpty())return false;
            QTest::mouseClick(query,Qt::LeftButton);QTest::keyClicks(query,pn);QCoreApplication::processEvents();
            auto *completer=query->findChild<QCompleter *>();if(!completer)return false;
            auto *model=completer->completionModel();bool annotated=false;
            for(int i=0;i<model->rowCount();++i){const auto row=model->index(i,0);if(row.data(Qt::UserRole).toString()==id&&row.data().toString().contains(u"(Recommended)"_s))annotated=true;}
            QTest::keyClick(query,Qt::Key_Escape);QCoreApplication::processEvents();
            return annotated&&query->text().isEmpty();
        };
        if(tabs)tabs->setCurrentIndex(0);
        check(checkBadge(stock,stockQuery,markerRef,u"18057"_s)&&browseBadge(browseStock,u"Label stock choices"_s,markerRef,u"print/installed fit review"_s),"same qualified label ID in dropdown, autocomplete and Browse");
        check(checkBadge(cover,coverQuery,coverRef,u"NB16104001"_s)&&browseBadge(browseCover,u"Clear protection choices"_s,coverRef,u"NB16104001"_s),"same qualified cover ID in dropdown, autocomplete and Browse");
        check(stock->currentData().toString()==markerRef&&cover->currentData().toString().isEmpty(),"search and canceled Browse retain assignment");

        if(use&&use->isEnabled())use->click();
        check(cover->currentData().toString()==coverRef&&ok->isEnabled(),"explicit recommended cover");
        check(doc.model()->harness().accessories.empty(),"draft only");
        if(!valid||!ok->isEnabled()){d->reject();return;}
        if(tabs)tabs->setCurrentIndex(0);
        QTimer::singleShot(0,d,[]{if(auto *msg=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
            if(auto *apply=msg->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else msg->reject();
        }});ok->click();checked=true;
        if(d->isVisible())d->reject();
    });
    add->click();QVERIFY(checked);QCOMPARE(doc.model()->harness().accessories.size(),size_t(1));
    auto label=doc.model()->harness().accessories.front();
    QCOMPARE(label.partNumber,u"18057"_s);QCOMPARE(label.coverSleevingId,coverRef);
    const auto anchor=calc::storedLabelAnchor(label);QVERIFY(anchor);QCOMPARE(anchor->gapMm,20.0);
    QCOMPARE(label.offsetMm,anchor->fromNodeB?172.5:27.5);
    QCOMPARE(doc.undoStack()->count(),1);doc.undoStack()->undo();QVERIFY(doc.model()->harness().accessories.empty());
    doc.undoStack()->redo();QCOMPARE(doc.model()->harness().accessories.front(),label);
    QTemporaryDir temp;QVERIFY(temp.isValid());QString error;auto path=temp.filePath(u"label-fit.tbh"_s);
    QVERIFY2(doc.saveAs(path,&error),qPrintable(error));Document reopened;QVERIFY2(reopened.open(path,&error),qPrintable(error));
    QCOMPARE(reopened.model()->harness().accessories.front(),label);
    QCOMPARE(calc::labelCoverCutLength(label,reopened.model()->library()),label.coverLengthMm/0.9);
}


void TestBootLibrary::positiveLabelCoverCustomerFixture()
{
    // Reuse the exact positive inputs from labelMaterialSearchAndConnectorGap
    // and a real routed, sleeve-first construction as in
    // sleevingFirstPlanningAndOptionalConstruction. Synthetic, not calibrated.
    auto library=libraryStore::defaultLibrary();
    addCatalogSelectorParts(library);
    const auto ref=[&](QStringView pn){
        for(const auto &r:library.catalogParts)
            if(r.value(u"partNumber").toString()==pn)return catalogReference(r);
        return QString();
    };
    const auto marker=ref(u"18057"),cover=ref(u"NB16104001"),sleeve=ref(u"5039264026");
    QVERIFY(!marker.isEmpty()&&!cover.isEmpty()&&!sleeve.isEmpty());
    const WireType wireType{u"synthetic-label-od"_s,u"Synthetic 5 mm circular bundle"_s,
        {{Gauge{18,GaugeSystem::Awg},5.0}},false,{}};
    library.wireTypes.push_back(wireType);
    Harness h;h.info.units=Units::Millimeters;h.info.name=u"Label recommendation test"_s;
    h.info.description=u"All measurements and process-review inputs are synthetic test assumptions, not actual installed fit."_s;
    h.settings.packingFactor=1;h.settings.sleevingDiameterMarginPercent=10;
    auto a=testing::connector(u"A"_s,1),b=testing::connector(u"B"_s,1);
    h.connectors={a,b};
    h.layoutNodes={testing::node(u"na"_s,LayoutNodeType::Connector,a.id),testing::node(u"nb"_s,LayoutNodeType::Connector,b.id)};
    h.layoutNodes[0].position={20,100};h.layoutNodes[1].position={620,100};
    auto branch=testing::segment(u"seg"_s,u"na"_s,u"nb"_s,200);
    branch.label=u"Label test branch"_s;branch.sleevingId=sleeve;
    h.layoutSegments={branch};
    auto wire=testing::wire(u"wire"_s,PinRef{a.id,a.pins.front().id},PinRef{b.id,b.pins.front().id});
    wire.wireTypeId=wireType.id;wire.gauge={18,GaugeSystem::Awg};h.wires={wire};
    h.library.catalogParts=library.catalogParts;h.library.wireTypes={wireType};
    Document doc;doc.model()->setUserLibrary(library);doc.model()->reset(h);
    const auto stack=calc::evaluateProtection(branch,doc.model()->library(),
        calc::bundleDiameter(h,doc.model()->library(),calc::wiresBySegment(h,calc::LayoutGraph(h)).value(branch.id)),10,true);
    QVERIFY(stack.primaryFit==calc::SleevingFit::Fits);
    SegmentPanel initial(&doc);initial.setSegment(branch.id);initial.resize(500,650);initial.show();
    auto *add=named<QPushButton>(initial,u"Add Label"_s);QVERIFY(add);
    bool created=false;
    QTimer::singleShot(0,&initial,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *stock=named<QComboBox>(*d,u"Label Type"_s);
        auto *source=named<QComboBox>(*d,u"Printed length source"_s);
        auto *from=named<QComboBox>(*d,u"From connector"_s);
        auto *text=named<LabelTextEdit>(*d,u"Label text"_s);
        auto *printed=named<QLineEdit>(*d,u"Printed text length"_s);
        auto *gap=named<QLineEdit>(*d,u"Distance"_s);
        auto *box=d->findChild<QDialogButtonBox *>();
        if(!stock||!source||!from||!text||!printed||!gap||!box){d->reject();return;}
        // Ordinary Browse acceptance establishes the exact marker, not a
        // spoofed recommendation. The cover intentionally starts None.
        auto *browse=named<QPushButton>(*d,u"Browse label stock catalog"_s);
        if(!browse){d->reject();return;}
        bool selected=false;
        QTimer::singleShot(0,d,[&]{
            auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
            auto *picker=named<CatalogPicker>(*pd,u"Label stock choices"_s);
            auto *buttons=pd->findChild<QDialogButtonBox *>();
            if(picker&&buttons&&selectChoice(*picker,marker)){
                selected=true;buttons->button(QDialogButtonBox::Ok)->click();
            }else pd->reject();
        });
        browse->click();
        if(!selected||stock->currentData().toString()!=marker){d->reject();return;}
        text->setPlainText(u"ABC\nD"_s);source->setCurrentIndex(1);printed->setText(u"12"_s);
        from->setCurrentIndex(1);gap->setText(u"20"_s);
        bool valid=true;
        const auto put=[&](QString caption,QString value){
            if(auto *edit=named<QLineEdit>(*d,caption))edit->setText(value);else valid=false;
        };
        put(u"Measured uniform round substrate OD beneath marker"_s,u"6.35"_s);
        put(u"Measured pre-recovery printed height"_s,u"3"_s);
        put(u"Measured installed text height"_s,u"3"_s);
        put(u"Maximum radial label build including overlap"_s,u"0.25"_s);
        put(u"Measured maximum OD over label"_s,u"6.85"_s);
        put(u"Measured minimum OD at cover end A"_s,u"6.35"_s);
        put(u"Measured minimum OD at cover end B"_s,u"6.35"_s);
        put(u"Maximum OD tube must pass"_s,u"7.2"_s);
        put(u"Documented diametrical slide allowance"_s,u"0.2"_s);
        put(u"Documented diametrical grip allowance"_s,u"0.2"_s);
        put(u"Expected service temperature"_s,u"25"_s);
        put(u"Printer and media measurement reference"_s,u"Synthetic fixture inputs only; not installed measurements"_s);
        for(auto *c:d->findChildren<QCheckBox *>())
            if(c->text().startsWith(u"Installation process reviewed"_s))c->setChecked(true);
        auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);
        auto *markerRec=named<QLabel>(*d,u"Recommended label"_s);
        auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
        qInfo()<<"Fixture creation recommendations"<<(markerRec?markerRec->text():QString())<<(rec?rec->text():QString());
        valid &= rec&&rec->text().contains(u"NB16104001"_s)&&markerRec&&markerRec->text().contains(u"18057"_s)&&use&&use->isEnabled();
        if(!valid||!box->button(QDialogButtonBox::Ok)->isEnabled()){d->reject();return;}
        QTimer::singleShot(0,d,[]{
            if(auto *msg=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                if(auto *apply=msg->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else msg->reject();
            }
        });
        box->button(QDialogButtonBox::Ok)->click();created=true;
        if(d->isVisible())d->reject();
    });
    add->click();QVERIFY(created);
    QCOMPARE(doc.model()->harness().accessories.size(),size_t(1));
    const auto starting=doc.model()->harness().accessories.front();
    QCOMPARE(starting.partNumber,u"18057"_s);QVERIFY(starting.coverSleevingId.isEmpty());
    QTemporaryDir temp;QVERIFY(temp.isValid());
    const auto out=qEnvironmentVariable("TBH_CATALOG_SCREENSHOT_DIR");
    const auto folder=out.isEmpty()?temp.path():out;
    QVERIFY(QDir().mkpath(folder));
    const auto fixture=QDir(folder).filePath(u"CatalogReview121_Label_Test.tbh"_s);
    QString error;QVERIFY2(doc.saveAs(fixture,&error),qPrintable(error));
    initial.hide();
    // Reopen from disk via the normal MainWindow path. Test the real
    // selected label Properties editor, both modal Browse views and explicit Use.
    Theme theme;MainWindow window(&theme);
    QVERIFY(window.openFile(fixture));
    auto *reopened=window.findChild<Document *>();auto *layout=window.findChild<LayoutEditor *>();
    auto *selection=window.findChild<SelectionModel *>();
    QVERIFY(reopened&&layout&&selection);
    QCOMPARE(reopened->model()->harness().accessories.front(),starting);
    auto *view=layout->view();QVERIFY(view);
    for(auto *tabs:window.findChildren<QTabWidget *>())
        if(tabs->indexOf(layout)>=0)tabs->setCurrentWidget(layout);
    window.resize(window.screen()->availableGeometry().size().boundedTo(QSize(1200,800)));
    window.show();QVERIFY(QTest::qWaitForWindowExposed(&window));
    view->zoomToFit();QTest::qWait(60);
    LayoutSegmentItem *line=nullptr;LayoutAccessoryItem *tag=nullptr;
    for(auto *item:view->scene()->items()){
        if(item->type()==LayoutSegmentItemType)line=static_cast<LayoutSegmentItem *>(item);
        if(item->type()==LayoutAccessoryItemType)tag=static_cast<LayoutAccessoryItem *>(item);
    }
    QVERIFY(line&&tag);
    const auto capture=[&](QWidget *widget,const QString &name){
        if(out.isEmpty())return true;
        QTest::qWait(30);return widget->grab().save(QDir(out).filePath(name));
    };
    Selection selected;selected.layoutSegments.insert(branch.id);selection->setSelection(selected);
    QVERIFY(selection->selection().layoutSegments.contains(branch.id));
    // The hosted desktop is sometimes only 1024 pixels wide. Capture
    // a close-up of the real scene as well as the full Properties screen.
    // The scene is rendered to a raster paint device to avoid relying on
    // the host's native window backing store for the tiny canvas.
    QVERIFY(capture(&window,u"positive-label-branch-properties.png"_s));
    if(!out.isEmpty()){
        QRectF bounds=line->sceneBoundingRect().united(tag->sceneBoundingRect());
        for(auto *item:view->scene()->items())
            if(item->type()==LayoutNodeItemType)bounds|=item->sceneBoundingRect();
        bounds=bounds.adjusted(-35,-35,35,35);
        QImage image(1200,400,QImage::Format_ARGB32_Premultiplied);
        image.fill(window.palette().color(QPalette::Base));
        QPainter painter(&image);
        painter.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        view->scene()->render(&painter,QRectF(0,0,image.width(),image.height()),bounds,Qt::KeepAspectRatio);
        painter.end();
        QVERIFY(image.save(QDir(out).filePath(u"positive-label-branch.png"_s)));
    }
    bool checked=false,applied=false;
    QTimer::singleShot(0,&window,[&]{
        auto *d=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!d)return;
        auto *stock=named<QComboBox>(*d,u"Label Type"_s);
        auto *parts=named<QComboBox>(*d,u"Clear heat-shrink part"_s);
        auto *rec=named<QLabel>(*d,u"Recommended clear protection"_s);
        auto *markerRec=named<QLabel>(*d,u"Recommended label"_s);
        auto *use=named<QPushButton>(*d,u"Use recommended clear protection"_s);
        auto *box=d->findChild<QDialogButtonBox *>();
        if(!stock||!parts||!rec||!markerRec||!use||!box){d->reject();return;}
        qInfo()<<"Reopened editor label"<<markerRec->text()<<"clear"<<rec->text();
        bool valid=markerRec->text().contains(u"18057"_s)&&rec->text().contains(u"NB16104001"_s)
            &&stock->currentData().toString()==marker&&parts->currentData().toString().isEmpty()&&use->isEnabled();
        valid &= capture(d,u"positive-label-editor.png"_s);
        const auto badge=[&](QString buttonName,QString pickerName,QString expected,QString file){
            auto *button=named<QPushButton>(*d,buttonName);if(!button)return false;
            bool found=false;
            QTimer::singleShot(0,d,[&]{
                auto *pd=qobject_cast<QDialog *>(QApplication::activeModalWidget());if(!pd)return;
                if(auto *picker=named<CatalogPicker>(*pd,pickerName)){
                    auto *list=results(*picker);QStringList tagged;
                    for(int i=0;list&&i<list->count();++i){
                        auto *row=list->item(i);
                        if(row->text().contains(u"(Recommended)"_s)){
                            tagged<<row->data(Qt::UserRole).toString();list->scrollToItem(row);
                            qInfo()<<"Browse recommendation"<<row->text();
                        }
                    }
                    found=tagged==QStringList{expected}&&capture(pd,file);
                }
                pd->reject();
            });
            button->click();return found;
        };
        valid &= badge(u"Browse label stock catalog"_s,u"Label stock choices"_s,marker,u"positive-label-browse.png"_s);
        valid &= badge(u"Browse clear protection catalog"_s,u"Clear protection choices"_s,cover,u"positive-cover-browse.png"_s);
        valid &= parts->currentData().toString().isEmpty()&&use->isEnabled();
        if(!valid){d->reject();return;}
        checked=true;use->click();
        applied=parts->currentData().toString()==cover&&!use->isEnabled()&&box->button(QDialogButtonBox::Ok)->isEnabled()
            &&capture(d,u"positive-cover-assigned.png"_s);
        qInfo()<<"Assigned clear cover"<<parts->currentText();
        if(!applied){d->reject();return;}
        QTimer::singleShot(0,d,[&]{
            if(auto *msg=qobject_cast<QMessageBox *>(QApplication::activeModalWidget())){
                applied &= capture(msg,u"positive-cover-installation-review.png"_s);
                if(auto *apply=msg->findChild<QPushButton *>(u"applyLabelSettings"_s))apply->click();else msg->reject();
            }
        });
        box->button(QDialogButtonBox::Ok)->click();
        if(d->isVisible())d->reject();
    });
    Selection labelSelected;labelSelected.accessories.insert(starting.id);selection->setSelection(labelSelected);
    auto *props=window.findChild<PropertiesPanel *>();QVERIFY(props);
    auto *panel=qobject_cast<AccessoryPanel *>(props->currentWidget());QVERIFY(panel);
    QPushButton *edit=nullptr;for(auto *button:panel->findChildren<QPushButton *>())
        if(button->text().startsWith(u"Size Label / Clear Cover"))edit=button;
    QVERIFY(edit);edit->click();
    QVERIFY(checked&&applied);
    QCOMPARE(reopened->model()->harness().accessories.front().coverSleevingId,cover);
    QVERIFY2(reopened->saveAs(temp.filePath(u"applied.tbh"_s),&error),qPrintable(error));
    Document persisted;QVERIFY2(persisted.open(temp.filePath(u"applied.tbh"_s),&error),qPrintable(error));
    QCOMPARE(persisted.model()->harness().accessories.front().coverSleevingId,cover);
    QCOMPARE(persisted.model()->harness().accessories.front().partNumber,u"18057"_s);
    const auto untouched=io::readTbhFile(fixture,&error);QVERIFY(untouched);
    QCOMPARE(untouched->accessories.front(),starting);
    qInfo()<<"Saved customer fixture"<<fixture<<"retains unassigned clear cover; assigned copy reopened successfully";
}

