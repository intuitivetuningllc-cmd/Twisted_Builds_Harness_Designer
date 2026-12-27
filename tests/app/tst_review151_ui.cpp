// SPDX-License-Identifier: GPL-3.0-or-later
#include "Document.h"
#include "../BootAssemblyFixtures.h"
#include <QCheckBox>
#include <QGroupBox>
#include <QScrollBar>
#include "DevelopmentProfile.h"
#include "LibraryStore.h"
#include "ui/AmperageDialog.h"
#include "ui/SensorSetup.h"
#include "ui/DrawingFrame.h"
#include "commands/SensorCommands.h"
#include "schematic/SchematicScene.h"
#include "schematic/SchematicView.h"
#include "SelectionModel.h"
#include "ui/LibraryDialog.h"
#include "ui/CatalogPage.h"
#include "ui/properties/HousingBootPanel.h"
#include "ui/properties/ConnectorPanel.h"
#include "io/Review151.h"
#include "io/Interchange.h"
#include "io/DeviceDefinition.h"
#include "io/TbhFile.h"
#include "model/Library.h"
#include "model/ConnectorCatalog.h"
#include "calc/Protection.h"
#include "calc/Amperage.h"
#include "bom/Bom.h"
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QMenu>
#include <QAction>
#include <QSettings>
#include <QProcess>
#include <QThread>
#include <QTableWidget>
#include <QTimer>
#include <QtTest>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QTabWidget>
#include <QTextBrowser>
#include <QListWidget>
#include <QDoubleSpinBox>
#include <QPushButton>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

class Review151Ui : public QObject
{
    Q_OBJECT
    QTemporaryDir profile;
    Library stock;
    QUrl link;
    const QString output = qEnvironmentVariable("TBH_151_SCREENSHOTS");
    void screenshot(QWidget &widget, const QString &name)
    {
        if (output.isEmpty()) return;
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        QTest::qWait(100);
        QVERIFY(widget.grab().save(QDir(output).filePath(name+u".png"_s)));
    }
    const QJsonObject *part(QStringView order) const
    {
        for (const auto &record : stock.catalogParts)
            if (record.value(u"partNumber").toString()==order) return &record;
        return nullptr;
    }
    Connector device(const QString &id, const QString &role)
    {
        for (const auto &def : io::deviceDefinitions()) {
            if (def.id!=id) continue;
            for (const auto &port : def.connectors) {
                if (port.role!=role) continue;
                Connector c;
                c.id=role;
                c.label=role;
                c.deviceMember=DeviceMembership{u"fixture"_s,id,def.definitionVersion,role,def.source.revision,
                    def.source.url.toString(),port.functionPage,{}};
                for (const auto &p : port.pins) {
                    Pin pin;
                    pin.id=pin.label=p.label.isEmpty()?role+QString::number(p.position):p.label;
                    pin.baseFunction=p.baseFunction;
                    c.pins.push_back(pin);
                }
                return c;
            }
        }
        return {};
    }

private slots:
    void initTestCase()
    {
        QVERIFY(profile.isValid());
        QVERIFY(configureIsolatedProfile(profile.path()));
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"review151"_s);
        QString error;
        stock = libraryStore::defaultLibrary(&error);
        QVERIFY2(error.isEmpty(),qPrintable(error));
        QCOMPARE(stock.catalogParts.size(),size_t(2048));
        if (!output.isEmpty()) QVERIFY(QDir().mkpath(output));
    }

    void projectInterchange()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto original=directory.filePath(u"original.tbh"_s);
        const auto exchange=directory.filePath(u"project.json"_s);
        const auto restored=directory.filePath(u"restored.tbh"_s);
        Document doc;
        QString error;
        QVERIFY2(doc.saveAs(original,&error),qPrintable(error));
        QVERIFY2(doc.exportInterchange(exchange,&error),qPrintable(error));
        QCOMPARE(doc.filePath(),original);
        QVERIFY(!doc.isModified());
        const auto bytes=io::interchange::read(exchange,&error);
        auto project=io::interchange::importProject(bytes,&error);
        QVERIFY2(project,qPrintable(error));
        doc.importInterchange(std::move(*project));
        QVERIFY(doc.isModified());
        QVERIFY(doc.filePath().isEmpty());
        QVERIFY2(doc.saveAs(restored,&error),qPrintable(error));
        QVERIFY2(doc.open(restored,&error),qPrintable(error));
        QVERIFY(!doc.isModified());
        QCOMPARE(io::interchange::exportProject(doc.model()->harness()),bytes);
    }

    void interruptedLibraryCommit()
    {
        const auto childPath=qEnvironmentVariable("TBH_151_INTERRUPTION_PROFILE");
        QString error;
        if (!childPath.isEmpty()) {
            QVERIFY(configureIsolatedProfile(childPath));
            auto original=libraryStore::loadUserLibrary(&error);
            QVERIFY2(error.isEmpty(),qPrintable(error));
            auto edited=original;
            edited.catalogParts.front()[u"userLabel"]=u"Uncommitted fixture edit"_s;
            const auto pause=[&] {
                QFile ready(QDir(childPath).filePath(u"staged"_s));
                QVERIFY(ready.open(QIODevice::WriteOnly));
                ready.close();
                QThread::sleep(20);
            };
            QVERIFY(libraryStore::saveUserLibrary(edited,&error,&original,pause));
            return;
        }
        const auto path=profile.filePath(u"interruption"_s);
        QVERIFY(configureIsolatedProfile(path));
        const auto restore=qScopeGuard([this]{ configureIsolatedProfile(profile.path()); });
        QVERIFY2(libraryStore::saveUserLibrary(stock,&error),qPrintable(error));
        const auto readFile=[](const QString &path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        const auto before=readFile(libraryStore::userLibraryPath());
        QVERIFY(!before.isEmpty());
        QProcess process;
        auto env=QProcessEnvironment::systemEnvironment();
        env.insert(u"TBH_151_INTERRUPTION_PROFILE"_s,path);
        env.remove(u"TBH_151_SCREENSHOTS"_s);
        env.insert(u"QT_QPA_PLATFORM"_s,u"offscreen"_s);
        process.setProcessEnvironment(env);
        process.start(QCoreApplication::applicationFilePath(),{u"interruptedLibraryCommit"_s,u"-o"_s,
            profile.filePath(u"interruption-report.txt"_s)+u",txt"_s});
        QVERIFY(process.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(QDir(path).filePath(u"staged"_s)),12000);
        QVERIFY(process.state()==QProcess::Running);
        process.kill();
        QVERIFY(process.waitForFinished());
        QCOMPARE(readFile(libraryStore::userLibraryPath()),before);
        QCOMPARE(readFile(libraryStore::userLibraryBackupPath()),before);
        const auto reopened=libraryStore::loadUserLibrary(&error);
        QVERIFY2(error.isEmpty(),qPrintable(error));
        QCOMPARE(reopened,stock);
        auto changed=reopened;
        changed.catalogParts.front()[u"userLabel"]=u"Committed after restart"_s;
        QVERIFY2(libraryStore::saveUserLibrary(changed,&error,&reopened),qPrintable(error));
        QCOMPARE(libraryStore::loadUserLibrary(&error),changed);
    }

    void carryoverReview()
    {
        const auto rows=io::review::index().value(u"carryover").toObject();
        QCOMPARE(rows.size(),4227);
        int attached=0;
        QHash<QString,const QJsonObject *> byRef;
        for (const auto &article : stock.catalogParts) byRef.insert(catalogReference(article),&article);
        for (auto it=rows.begin();it!=rows.end();++it) {
            const auto record=it.value().toObject();
            QCOMPARE(record.value(u"auto_select").toString(),u"No"_s);
            QCOMPARE(record.value(u"installed_approved").toString(),u"No"_s);
            if (!record.contains(u"articleRef")) continue;
            ++attached;
            const auto *article=byRef.value(record.value(u"articleRef").toString());
            QVERIFY(article);
            QCOMPARE(article->value(u"manufacturer"),record.value(u"maker"));
            QCOMPARE(article->value(u"partNumber"),record.value(u"article"));
        }
        QCOMPARE(attached,2672);
        const auto key=u"TB150-M0001"_s;
        auto staged=stock;
        const auto fields=io::review::evidenceFields(staged,u"carryover",key);
        QVERIFY(!fields.empty());
        QVERIFY(io::review::evidenceFields(staged,u"carryover",u"TB150-C0001").empty());
        const auto chosen=std::find_if(fields.begin(),fields.end(),[](const auto &field){ return field.field==u"wire_od_min_mm"; });
        QVERIFY(chosen!=fields.end());
        QVERIFY(io::review::acceptEvidence(staged,{*chosen}));
        QCOMPARE(io::review::acceptedEvidence(staged,u"carryover",key).value(u"wire_od_min_mm").toString(),u"1.2192"_s);
        QVERIFY(staged.catalogParts==stock.catalogParts);
        const auto recovered=io::interchange::importLibrary(io::interchange::exportLibrary(staged),nullptr);
        QVERIFY(recovered);
        QCOMPARE(io::review::acceptedEvidence(*recovered,u"carryover",key),io::review::acceptedEvidence(staged,u"carryover",key));
        LibraryDialog dialog(*recovered);
        QAction *action=nullptr;
        for (auto *button : dialog.findChildren<QPushButton *>()) {
            if (!button->menu()) continue;
            for (auto *entry : button->menu()->actions())
                if (entry->text().startsWith(u"Review contact and material evidence")) action=entry;
        }
        QVERIFY(action);
        bool verified=false;
        QTimer::singleShot(0,&dialog,[&] {
            auto *modal=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(modal);
            const auto close=qScopeGuard([&]{modal->reject();});
            auto *search=modal->findChild<QLineEdit *>();
            auto *table=modal->findChild<QTableWidget *>();
            auto *details=modal->findChild<QTextBrowser *>();
            QVERIFY(search && table && details);
            search->setText(key);
            QCOMPARE(table->rowCount(),1);
            QVERIFY(details->toPlainText().contains(u"Accepted · wire_od_min_mm"));
            search->setText(u"AT27-005-1200"_s);
            QVERIFY(table->rowCount()>=3);
            screenshot(*modal,u"Carryover-review"_s);
            search->setText(u"TB150-C0001"_s);
            QCOMPARE(table->rowCount(),1);
            QVERIFY(details->toPlainText().contains(u"Review only"));
            verified=true;
        });
        action->trigger();
        QVERIFY(verified);
    }

    void stagedReview()
    {
        LibraryDialog dialog(stock);
        auto *tabs=dialog.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
        auto *browser=dialog.findChild<SensorBrowser *>();
        QVERIFY(tabs && browser);
        tabs->setCurrentWidget(browser);
        browser->select(u"S0002"_s);
        QAction *review=nullptr,*add=nullptr;
        for (auto *button : dialog.findChildren<QPushButton *>()) {
            if (!button->menu()) continue;
            for (auto *action : button->menu()->actions()) {
                if (action->text().startsWith(u"Review selected evidence")) review=action;
                if (action->text().startsWith(u"Add custom sensor")) add=action;
            }
        }
        QVERIFY(review && add);
        const auto stage = [&](bool apply) {
            bool observed=false;
            QTimer::singleShot(0,&dialog,[&] {
                auto *modal=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(modal);
                const auto close=qScopeGuard([&]{if (!observed) modal->reject();});
                auto *table=modal->findChild<QTableWidget *>();
                QVERIFY(table && table->rowCount()>0);
                QCOMPARE(table->item(0,0)->checkState(),Qt::Unchecked);
                table->item(0,0)->setCheckState(Qt::Checked);
                screenshot(*modal,u"Supplemental-review"_s);
                observed=true;
                if (apply) modal->accept();
                else modal->reject();
            });
            review->trigger();
            QVERIFY(observed);
        };
        stage(false);
        QCOMPARE(dialog.library(),stock);
        stage(true);
        QCOMPARE(io::review::acceptedEvidence(dialog.library(),u"sensors",u"S0002").size(),1);
        QVERIFY(dialog.library().catalogParts==stock.catalogParts);
        bool saved=false;
        QTimer::singleShot(0,&dialog,[&]{
            auto *modal=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(modal);
            const auto close=qScopeGuard([&]{if (!saved) modal->reject();});
            for (auto *item : modal->findChildren<QLineEdit *>()) {
                if (item->accessibleName()==u"Manufacturer") item->setText(u"Fixture"_s);
                if (item->accessibleName()==u"Full order code") item->setText(u"001-A"_s);
            }
            saved=true;
            modal->accept();
        });
        add->trigger();
        QVERIFY(saved);
        QCOMPARE(dialog.library().libraryExtra.value(u"sensorRecords").toArray().size(),1);
        auto *search=browser->findChild<QLineEdit *>();
        QVERIFY(search);
        search->setText(u"001-A"_s);
        QCOMPARE(browser->record().value(u"part").toString(),u"001-A"_s);
        QCOMPARE(browser->record().value(u"status").toString(),u"hold"_s);
        const auto staged=dialog.library();
        dialog.reject();
        LibraryDialog reopened(staged);
        QCOMPARE(io::review::acceptedEvidence(reopened.library(),u"sensors",u"S0002").size(),1);
        QCOMPARE(io::review::sensorSearch(reopened.library(),u"001-A").size(),1);
        QSettings().remove(u"catalog/categoryId"_s);
    }

    void tabsAndSearch()
    {
        LibraryDialog dialog(stock);
        auto *tabs = dialog.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
        QVERIFY(tabs);
        QStringList labels;
        QSet<QString> ids;
        for (int i=0;i<tabs->count();++i) {
            labels << tabs->tabText(i).remove(u'&');
            const auto id=tabs->widget(i)->property("categoryId").toString();
            QVERIFY(!id.isEmpty()&&!ids.contains(id));
            ids.insert(id);
        }
        QCOMPARE(labels.takeFirst(),u"Full Catalog"_s);
        QCOMPARE(tabs->currentWidget()->property("categoryId").toString(),u"catalog"_s);
        auto sorted=labels;
        sorted.sort(Qt::CaseInsensitive);
        QCOMPARE(labels,sorted);
        auto *sensors=dialog.findChild<SensorBrowser *>();
        QVERIFY(sensors);
        tabs->setCurrentWidget(sensors);
        auto *search=sensors->findChild<QLineEdit *>();
        QVERIFY(search);
        search->setText(u"153299"_s);
        QCOMPARE(sensors->selectedId(),u"S0030"_s);
        screenshot(dialog,u"Library-Sensors"_s);
        search->setText(u"0 280 130 039"_s);
        QCOMPARE(sensors->selectedId(),u"S0002"_s);
        screenshot(dialog,u"Sensor-Bosch"_s);
        dialog.reject();
        LibraryDialog reopened(stock);
        auto *restored=reopened.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
        QCOMPARE(restored->currentWidget()->property("categoryId").toString(),u"sensors"_s);
        auto *first = new QWidget(restored);
        first->setProperty("categoryId",u"extra-z"_s);
        restored->addTab(first,u"&Aardvark"_s);
        auto *second = new QWidget(restored);
        second->setProperty("categoryId",u"extra-a"_s);
        restored->addTab(second,u"aardvark"_s);
        QTRY_COMPARE(restored->indexOf(second),1);
        QCOMPARE(restored->indexOf(first),2);
        QCOMPARE(restored->currentWidget()->property("categoryId").toString(),u"sensors"_s);
        restored->setTabText(1,u"Zoology"_s);
        reopened.show();
        QVERIFY(QTest::qWaitForWindowExposed(&reopened));
        QTRY_COMPARE(restored->indexOf(second),restored->count()-1);
        QCOMPARE(restored->currentWidget()->property("categoryId").toString(),u"sensors"_s);
        QSettings().remove(u"catalog/categoryId"_s);
    }

    void importedCategoryViews()
    {
        QSettings settings;
        settings.remove(u"catalog/categoryId"_s);
        const auto cleanup = qScopeGuard([] {
            QSettings().remove(u"catalog/categoryId"_s);
            QSettings().remove(u"catalog/views/view-a"_s);
            QSettings().remove(u"catalog/views/view-b"_s);
            QSettings().remove(u"catalog/views/view-z"_s);
        });
        auto incoming = stock;
        incoming.libraryExtra[u"catalogCategoryViews151"] = QJsonArray{
            QJsonObject{{u"id"_s,u"z"_s},{u"title"_s,u"Zulu"_s},{u"category"_s,u"wires-cables"_s}},
            QJsonObject{{u"id"_s,u"b"_s},{u"title"_s,u"&Aardvark"_s},{u"category"_s,u"connectors"_s}},
            QJsonObject{{u"id"_s,u"a"_s},{u"title"_s,u"aardvark"_s},{u"category"_s,u"connectors"_s}},
            QJsonObject{{u"id"_s,u"a"_s},{u"title"_s,u"Duplicate"_s},{u"category"_s,u"connectors"_s}},
            QJsonObject{{u"id"_s,u"other"_s},{u"title"_s,u"Full &Catalog"_s},{u"category"_s,u"connectors"_s}}};
        QString error;
        const auto imported = io::interchange::importLibrary(io::interchange::exportLibrary(incoming),&error);
        QVERIFY2(imported,qPrintable(error));
        QCOMPARE(imported->catalogParts,stock.catalogParts);
        LibraryDialog dialog(*imported);
        auto *tabs = dialog.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
        auto *catalog = dialog.findChild<CatalogPage *>();
        QVERIFY(tabs && catalog);
        QCOMPARE(tabs->widget(0)->property("categoryId").toString(),u"catalog"_s);
        QCOMPARE(tabs->widget(1)->property("categoryId").toString(),u"view-a"_s);
        QCOMPARE(tabs->widget(2)->property("categoryId").toString(),u"view-b"_s);
        QCOMPARE(tabs->widget(tabs->count()-1)->property("categoryId").toString(),u"view-z"_s);
        const auto count = tabs->count();
        const auto findSearch = [](LibraryDialog &window) -> QLineEdit * {
            for (auto *field : window.findChildren<QLineEdit *>())
                if (field->accessibleName() == u"Search parts and sources") return field;
            return nullptr;
        };
        QComboBox *filter = nullptr;
        for (auto *box : catalog->findChildren<QComboBox *>())
            if (box->accessibleName() == u"Catalog category") filter = box;
        auto *search = findSearch(dialog);
        QVERIFY(filter && search);
        tabs->setCurrentIndex(1);
        QCOMPARE(filter->currentData().toString(),u"connectors"_s);
        search->setText(u"DT04-3P"_s);
        tabs->setCurrentIndex(2);
        QCOMPARE(filter->currentData().toString(),u"connectors"_s);
        QVERIFY(search->text().isEmpty());
        tabs->setCurrentIndex(count-1);
        QCOMPARE(filter->currentData().toString(),u"wires-cables"_s);
        tabs->setCurrentIndex(1);
        QCOMPARE(search->text(),u"DT04-3P"_s);
        catalog->reload();
        catalog->reload();
        QCOMPARE(tabs->count(),count);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QHash<QString,QPushButton *> categoryButtons;
        for (auto *button : dialog.findChildren<QPushButton *>()) {
            const auto id = button->property("categoryId").toString();
            if (!id.isEmpty()) categoryButtons.insert(id,button);
        }
        QCOMPARE(categoryButtons.size(),count);
        categoryButtons.value(u"catalog"_s)->setFocus();
        for (int i = 1; i < count; ++i) {
            QTest::keyClick(dialog.windowHandle(),Qt::Key_Tab);
            QCOMPARE(dialog.focusWidget(),categoryButtons.value(tabs->widget(i)->property("categoryId").toString()));
        }
        for (int i = count-2; i >= 0; --i) {
            QTest::keyClick(dialog.windowHandle(),Qt::Key_Backtab,Qt::ShiftModifier);
            QCOMPARE(dialog.focusWidget(),categoryButtons.value(tabs->widget(i)->property("categoryId").toString()));
        }
        QCOMPARE(tabs->currentWidget()->property("categoryId").toString(),u"view-a"_s);
        auto *results = catalog->findChild<QTableWidget *>();
        QVERIFY(results);
        QVERIFY(results->rowCount() > 0);
        for (auto direction : {Qt::Key_Tab,Qt::Key_Backtab}) {
            results->setFocus();
            QTRY_COMPARE(dialog.focusWidget(),static_cast<QWidget *>(results));
            QTest::keyClick(dialog.windowHandle(),direction,
                            direction == Qt::Key_Backtab ? Qt::ShiftModifier : Qt::NoModifier);
            QVERIFY(dialog.focusWidget() && dialog.focusWidget() != results);
        }
        dialog.reject();
        LibraryDialog reopened(*imported);
        auto *restored = reopened.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
        QCOMPARE(restored->count(),count);
        QCOMPARE(restored->currentWidget()->property("categoryId").toString(),u"view-a"_s);
        QVERIFY(findSearch(reopened));
        QCOMPARE(findSearch(reopened)->text(),u"DT04-3P"_s);
        LibraryDialog removed(stock);
        auto *fallback = removed.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
        QCOMPARE(fallback->currentWidget()->property("categoryId").toString(),u"catalog"_s);
    }

    void fullCatalog()
    {
        QSettings settings;
        settings.remove(u"catalog/views"_s);
        settings.setValue(u"catalog/categoryId"_s,0);
        const auto cleanup = qScopeGuard([] {
            QSettings().remove(u"catalog/views"_s);
            QSettings().remove(u"catalog/sensors"_s);
            QSettings().remove(u"catalog/categoryId"_s);
        });
        auto fixture = stock;
        const QJsonObject custom{{u"id"_s,u"user-QA-light"_s},{u"origin"_s,u"user"_s},
            {u"brand"_s,u"QA"_s},{u"part"_s,u"QA-101"_s},{u"kind"_s,u"Light sensor"_s},
            {u"aliases"_s,QJsonArray{u"E46 light sensor"_s,u"E46 lamp"_s}}};
        QVERIFY(io::review::saveCustomSensor(fixture,custom));
        LibraryDialog dialog(fixture);
        auto *page=dialog.findChild<CatalogPage *>();
        auto *table=page->findChild<QTableWidget *>();
        auto *search=page->findChild<QLineEdit *>();
        auto *tabs=dialog.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
        QVERIFY(table && search && tabs);
        QCOMPARE(tabs->currentIndex(),0);
        QCOMPARE(settings.value(u"catalog/categoryId"_s).toString(),u"catalog"_s);
        QSet<QString> identities;
        for(int row=0; row<table->rowCount(); ++row) {
            const auto key=table->item(row,0)->data(Qt::UserRole+1).toString();
            QVERIFY(!key.isEmpty() && !identities.contains(key));
            identities.insert(key);
        }
        QVERIFY(identities.contains(u"sensor:S0030"_s));
        QVERIFY(identities.contains(u"device:ecumaster.emu-pro-8/1"_s));
        qInfo() << "Full Catalog" << identities.size() << "physical stock" << stock.catalogParts.size();
        for (const auto &term : {u"e46, sensor"_s,u"SENSOR e46"_s,u"e46, lig"_s}) {
            search->setText(term);
            int found=0;
            for(int row=0; row<table->rowCount(); ++row)
                if (table->item(row,0)->data(Qt::UserRole+1)==u"sensor:user-QA-light"_s) ++found;
            QCOMPARE(found,1);
        }
        search->setText(u"e46 sensor unmatched1234"_s);
        QCOMPARE(table->rowCount(),0);
        search->setText(u"DTM06-4S-E003"_s);
        QCOMPARE(table->item(0,2)->text(),u"2298287-1"_s);
        search->setText(u"153299"_s);
        table->selectRow(0);
        QCOMPARE(page->selectedArticle().value(u"sensorId").toString(),u"S0030"_s);
        page->reload();
        QCOMPARE(page->selectedArticle().value(u"sensorId").toString(),u"S0030"_s);
        dialog.reject();
        LibraryDialog reopened(fixture);
        auto *saved=reopened.findChild<CatalogPage *>();
        QCOMPARE(saved->findChild<QLineEdit *>()->text(),u"153299"_s);
        QCOMPARE(saved->selectedArticle().value(u"sensorId").toString(),u"S0030"_s);
        for (auto *button : saved->findChildren<QPushButton *>()) {
            if (button->text()==u"Open sensor") button->click();
        }
        QCOMPARE(reopened.findChild<SensorBrowser *>()->selectedId(),u"S0030"_s);
        QCOMPARE(reopened.library().catalogParts.size(),stock.catalogParts.size());
        reopened.reject();
        settings.setValue(u"catalog/categoryId"_s,u"missing-category"_s);
        LibraryDialog fallback(fixture);
        QCOMPARE(fallback.findChild<QTabWidget *>(u"partsCategoryTabs"_s)->currentIndex(),0);
        for (auto *button : fallback.findChild<CatalogPage *>()->findChildren<QPushButton *>()) {
            if (button->text()==u"Clear filters") button->click();
        }
        fallback.reject();
        LibraryDialog cleared(fixture);
        QVERIFY(cleared.findChild<CatalogPage *>()->findChild<QLineEdit *>()->text().isEmpty());
    }

    void sensorLinkNavigation()
    {
        QDesktopServices::setUrlHandler(u"https"_s,this,"captureLink");
        const auto restore = qScopeGuard([] { QDesktopServices::unsetUrlHandler(u"https"_s); });
        LibraryDialog dialog(stock);
        auto *browser = dialog.findChild<SensorBrowser *>();
        dialog.findChild<QTabWidget *>(u"partsCategoryTabs"_s)->setCurrentWidget(browser);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto *field = browser->findChild<QLineEdit *>();
        auto *details = browser->findChild<QTextBrowser *>();
        auto *results = browser->findChild<QListWidget *>();
        for (const auto &term : {u"153299"_s, u"0 280 130 039"_s, u"HT-010610"_s}) {
            field->setText(term);
            field->setFocus();
            QTest::keyClick(dialog.windowHandle(),Qt::Key_Tab);
            QCOMPARE(dialog.focusWidget(),results);
            QTest::keyClick(dialog.windowHandle(),Qt::Key_Tab);
            QCOMPARE(dialog.focusWidget(),details);
            QList<int> anchors;
            for (int step=0;step<12 && dialog.focusWidget()==details;++step) {
                QTest::keyClick(dialog.windowHandle(),Qt::Key_Tab);
                const auto cursor=details->textCursor();
                qInfo() << "Forward" << term << step << dialog.focusWidget()->accessibleName()
                        << cursor.selectionStart() << cursor.selectionEnd() << details->document()->characterCount();
                if (dialog.focusWidget()==details && cursor.hasSelection()) {
                    QVERIFY(!cursor.charFormat().anchorHref().isEmpty());
                    QVERIFY(!anchors.contains(cursor.selectionStart()));
                    anchors.append(cursor.selectionStart());
                    if (anchors.size()==1) {
                        link = {};
                        QTest::keyClick(dialog.windowHandle(),Qt::Key_Return);
                        QCOMPARE(link,QUrl(cursor.charFormat().anchorHref()));
                    }
                }
            }
            QVERIFY(anchors.size()>=2);
            QVERIFY(dialog.focusWidget()!=details);
            QTest::keyClick(dialog.windowHandle(),Qt::Key_Backtab,Qt::ShiftModifier);
            QCOMPARE(dialog.focusWidget(),details);
            for (int step=0;step<12 && dialog.focusWidget()==details;++step)
                QTest::keyClick(dialog.windowHandle(),Qt::Key_Backtab,Qt::ShiftModifier);
            QCOMPARE(dialog.focusWidget(),results);
        }
        field->clear();
        dialog.reject();
        QSettings().remove(u"catalog/sensors"_s);
        QSettings().remove(u"catalog/categoryId"_s);
    }

    void captureLink(const QUrl &url) { link=url; }

    void restoreSensorSearch()
    {
        LibraryDialog dialog(stock);
        auto *tabs = dialog.findChild<QTabWidget *>(u"partsCategoryTabs"_s);
        auto *browser = dialog.findChild<SensorBrowser *>();
        tabs->setCurrentWidget(browser);
        browser->findChild<QLineEdit *>()->setText(u"153299"_s);
        QCOMPARE(browser->selectedId(),u"S0030"_s);
        dialog.reject();
        LibraryDialog reopened(stock);
        auto *restored = reopened.findChild<SensorBrowser *>();
        QCOMPARE(restored->findChild<QLineEdit *>()->text(),u"153299"_s);
        QCOMPARE(restored->selectedId(),u"S0030"_s);
        restored->setLibrary(stock);
        QCOMPARE(restored->selectedId(),u"S0030"_s);
        restored->findChild<QLineEdit *>()->clear();
        reopened.reject();
        LibraryDialog cleared(stock);
        QVERIFY(cleared.findChild<SensorBrowser *>()->findChild<QLineEdit *>()->text().isEmpty());
        auto *list = cleared.findChild<SensorBrowser *>()->findChild<QListWidget *>();
        cleared.show();
        QVERIFY(QTest::qWaitForWindowExposed(&cleared));
        list->setCurrentRow(100);
        const auto id = cleared.findChild<SensorBrowser *>()->selectedId();
        list->scrollToItem(list->currentItem(),QAbstractItemView::PositionAtTop);
        const int offset = list->verticalScrollBar()->value();
        QVERIFY(offset > 0);
        cleared.reject();
        LibraryDialog again(stock);
        again.show();
        QVERIFY(QTest::qWaitForWindowExposed(&again));
        auto *savedBrowser = again.findChild<SensorBrowser *>();
        QCOMPARE(savedBrowser->selectedId(),id);
        QTRY_COMPARE(savedBrowser->findChild<QListWidget *>()->verticalScrollBar()->value(),offset);
        QSettings().remove(u"catalog/sensors"_s);
        QSettings().remove(u"catalog/categoryId"_s);
    }

    void geometry()
    {
        const auto *fci=part(u"211PC249S8033");
        QVERIFY(fci);
        const auto aliases=fci->value(u"details").toObject().value(u"orderingAliases").toArray();
        QVERIFY(aliases.contains(u"13841588"_s));
        const auto *housing=part(u"DT04-3P");
        QVERIFY(housing);
        const auto review=io::review::mechanical(*housing);
        const auto sections=review.value(u"Sections").toArray();
        for (const auto &[order,perimeter] : std::initializer_list<std::pair<QString,QString>>{
                {u"4-1437290-0"_s,u"101.8646"_s}, {u"4-1437290-1"_s,u"105.5646"_s},
                {u"1473416-1"_s,u"95.4646"_s}}) {
            const auto sample = io::review::mechanical(*part(order)).value(u"Sections").toArray().at(1).toObject();
            QCOMPARE(sample.value(u"depth").toString(),u"2.137"_s);
            QCOMPARE(sample.value(u"outer_P").toString(),perimeter);
            if (order.startsWith(u"4-1437290")) {
                QCOMPARE(sample.value(u"x_span").toString(),u"29.4"_s);
                QCOMPARE(sample.value(u"y_span").toString(),u"18.3"_s);
            }
        }
        const auto hdp = io::review::mechanical(*part(u"HDP26-24-91SN-P064")).value(u"Sections").toArray().at(4).toObject();
        QCOMPARE(hdp.value(u"depth").toString(),u"7.137"_s);
        QCOMPARE(hdp.value(u"x_span").toString(),u"37.338"_s);
        QCOMPARE(sections.size(),6);
        QCOMPARE(sections[1].toObject().value(u"outer_P").toString(),u"49.218029"_s);
        QCOMPARE(sections[3].toObject().value(u"outer_P").toString(),u"63.644997"_s);
        QCOMPARE(sections[3].toObject().value(u"convex_wrap").toString(),u"54.643074"_s);
        for (const auto &order : {u"211PC249S8033"_s,u"211PC249S8053"_s,u"61131378401"_s,u"61131378417"_s,u"61131378419"_s}) {
            const auto *item=part(order);
            QVERIFY(item);
            const auto data=io::review::mechanical(*item);
            QVERIFY(!data.value(u"Final5").toArray().isEmpty());
            QVERIFY(data.value(u"Sections").toArray().isEmpty());
            QVERIFY(!data.value(u"Final5").toArray().first().toObject().value(u"next_check").toString().isEmpty());
        }
        for (const auto &order : {u"DT06-6S"_s,u"DT06-6S-C015"_s}) {
            const auto data=io::review::mechanical(*part(order));
            QVERIFY(!data.contains(u"Scan") && !data.contains(u"Passage"));
            QVERIFY(!data.value(u"Sections").toArray().first().toObject().contains(u"mesh_P"));
        }
        const std::vector<calc::BootOutlet> outlets{{u"J2"_s,u"J"_s,{4.50732,4.50732,true},{}}};
        auto result=calc::classifyConnectorBoot(*housing,nullptr,*part(u"806696-000"),outlets,0,false);
        QVERIFY(result.estimatedFailure);
        QVERIFY2(result.summary.contains(u"-0.79268"),qPrintable(result.summary));
        result=calc::classifyConnectorBoot(*housing,nullptr,*part(u"878798-000"),outlets,0,false);
        QVERIFY(result.supplierLead);
        QVERIFY2(result.summary.contains(u"+1.20732"),qPrintable(result.summary));
        QVERIFY(result.fit.condition.contains(u"PW2588"));
        result=calc::classifyConnectorBoot(*housing,nullptr,*part(u"RBT-DT3"),outlets,0,false);
        QVERIFY(result.supplierLead);
        QVERIFY(result.fit.condition.contains(u"PW2589"));
        for (const auto &order : {u"DT3P-BT"_s,u"DT3P-BT-BK"_s}) {
            result=calc::classifyConnectorBoot(*housing,nullptr,*part(order),outlets,0,false);
            QCOMPARE(result.state,calc::ConnectorBootCandidateState::DocumentedApplication);
        }
        for (const auto &order : {u"34791-0040"_s,u"34791-0140"_s}) {
            const auto *mini=part(order);
            QVERIFY(mini);
            const bool bridge=order==u"34791-0140";
            QCOMPARE(mini->value(u"details").toObject().value(u"mechanicalLockBridge").toBool(),bridge);
            const auto comparison=calc::classifyConnectorBoot(*mini,nullptr,*part(u"878798-000"),outlets,0,false);
            QVERIFY(comparison.fit.condition.contains(bridge ? u"16.09" : u"15.26"));
            QVERIFY(comparison.fit.condition.contains(bridge ? u"present" : u"absent"));
            QVERIFY(comparison.state!=calc::ConnectorBootCandidateState::Recommended);
            QVERIFY(comparison.fit.status!=calc::InstalledBootStatus::Fits);
        }
        const auto fixtureRoot=qEnvironmentVariable("TBH_151_FIXTURES");
        if (fixtureRoot.isEmpty()) QSKIP("Private J2 table unavailable");
        QFile j2(fixtureRoot+u"/data/J2.csv"_s);
        QVERIFY(j2.open(QIODevice::ReadOnly));
        j2.readLine();
        int failure=0,warning=0,normal=0;
        while (!j2.atEnd()) {
            const auto row=QString::fromUtf8(j2.readLine()).trimmed().split(u',');
            const auto state=calc::bootRecoveryMargin(row[4].toDouble(),row[3].toDouble());
            if (state==calc::RecoveryMargin::Outside) ++failure;
            if (state==calc::RecoveryMargin::Warning) ++warning;
            if (state==calc::RecoveryMargin::Normal) ++normal;
            QVERIFY(std::abs(row[4].toDouble()-row[3].toDouble()-row[5].toDouble())<1e-8);
            const auto *article=part(row[1]);
            QVERIFY(article);
            const auto candidate=calc::classifyConnectorBoot(*housing,nullptr,*article,outlets,0,false);
            QVERIFY(candidate.state!=calc::ConnectorBootCandidateState::Recommended);
            if (QStringList{u"608857-000"_s,u"259472-000"_s,u"975754-000"_s,u"090186-000"_s,
                            u"396040-000"_s,u"D83327-000"_s,u"D09793-000"_s}.contains(row[1])) {
                QVERIFY2(candidate.summary.contains(QString::number(row[5].toDouble(),'f',5)),qPrintable(row[1]));
                QVERIFY(candidate.fit.condition.contains(u"Chart recovery only"));
            }
        }
        QCOMPARE(failure,21);
        QCOMPARE(warning,8);
        QCOMPARE(normal,6);
    }

    void componentPairs()
    {
        const auto *housing=part(u"DTP06-4S");
        QVERIFY(housing);
        const auto pairs=io::review::componentPairs(*housing);
        QCOMPARE(pairs.size(),size_t(3));
        const QStringList straight{u"180-DTP04"_s,u"180-DTP04"_s};
        const QStringList angled{u"A90-DTP04-952B"_s,u"B90-DTP04-952B"_s};
        QVERIFY(std::find(pairs.begin(),pairs.end(),straight)!=pairs.end());
        QVERIFY(std::find(pairs.begin(),pairs.end(),angled)!=pairs.end());
        Harness harness;
        Connector connector;
        connector.id=u"DTP"_s;
        connector.label=u"DTP"_s;
        connector.partNumber=u"DTP06-4S"_s;
        connector.manufacturer=housing->value(u"manufacturer").toString();
        connector.extra[u"catalogRef"]=catalogReference(*housing);
        connector.backshellPartNumber=straight.front();
        connector.extra[u"backshellPair151"]=QJsonArray::fromStringList(straight);
        harness.connectors={connector};
        const auto straightBill=bom::buildBom(harness,stock);
        QVERIFY(std::any_of(straightBill.parts.begin(),straightBill.parts.end(),[](const auto &p){
            return p.category==bom::PartCategory::Backshell && p.quantity==2 && p.partNumber.isEmpty();
        }));
        harness.connectors.front().backshellPartNumber=angled.front();
        harness.connectors.front().extra[u"backshellPair151"]=QJsonArray::fromStringList(angled);
        const auto paired=bom::buildBom(harness,stock);
        QCOMPARE(std::count_if(paired.parts.begin(),paired.parts.end(),[](const auto &p) {
            return p.category==bom::PartCategory::Backshell && p.quantity==1 && p.partNumber.isEmpty();
        }),2);
        harness.connectors.front().extra[u"backshellPair151"]=QJsonArray{angled.front(),u"B90-DTP04"_s};
        const auto mismatch=bom::buildBom(harness,stock);
        QVERIFY(std::any_of(mismatch.parts.begin(),mismatch.parts.end(),[](const auto &p) {
            return p.category==bom::PartCategory::Backshell && p.description.contains(u"changed backshell pair");
        }));
        for (const auto &order : {u"DTP2P-BT"_s,u"DTP4P-BT"_s}) {
            const auto *boot=part(order);
            QVERIFY(boot);
            QVERIFY(!boot->value(u"details").toObject().value(u"applicationHold").toString().isEmpty());
        }
    }

    void bootInstallationPicker_data()
    {
        QTest::addColumn<int>("id");
        for (int id=1; id<=24; ++id)
            QTest::newRow(qPrintable(QStringLiteral("BOOT-%1").arg(id,2,10,QLatin1Char('0')))) << id;
    }

    void bootInstallationPicker()
    {
        QFETCH(int,id);
        using State=calc::ConnectorBootCandidateState;
        using Screen=calc::BootScreen;
        const auto assembly=testing::bootAssemblyFixture(id);
        const auto screen=calc::screenBootAssembly(assembly).result;
        const auto &h=assembly.openings[0], &j=assembly.openings[1];
        const auto maker=u"Fixture"_s;
        const auto number=u"Boot-150"_s;
        const auto source=QJsonObject{{u"authority"_s,u"manufacturer"_s},{u"kind"_s,u"drawing"_s},
            {u"url"_s,u"https://example.invalid/drawing"_s},{u"locator"_s,u"Fixture"_s}};
        const auto housing=QJsonObject{{u"category"_s,u"connectors"_s},{u"type"_s,u"connector"_s},
            {u"manufacturer"_s,maker},{u"partNumber"_s,assembly.selectedHousing},{u"verification"_s,u"reviewed"_s}};
        const auto seat=h.seat.value_or(0.);
        QJsonObject drawing{{u"housingRef"_s,catalogReference(housing)},{u"sourceIndex"_s,0},
            {u"profile"_s,assembly.circular?u"round-shrink"_s:u"rectangular-shrink"_s},
            {u"assemblySequence"_s,u"Fixture"_s},{u"processConditions"_s,u"Synthetic"_s},
            {u"orientationDeg"_s,*assembly.selectedOrientation},{u"clockingVerified"_s,true},
            {u"adhesiveVerified"_s,true},{u"installationTemperatureC"_s,100},{u"installationMinC"_s,90},
            {u"installationMaxC"_s,110},{u"operatingMinC"_s,-10},{u"operatingMaxC"_s,90},
            {u"bendRadiusMm"_s,16},{u"minimumBendRadiusMm"_s,15},{u"seatMinMm"_s,seat},
            {u"seatMaxMm"_s,seat},{u"allowedSeatMinMm"_s,1},{u"allowedSeatMaxMm"_s,20},
            {u"engagementMinMm"_s,6},{u"requiredEngagementMm"_s,6},{u"passOverMaxMm"_s,*h.obstruction+*h.margin},
            {u"suppliedMinMm"_s,*h.supplied},{u"outlets"_s,QJsonArray{QJsonObject{
                {u"label"_s,u"J"_s},{u"substrateMinMm"_s,1},{u"substrateMaxMm"_s,20}}}},
            {u"outletRoutes"_s,QJsonObject{{u"J"_s,QJsonObject{{u"passOverMaxMm"_s,*j.obstruction+*j.margin},
                                                               {u"entryLossMm"_s,*j.entryLoss}}}}}};
        if (assembly.retention) drawing[u"retentionVerified"]=*assembly.retention;
        if (assembly.latchClearance) drawing[u"clearanceVerified"]=*assembly.latchClearance;
        if (assembly.verifiedProcess) drawing[u"processVerified"]=*assembly.verifiedProcess;
        if (assembly.corners) drawing[u"cornersVerified"]=*assembly.corners;
        if (h.entryLoss) drawing[u"entryLossMm"]=*h.entryLoss;
        auto details=QJsonObject{{u"installedFit"_s,QJsonArray{drawing}}};
        if (assembly.documented && screen!=Screen::WrongHousing)
            details[u"bootApplications"]=QJsonArray{QJsonObject{{u"manufacturer"_s,maker},{u"connector"_s,assembly.housing},
                {u"basis"_s,u"manufacturer"_s},{u"mount"_s,u"direct"_s}}};
        if (assembly.conflict) details[u"applicationHold"]=u"Conflict"_s;
        const auto opening=[](const calc::BootOpening &hole) {
            return QJsonObject{{u"label"_s,hole.label},{u"axis"_s,u"diameter"_s},
                               {u"expandedIdMm"_s,*hole.supplied},{u"recoveredIdMm"_s,*hole.recovered}};
        };
        const auto boot=QJsonObject{{u"category"_s,u"boots-backshells"_s},{u"type"_s,u"connector-boot"_s},
            {u"manufacturer"_s,maker},{u"partNumber"_s,number},{u"verification"_s,u"source-backed"_s},
            {u"bootKind"_s,QString::number(*assembly.orientation)+u"-degree"_s},
            {u"serviceMinC"_s,-40},{u"serviceMaxC"_s,125},{u"details"_s,details},
            {u"sources"_s,QJsonArray{source}},{u"openings"_s,QJsonArray{opening(h),opening(j)}}};
        Library library;
        library.catalogParts={housing,boot};
        Document document;
        document.model()->setUserLibrary(library);
        Connector connector;
        connector.id=u"H"_s;
        connector.manufacturer=maker;
        connector.partNumber=assembly.selectedHousing;
        connector.extra[u"catalogRef"]=catalogReference(housing);
        if (j.seat) connector.extra[u"bootRearMeasurement"]=QJsonObject{{u"housingPartNumber"_s,connector.partNumber},
            {u"housingManufacturer"_s,maker},{u"measurementSource"_s,u"Fixture"_s},{u"finishedOdMm"_s,*j.seat}};
        Harness harness;
        harness.connectors={connector};
        harness.settings.sleevingDiameterMarginPercent=0;
        document.model()->reset(harness);
        HousingBootPanel panel(&document);
        panel.setConnector(connector.id);
        for (auto *box : panel.findChildren<QCheckBox *>()) box->setChecked(true);
        QComboBox *picker=nullptr;
        for (auto *combo : panel.findChildren<QComboBox *>())
            if (combo->accessibleName()==u"Connector boot") picker=combo;
        QVERIFY(picker);
        const int row=picker->findData(catalogReference(boot));
        QVERIFY(row>0);
        const auto actual=State(picker->itemData(row,Qt::UserRole+1).toInt());
        QCOMPARE(actual==State::Recommended,screen==Screen::Documented);
        if (screen==Screen::Hold) QCOMPARE(actual,State::Held);
        if (screen==Screen::Grip || screen==Screen::Passage || screen==Screen::Latch || screen==Screen::Retention
            || screen==Screen::WrongAngle || screen==Screen::Contour)
            QCOMPARE(actual,State::Incompatible);
    }

    void bootPanel()
    {
        Document document;
        document.model()->setUserLibrary(stock);
        Harness harness;
        Connector connector;
        connector.id = u"j2"_s;
        connector.label = u"J2"_s;
        connector.manufacturer = u"TE Connectivity"_s;
        connector.partNumber = u"DT04-3P"_s;
        const auto *record = documentedConnector(stock,connector.manufacturer,connector.partNumber);
        QVERIFY(record);
        connector.extra[u"catalogRef"] = catalogReference(*record);
        Pin pin;
        pin.id = pin.label = u"1"_s;
        connector.pins.push_back(pin);
        harness.connectors.push_back(connector);
        Wire wire;
        wire.id = u"j2-wire"_s;
        wire.endA = PinRef{connector.id,pin.id};
        wire.endB = FreeEndRef{u"end"_s};
        wire.extra[u"measuredOdMm"] = 4.50732;
        wire.extra[u"odMeasurementSource"] = u"Fixture"_s;
        harness.wires.push_back(wire);
        FreeEnd end;
        end.id = u"end"_s;
        harness.freeEnds.push_back(end);
        harness.settings.packingFactor = 1;
        harness.settings.sleevingDiameterMarginPercent = 0;
        harness.layoutNodes = {{u"from"_s,LayoutNodeType::Connector,connector.id},{u"to"_s,LayoutNodeType::FlyingLead,end.id}};
        harness.layoutSegments = {{u"leg"_s,u"from"_s,u"to"_s,125.0}};
        const auto outlets = calc::connectorBootOutlets(harness,stock,connector);
        QCOMPARE(outlets.size(),size_t(1));
        QVERIFY(outlets.front().diameter.estimated);
        QCOMPARE(outlets.front().diameter.minimumMm.value(),4.50732);
        document.model()->reset(harness);
        HousingBootPanel panel(&document);
        panel.resize(810,640);
        panel.setConnector(connector.id);
        QComboBox *picker = nullptr;
        for (auto *combo : panel.findChildren<QComboBox *>())
            if (combo->accessibleName() == u"Connector boot") picker = combo;
        QVERIFY(picker);
        QLineEdit *search = nullptr;
        for (auto *field : panel.findChildren<QLineEdit *>())
            if (field->accessibleName() == u"Search connector boots") search = field;
        QVERIFY(search);
        search->setText(u"878798-000"_s);
        screenshot(panel,u"J2-after"_s);
        search->setText(u"806696-000"_s);
        screenshot(panel,u"J2-estimate"_s);
        QVERIFY(picker->count() > 1);
        QVERIFY(picker->itemText(1).contains(u"-0.79268"));
        search->setText(u"878798-000"_s);
        QVERIFY(picker->itemText(1).contains(u"+1.20732"));
        search->clear();
        QVERIFY(picker->itemText(1).startsWith(u"DT3P-BT"));
        const auto measurement = QJsonObject{{u"housingPartNumber"_s,connector.partNumber},
            {u"housingManufacturer"_s,connector.manufacturer},{u"backshellPartNumber"_s,QString()},
            {u"measurementSource"_s,u"Fixture"_s},{u"finishedOdMm"_s,8.0},
            {u"routeFingerprint"_s,QString::fromLatin1(calc::bootRouteFingerprint(harness,stock,connector))}};
        connector.extra[u"bootRearMeasurement"] = measurement;
        QCOMPARE(calc::connectorBootHousing(*record,connector,harness,stock).value(u"details").toObject()
                 .value(u"rearBootGeometry").toObject(),measurement);
        connector.pins.front().sealPartNumber=u"QA seal"_s;
        QVERIFY(calc::connectorBootOutlets(harness,stock,connector).front().diameter.estimated);
        QVERIFY(calc::connectorBootHousing(*record,connector,harness,stock).value(u"details").toObject()
                .value(u"rearBootGeometry").toObject()!=measurement);
        connector.pins.front().sealPartNumber.clear();
        QVERIFY(!calc::connectorBootOutlets(harness,stock,connector).front().diameter.estimated);
        harness.layoutSegments.front().lengthMm = 140;
        QVERIFY(calc::connectorBootHousing(*record,connector,harness,stock).value(u"details").toObject()
                .value(u"rearBootGeometry").toObject() != measurement);
        QVERIFY(calc::connectorBootOutlets(harness,stock,connector).front().diameter.estimated);
    }

    void sensorProperties()
    {
        Document document;
        document.model()->setUserLibrary(stock);
        Harness harness;
        Connector connector;
        connector.id = u"sensor"_s;
        connector.label = u"TS1"_s;
        for (const auto &label : {u"A"_s,u"B"_s,u"C"_s}) {
            Pin pin;
            pin.id = pin.label = label;
            connector.pins.push_back(pin);
        }
        harness.connectors.push_back(connector);
        document.model()->reset(harness);
        bool applied = false;
        QTimer::singleShot(0,&document,[&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&]{ if (!applied) dialog->reject(); });
            auto *browser = dialog->findChild<SensorBrowser *>();
            auto *mapping = dialog->findChild<QTableWidget *>();
            QVERIFY(browser && mapping);
            browser->select(u"S0070"_s);
            QCOMPARE(mapping->rowCount(),3);
            dialog->show();
            QVERIFY(QTest::qWaitForWindowExposed(dialog));
            auto *first = mapping->cellWidget(0,1);
            first->setFocus(Qt::TabFocusReason);
            QCOMPARE(dialog->focusWidget(),first);
            for (int row=1;row<mapping->rowCount();++row) {
                QTest::keyClick(dialog->windowHandle(),Qt::Key_Tab);
                QCOMPARE(dialog->focusWidget(),mapping->cellWidget(row,1));
            }
            QTest::keyClick(dialog->windowHandle(),Qt::Key_Tab);
            qInfo() << "Mapping exit" << dialog->focusWidget()->metaObject()->className()
                    << dialog->focusWidget()->accessibleName();
            QVERIFY(qobject_cast<QPushButton *>(dialog->focusWidget()));
            for (int row=mapping->rowCount()-1;row>=0;--row) {
                QTest::keyClick(dialog->windowHandle(),Qt::Key_Backtab,Qt::ShiftModifier);
                QCOMPARE(dialog->focusWidget(),mapping->cellWidget(row,1));
            }
            for (int i=0;i<3;++i) {
                auto *cavity = qobject_cast<QComboBox *>(mapping->cellWidget(i,1));
                QVERIFY(cavity);
                cavity->setCurrentIndex(i+1);
            }
            for (auto *box : dialog->findChildren<QComboBox *>())
                if (box->findData(u"brown"_s) >= 0) box->setCurrentIndex(box->findData(u"brown"_s));
            screenshot(*dialog,u"Sensor-Properties-Hall"_s);
            applied = true;
            dialog->accept();
        });
        editSensorProperties(&document,connector.id,nullptr);
        QVERIFY(applied);
        const auto data = document.model()->harness().connectors.front().extra.value(u"sensor151").toObject();
        QCOMPARE(data.value(u"part").toString(),u"HT-010610"_s);
        QCOMPARE(data.value(u"mapping").toObject().value(u"brown").toString(),u"A"_s);
        QVERIFY(!data.contains(u"bias"));
        document.undoStack()->undo();
        QVERIFY(!document.model()->harness().connectors.front().extra.contains(u"sensor151"));
        document.undoStack()->redo();
        QString error;
        const auto path = profile.filePath(u"sensor-fixture.tbh"_s);
        QVERIFY2(document.saveAs(path,&error),qPrintable(error));
        Document reopened;
        QVERIFY2(reopened.open(path,&error),qPrintable(error));
        const auto &restored = reopened.model()->harness();
        QCOMPARE(restored.connectors.front().extra.value(u"sensor151").toObject(),data);
        QVERIFY(calc::sensorConfigurationCurrent(restored,restored.connectors.front()));
        const auto bom = bom::buildBom(restored,stock);
        QCOMPARE(std::count_if(bom.parts.begin(),bom.parts.end(),[](const auto &line) {
            return line.description.contains(u"HT-010610") && line.quantity == 1;
        }),1);
        auto two = restored;
        auto other = two.connectors.front();
        other.id = u"sensor2"_s;
        other.label = u"TS2"_s;
        two.connectors.push_back(other);
        const auto doubled = bom::buildBom(two,stock);
        QVERIFY(std::any_of(doubled.parts.begin(),doubled.parts.end(),[](const auto &line) {
            return line.description.contains(u"HT-010610") && line.quantity == 2;
        }));
    }

    void lowdollerKit()
    {
        Document document;
        document.model()->setUserLibrary(stock);
        Harness harness;
        Connector connector;
        connector.id = connector.label = u"T1"_s;
        Pin pin;
        pin.id = pin.label = u"1"_s;
        connector.pins.push_back(pin);
        harness.connectors.push_back(connector);
        document.model()->reset(harness);
        const auto setChoice = [&](const QString &choice) {
            bool applied = false;
            QTimer::singleShot(0,&document,[&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&]{ if (!applied) dialog->reject(); });
                auto *browser = dialog->findChild<SensorBrowser *>();
                QVERIFY(browser);
                browser->select(u"S0030"_s);
                for (auto *box : dialog->findChildren<QComboBox *>()) {
                    if (box->findData(u"kit"_s) >= 0) box->setCurrentIndex(box->findData(u"kit"_s));
                    if (box->findData(choice) >= 0) box->setCurrentIndex(box->findData(choice));
                }
                screenshot(*dialog,u"Lowdoller-"_s+choice);
                applied = true;
                dialog->accept();
            });
            editSensorProperties(&document,connector.id,nullptr);
            QVERIFY(applied);
            const auto &edited = document.model()->harness();
            const auto record = edited.connectors.front().extra.value(u"sensor151").toObject();
            QCOMPARE(record.value(u"kitStyle").toString(),choice);
            QCOMPARE(record.value(u"part").toString(),u"153299"_s);
            const auto bill = bom::buildBom(edited,stock);
            QCOMPARE(std::count_if(bill.parts.begin(),bill.parts.end(),[](const auto &line) {
                return line.description.contains(u"Bosch EV1") && line.partNumber.isEmpty() && line.quantity==1;
            }),1);
        };
        setChoice(u"ev1-straight"_s);
        setChoice(u"ev1-90"_s);
        document.undoStack()->undo();
        QCOMPARE(document.model()->harness().connectors.front().extra.value(u"sensor151").toObject()
                 .value(u"kitStyle").toString(),u"ev1-straight"_s);
    }

    void legacyAliasSearch()
    {
        auto record = *part(u"2298287-1");
        auto details = record.value(u"details").toObject();
        details.remove(u"orderingAliases");
        record[u"details"] = details;
        for (const auto &query : {u"DTM06-4S-E003"_s, u"DTM06 4S E003"_s, u"dtm064se003"_s,
                                  u"te, dtm06-4s-e003"_s, u"2298287-1"_s})
            QVERIFY(io::connectorSearchRelevance(record,{},query).has_value());
        QVERIFY(!io::connectorSearchRelevance(record,{},u"DT06 4S E003"_s).has_value());
        QVERIFY(!io::connectorSearchRelevance(record,{},u"DTM06 4S E007"_s).has_value());
        QVERIFY(!io::connectorSearchRelevance(record,{},u"DTM06-4S-E008"_s).has_value());
        QCOMPARE(record.value(u"partNumber").toString(),u"2298287-1"_s);
    }

    void sensorTransactions()
    {
        Library library = stock;
        QJsonObject record{{u"id"_s,u"user-synthetic-flow"_s},{u"brand"_s,u"QA"_s},{u"part"_s,u"QA-20"_s},
            {u"source"_s,u"Synthetic fixture"_s},{u"ownerMinV"_s,5},{u"ownerMaxV"_s,5},{u"ownerMaximumMa"_s,20},
            {u"kind"_s,u"Pressure"_s}};
        QJsonArray terminals, paths;
        Harness h;
        Connector controller, plug;
        controller.id = controller.label = u"ECU"_s;
        plug.id = plug.label = u"J1"_s;
        plug.partNumber = u"QA-PLUG"_s;
        for (const auto &name : {u"supply"_s,u"signal"_s,u"return"_s,u"second"_s}) {
            Pin pin;
            pin.id = pin.label = name;
            if (name==u"supply" || name==u"second")
                pin.extra[u"supply151"] = QJsonObject{{u"voltageV"_s,5},{u"limitA"_s,.1},
                    {u"confirmed"_s,true},{u"reference"_s,u"QA"_s}};
            controller.pins.push_back(pin);
            if (name==u"second") continue;
            pin.extra.remove(u"supply151");
            plug.pins.push_back(pin);
            terminals.append(QJsonObject{{u"terminal_or_wire"_s,name},{u"function"_s,name}});
            paths.append(QJsonObject{{u"terminal"_s,name},{u"role"_s,name},{u"cavity"_s,name},
                {u"controller"_s,controller.id},{u"pin"_s,name}});
        }
        h.connectors.push_back(controller);
        h.schematic.sheets.push_back({u"second"_s,u"Second"_s,{}});
        record[u"SensorTerminals"]=terminals;
        QVERIFY(io::review::saveCustomSensor(library,record));
        Document doc;
        doc.model()->setUserLibrary(library);
        doc.model()->reset(h);
        SelectionModel selection(doc.model());
        SchematicView view(&doc,&selection);
        view.resize(950,650);
        view.show();
        SensorPlan draft;
        draft.device.id = newId();
        draft.device.label = u"S1"_s;
        draft.device.record = io::review::sensor(library,u"user-synthetic-flow");
        draft.device.circuit = {{u"style"_s,u"mate"_s},{u"mapped"_s,true},{u"paths"_s,paths},
            {u"bias"_s,QJsonObject{{u"voltage"_s,5},{u"maximumVoltage"_s,5},{u"confirmed"_s,true}}}};
        draft.plug = plug;
        view.placeSensor(draft);
        QTest::keyClick(&view,Qt::Key_Escape);
        QCOMPARE(doc.undoStack()->count(),0);
        view.placeSensor(draft);
        QTest::mouseClick(view.viewport(),Qt::LeftButton,Qt::NoModifier,QPoint(550,300));
        QCOMPARE(doc.undoStack()->count(),1);
        const auto &project = doc.model()->harness();
        QCOMPARE(project.sensors.size(),1);
        QCOMPARE(project.connectors.size(),2);
        QCOMPARE(project.wires.size(),3);
        const auto complete = project;

        // Reconstruct a connector-only association and select it in Add Sensor.
        auto legacy = complete;
        auto &housing = legacy.connectors.back();
        const auto device = legacy.sensors.front();
        QJsonObject mapping;
        for (const auto &entry : device.circuit.value(u"paths").toArray()) {
            const auto path = entry.toObject();
            mapping[path.value(u"terminal").toString()] = path.value(u"cavity");
        }
        housing.extra.remove(u"createdForSensor");
        for (auto &wire : legacy.wires) {
            auto load = wire.extra.value(u"electricalLoad").toObject();
            load.remove(u"sensorInstance");
            load.remove(u"physicalLoadId");
            wire.extra[u"electricalLoad"] = load;
        }
        housing.extra[u"sensor151"] = QJsonObject{
            {u"id"_s,device.record.value(u"id")},{u"brand"_s,device.record.value(u"brand")},
            {u"part"_s,device.record.value(u"part")},{u"localRecord"_s,device.record},
            {u"interface"_s,u"housing"_s},{u"mapping"_s,mapping},{u"feed"_s,u"supply"_s},
            {u"bias"_s,device.circuit.value(u"bias")},
            {u"circuit"_s,QString::fromLatin1(calc::circuitFingerprint(legacy,housing.id))}};
        legacy.sensors.clear();
        legacy.schematic.placements.erase(device.id);
        Document migration;
        migration.model()->setUserLibrary(library);
        migration.model()->reset(legacy);
        SensorSetup wizard(&migration,nullptr);
        QComboBox *associations = nullptr;
        for (auto *box : wizard.findChildren<QComboBox *>())
            if (box->accessibleName() == u"Link existing instance") associations = box;
        QVERIFY(associations);
        const auto index = associations->findData(housing.id);
        QVERIFY(index >= 0);
        associations->setCurrentIndex(index);
        auto plan = wizard.plan();
        plan.sheet = kDefaultSheetId;
        plan.position = {500,100};
        QString migrationError;
        auto command = sensorCommand(migration.model(),plan,migrationError);
        QVERIFY2(command,qPrintable(migrationError));
        migration.undoStack()->push(command.release());
        const auto &migrated = migration.model()->harness();
        QCOMPARE(migrated.sensors.size(),1);
        QCOMPARE(migrated.wires.size(),legacy.wires.size());
        for (const auto &wire : legacy.wires)
            QVERIFY(migration.model()->find<Wire>(wire.id));
        QVERIFY(!migrated.connectors.back().extra.contains(u"sensor151"));
        migration.undoStack()->undo();
        QCOMPARE(migrated,legacy);
        migration.undoStack()->redo();
        QCOMPARE(migrated.sensors.size(),1);
        QCOMPARE(migrated.wires.size(),3);

        auto revise = draft;
        revise.device = project.sensors.front();
        revise.plug.reset();
        auto remapped = revise.device.circuit.value(u"paths").toArray();
        for (int i=0;i<remapped.size();++i) {
            auto row = remapped[i].toObject();
            row.remove(u"wire");
            remapped[i] = row;
        }
        revise.device.circuit[u"paths"] = remapped;
        QString replacementError;
        auto replacement = sensorCommand(doc.model(),revise,replacementError);
        QVERIFY2(replacement,qPrintable(replacementError));
        doc.undoStack()->push(replacement.release());
        QVERIFY(doc.model()->find<Connector>(plug.id));
        QCOMPARE(project.wires.size(),3);
        QCOMPARE(project.sensors.front().connectorId,plug.id);
        doc.undoStack()->undo();
        QCOMPARE(project,complete);
        auto ambiguous = project;
        auto secondReturn = ambiguous.wires.back();
        secondReturn.id = newId();
        secondReturn.circuitId = u"extra-return"_s;
        ambiguous.wires.push_back(secondReturn);
        const auto rails = calc::traceRails(ambiguous,&doc.model()->library());
        const auto active = std::find_if(rails.begin(),rails.end(),[](const auto &r){return r.sustainedMa==20;});
        QVERIFY(active!=rails.end());
        QVERIFY(active->topologyConflict);
        QVERIFY(active->issues.join(u" "_s).contains(u"Ambiguous return"));
        doc.undoStack()->push(removeSensor(doc.model(),draft.device.id).release());
        QCOMPARE(project.wires.size(),0);
        doc.undoStack()->undo();
        QCOMPARE(project,complete);
        auto *sensorItem = view.schematicScene()->sensorItem(draft.device.id);
        QVERIFY(sensorItem);
        QVERIFY(drawingContentBounds(*view.schematicScene()).contains(sensorItem->sceneBoundingRect()));
        Selection selected;
        selected.sensors.insert(draft.device.id);
        selection.setSelection(selected);
        view.showSelectionOnSheet(u"second"_s);
        QCOMPARE(project.schematic.sheetsOf(draft.device.id).size(),2);
        const auto check = [&] {return calc::traceRails(project,&doc.model()->library());};
        QCOMPARE(check().size(),2);
        QCOMPARE(check()[1].sustainedMa,20);
        const auto original = project;
        view.inspectCircuit();
        QCOMPARE(project,original);
        view.findChild<QDialog *>(u"circuitInspector"_s)->close();
        auto edit = draft;
        edit.device = project.sensors.front();
        edit.plug.reset();
        auto revised = edit.device.circuit.value(u"paths").toArray();
        auto path = revised[0].toObject();
        path[u"pin"] = u"second"_s;
        revised[0]=path;
        edit.device.circuit[u"paths"]=revised;
        view.placeSensor(edit);
        QCOMPARE(check()[0].sustainedMa,20);
        QCOMPARE(check()[1].sustainedMa,0);
        QCOMPARE(project.sensors.size(),1);
        QCOMPARE(project.wires.size(),3);
        QString error;
        auto restored = io::interchange::importProject(io::interchange::exportProject(project),&error);
        QVERIFY2(restored,qPrintable(error));
        QCOMPARE(restored->sensors,project.sensors);
        QCOMPARE(restored->schematic,project.schematic);
        doc.undoStack()->undo();
        QCOMPARE(project,original);
        doc.undoStack()->undo();
        doc.undoStack()->undo();
        QCOMPARE(project,h);
        doc.undoStack()->redo();
        QCOMPARE(project.sensors.size(),1);
    }

    void longSupplyLabels()
    {
        Document doc;
        doc.model()->setUserLibrary(stock);
        Harness harness;
        Connector controller;
        controller.id = u"ECU"_s;
        controller.label = u"Supply "_s + QString(60,u'W');
        Pin pin;
        pin.id = pin.label = u"A"_s;
        pin.extra[u"supply151"] = QJsonObject{{u"confirmed"_s,true},{u"voltageV"_s,5},
            {u"limitA"_s,0.1},{u"reference"_s,u"Fixture"_s}};
        controller.pins.push_back(pin);
        harness.connectors.push_back(controller);
        doc.model()->reset(harness);
        SensorSetup setup(&doc,nullptr,u"S0001"_s);
        auto *supply = setup.findChild<QComboBox *>(u"sensorSupply"_s);
        QVERIFY(supply);
        const auto width = supply->sizeHint().width();
        const auto text = supply->itemText(1);
        QVERIFY(text.contains(controller.label));
        QVERIFY(width < supply->fontMetrics().horizontalAdvance(text));
        supply->setCurrentIndex(1);
        QCOMPARE(supply->toolTip(),text);
        QCOMPARE(supply->currentData().toString(),u"ECU/A"_s);
        AmperageDialog dialog(&doc);
        auto *feed = dialog.findChild<QComboBox *>(u"comparisonRail"_s);
        QVERIFY(feed);
        feed->setCurrentIndex(1);
        QCOMPARE(feed->toolTip(),feed->currentText());
        QVERIFY(feed->currentText().contains(controller.label));
        QVERIFY(feed->sizeHint().width() < feed->fontMetrics().horizontalAdvance(feed->currentText()));
    }

    void guidedTerminalRoles()
    {
        Document doc;
        doc.model()->setUserLibrary(stock);
        SensorSetup wizard(&doc,nullptr,u"S0069"_s);
        const auto paths = wizard.plan().device.circuit.value(u"paths").toArray();
        QCOMPARE(paths.size(),3);
        QCOMPARE(paths[0].toObject().value(u"terminal").toString(),u"red"_s);
        QCOMPARE(paths[0].toObject().value(u"role").toString(),u"supply"_s);
        QCOMPARE(paths[1].toObject().value(u"terminal").toString(),u"black"_s);
        QCOMPARE(paths[1].toObject().value(u"role").toString(),u"return"_s);
        QCOMPARE(paths[2].toObject().value(u"role").toString(),u"signal"_s);
        QCOMPARE(paths[0].toObject().value(u"lengthMm").toDouble(),137.2);
    }

    void guidedTrackEstimate()
    {
        Document doc;
        doc.model()->setUserLibrary(stock);
        SensorSetup wizard(&doc,nullptr,u"S0001"_s);
        const auto before = doc.model()->harness();
        auto *button = wizard.findChild<QPushButton *>(u"trackEstimate"_s);
        QVERIFY(button);
        bool activeBlocked = false;
        bool dualConfirmed = false;
        QTimer::singleShot(0,&wizard,[&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            const auto tracks = dialog->findChildren<QGroupBox *>();
            QPushButton *calculate = nullptr;
            for (auto *button : dialog->findChildren<QPushButton *>())
                if (button->text()==u"Calculate TPS") calculate=button;
            QLabel *result = nullptr;
            for (auto *label : dialog->findChildren<QLabel *>())
                if (label->accessibleName()==u"TPS results") result=label;
            if (tracks.size()==2 && result && calculate) {
                tracks[1]->setChecked(true);
                for (auto *track : tracks) {
                    const auto checks = track->findChildren<QCheckBox *>();
                    checks[1]->setChecked(true);
                    checks[2]->setChecked(true);
                }
                calculate->click();
                qInfo() << "Guided independent tracks" << result->text();
                dualConfirmed = result->text().contains(u"Combined nominal 2.000000 mA") &&
                                result->text().contains(u"Operating ceiling 2.575000 mA");
                tracks[0]->findChildren<QCheckBox *>().front()->setChecked(true);
                calculate->click();
                activeBlocked = result->text().contains(u"Incomplete budget") &&
                                !result->text().contains(u"Combined nominal");
            }
            dialog->accept();
        });
        button->click();
        QVERIFY(dualConfirmed);
        QVERIFY(activeBlocked);
        QCOMPARE(doc.model()->harness(),before);
        QCOMPARE(doc.undoStack()->count(),0);
        QVERIFY(!doc.isModified());
    }

    void tpsTracks()
    {
        Document doc;
        AmperageDialog dialog(&doc);
        auto *tabs = dialog.findChild<QTabWidget *>();
        tabs->setCurrentIndex(2);
        auto *page = tabs->currentWidget();
        auto groups = page->findChildren<QGroupBox *>();
        QCOMPARE(groups.size(),2);
        groups[1]->setChecked(true);
        for (auto *group : groups) {
            auto fields = group->findChildren<QDoubleSpinBox *>();
            QCOMPARE(fields.size(),6);
            fields[1]->setValue(5);
            fields[3]->setValue(5000);
            const auto checks = group->findChildren<QCheckBox *>();
            checks[1]->setChecked(true);
            checks[2]->setChecked(true);
        }
        auto *calculate = page->findChild<QPushButton *>();
        auto *result = page->findChild<QLabel *>();
        for (auto *label : page->findChildren<QLabel *>())
            if (label->accessibleName()==u"TPS results") result=label;
        calculate->click();
        // Two independent 5 kΩ tracks on the same 5 V feed draw 2 mA together.
        QVERIFY(result->text().contains(u"0.500000 to 4.500000 V"));
        QVERIFY(result->text().contains(u"Combined nominal 2.000000 mA"));
        screenshot(dialog,u"TPS-shared"_s);
        auto *feed = groups[1]->findChild<QComboBox *>();
        feed->setCurrentIndex(1);
        QVERIFY(result->text().isEmpty());
        auto checks = groups[1]->findChildren<QCheckBox *>();
        checks[1]->setChecked(true);
        checks[2]->setChecked(true);
        auto fields = groups[1]->findChildren<QDoubleSpinBox *>();
        fields[2]->setValue(2500);
        fields[3]->setValue(2500);
        fields[4]->setValue(90);
        fields[5]->setValue(10);
        calculate->click();
        QVERIFY(result->text().contains(u"Separate rails"));
        QVERIFY(result->text().contains(u"4.500000 to 0.500000 V"));
        QVERIFY(result->text().contains(u"Nominal 2.000000 mA"));
        screenshot(dialog,u"TPS-separated"_s);
        fields[2]->setValue(0);
        calculate->click();
        QVERIFY(result->text().contains(u"Incomplete budget"));
        QVERIFY(!result->text().contains(u"Combined nominal"));
    }

    void ownerSourceReview()
    {
        Document document;
        auto local = stock;
        QJsonObject owner{{u"id"_s,u"user-qa1"_s},{u"brand"_s,u"QA"_s},{u"part"_s,u"Custom001"_s},
            {u"source"_s,u"QA fixture"_s},{u"ownerMinV"_s,4.5},{u"ownerMaxV"_s,5.5},{u"ownerMaximumMa"_s,2},
            {u"SensorTerminals"_s,QJsonArray{QJsonObject{{u"terminal_or_wire"_s,u"red"_s},{u"function"_s,u"supply"_s}},
                QJsonObject{{u"terminal_or_wire"_s,u"blue"_s},{u"function"_s,u"return"_s}}}}};
        QVERIFY(io::review::saveCustomSensor(local,owner));
        document.model()->setUserLibrary(local);
        Harness project;
        Connector sensor;
        sensor.id = u"J2"_s;
        for (const auto &name : {u"1"_s,u"2"_s}) {
            Pin pin;
            pin.id=pin.label=name;
            sensor.pins.push_back(pin);
        }
        project.connectors.push_back(sensor);
        auto &saved = project.connectors.front();
        const auto original = io::review::sensor(local,u"user-qa1");
        const QJsonObject map{{u"red"_s,u"1"_s},{u"blue"_s,u"2"_s}};
        saved.extra[u"sensor151"] = QJsonObject{{u"id"_s,u"user-qa1"_s},{u"brand"_s,u"QA"_s},{u"part"_s,u"Custom001"_s},
            {u"localRecord"_s,original},{u"interface"_s,u"leads"_s},{u"mapping"_s,map},{u"feed"_s,u"red"_s},
            {u"bias"_s,QJsonObject{{u"voltage"_s,5},{u"maximumVoltage"_s,5},{u"confirmed"_s,true}}},
            {u"circuit"_s,QString::fromLatin1(calc::circuitFingerprint(project,sensor.id))}};
        document.model()->reset(project);
        const auto old=local.libraryExtra.value(u"sensorRecords").toArray().first().toObject();
        owner[u"source"] = u"QA changed source"_s;
        owner[u"ownerMaximumMa"] = 4;
        QVERIFY(io::review::saveCustomSensor(local,owner,old));
        document.model()->setUserLibrary(local);
        const auto current = [&] {
            const auto &h = document.model()->harness();
            return calc::sensorConfigurationCurrent(h,h.connectors.front(),&document.model()->library());
        };
        QVERIFY(!current());
        const auto edit = [&](bool keep, bool cancel) {
            QTimer::singleShot(0,&document,[&]{
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&]{ if (dialog->isVisible()) dialog->reject(); });
                auto *buttons = dialog->findChild<QDialogButtonBox *>();
                QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
                for (auto *option : dialog->findChildren<QCheckBox *>()) {
                    if (option->text().contains(u"Review this change")) option->setChecked(true);
                    if (option->text().contains(u"Retain the saved")) option->setChecked(keep);
                }
                QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
                if (cancel) { dialog->reject(); return; }
                QTimer::singleShot(0,dialog,[]{
                    auto *confirmation = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    if (!confirmation) return;
                    for (auto *option : confirmation->findChildren<QCheckBox *>())
                        if (option->text().contains(u"Confirm actual supply")) option->setChecked(true);
                    confirmation->accept();
                });
                for (auto *button : dialog->findChildren<QPushButton *>())
                    if (button->text().startsWith(u"Supply and circuit")) button->click();
                dialog->accept();
            });
            editSensorProperties(&document,sensor.id,nullptr);
        };
        edit(false,true);
        QCOMPARE(document.model()->harness().connectors.front(),saved);
        edit(true,false);
        QVERIFY(current());
        QCOMPARE(calc::sensorProfile(document.model()->harness().connectors.front()),original);
        document.undoStack()->undo();
        QVERIFY(!current());
        edit(false,false);
        QVERIFY(current());
        const auto revised=document.model()->harness().connectors.front().extra.value(u"sensor151").toObject();
        QCOMPARE(revised.value(u"mapping").toObject(),map);
        QCOMPARE(revised.value(u"localRecord").toObject().value(u"ownerMaximumMa").toInt(),4);
        QCOMPARE(revised.value(u"previousRecords").toArray().first().toObject(),original);
        QVERIFY(revised.value(u"bias").toObject().value(u"confirmed").toBool());
        document.undoStack()->undo();
        QVERIFY(!current());
        document.undoStack()->redo();
        QVERIFY(current());
        QTemporaryDir temp;
        QString error;
        const auto file=temp.filePath(u"qa.tbh"_s);
        QVERIFY2(document.saveAs(file,&error),qPrintable(error));
        for (int i=0;i<2;++i) {
            QVERIFY2(document.open(file,&error),qPrintable(error));
            QVERIFY(current());
        }
        document.model()->setUserLibrary(stock);
        QVERIFY(!current());
    }

    void currentScreens()
    {
        Document document;
        document.model()->setUserLibrary(stock);
        Harness harness;
        for (const auto &role : {u"A"_s,u"B"_s,u"C"_s}) harness.connectors.push_back(device(u"ecumaster.emu-pro-8"_s,role));
        const auto attach = [&](const QString &role,const QString &label,double amps) {
            Wire wire;
            wire.id=role+label;
            wire.endA=PinRef{role,label};
            wire.endB=FreeEndRef{wire.id+u"-load"_s};
            wire.extra[u"electricalLoad"]=QJsonObject{{u"runningA"_s,amps}};
            harness.wires.push_back(wire);
            FreeEnd end;
            end.id=wire.id+u"-load"_s;
            harness.freeEnds.push_back(end);
        };
        attach(u"A"_s,u"A12"_s,1.2);
        attach(u"B"_s,u"B12"_s,0.9);
        attach(u"C"_s,u"C27"_s,0.75);
        document.model()->reset(harness);
        AmperageDialog dialog(&document);
        auto *report=dialog.findChild<QTextBrowser *>(u"projectRailReport"_s);
        QVERIFY(report);
        QVERIFY(report->toPlainText().contains(u"100 mA over"));
        QVERIFY(report->toPlainText().contains(u"1250 mA remaining"));
        screenshot(dialog,u"PRO-8-shared-A-independent-B"_s);
        harness={};
        harness.connectors.push_back(device(u"ecumaster.pmu-24-dl"_s,u"Main"_s));
        attach(u"Main"_s,u"38"_s,30);
        document.model()->reset(harness);
        QVERIFY(report->toPlainText().contains(u"5000 mA over"));
        screenshot(dialog,u"PMU-fan"_s);
        harness={};
        harness.connectors.push_back(device(u"ecumaster.emu-black"_s,u"Black"_s));
        attach(u"Black"_s,u"34"_s,0.2);
        document.model()->reset(harness);
        QVERIFY(report->toPlainText().contains(u"Limit unknown"));
        screenshot(dialog,u"EMU-Black-unknown"_s);
        auto *tabs=dialog.findChild<QTabWidget *>();
        tabs->setCurrentIndex(1);
        auto *browser=dialog.findChild<SensorBrowser *>();
        browser->select(u"S0093"_s);
        const auto controls=tabs->currentWidget()->findChildren<QDoubleSpinBox *>();
        QVERIFY(controls.size()>=2);
        controls[0]->setValue(12);
        controls[1]->setValue(12.5);
        for (auto *button : tabs->currentWidget()->findChildren<QPushButton *>())
            if (button->text()==u"Calculate") button->click();
        bool found=false;
        for (auto *label : tabs->currentWidget()->findChildren<QLabel *>())
            found |= label->text().contains(u"10.000000 mA");
        QVERIFY(found);
        screenshot(dialog,u"Sensor-12V"_s);
    }
};

QTEST_MAIN(Review151Ui)
#include "tst_review151_ui.moc"
