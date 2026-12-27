// SPDX-License-Identifier: GPL-3.0-or-later
#include "DevelopmentProfile.h"
#include "LibraryStore.h"
#include "Autosave.h"
#include "io/HarnessJson.h"
#include "io/CatalogCsv.h"
#include "io/PrivateResources.h"
#include "io/CatalogManifest.h"
#include "Document.h"
#include "model/Library.h"
#include "model/ConnectorCatalog.h"
#include "bom/Bom.h"
#include "ui/LibraryDialog.h"
#include "ui/CatalogPage.h"
#include "ui/CatalogPicker.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QLineEdit>
#include <QListWidget>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;
namespace store = tbh::app::libraryStore;
namespace cat = tbh::io::catalog;

class TestProfileStorage : public QObject {
    Q_OBJECT
    QTemporaryDir m_settings;
    QString m_directory;

    static QByteArray bytes(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        return file.readAll();
    }
    static bool write(const QString &path, const QByteArray &data)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }
    static Library fixture(const QString &value)
    {
        Library library;
        library.wireTypes = {{u"native-wire"_s, value, {{Gauge{18,GaugeSystem::Awg},2}},false,{}}};
        library.catalogParts = {QJsonObject{{u"schemaVersion"_s,1},{u"category"_s,u"connectors"_s},{u"type"_s,u"connector"_s},
            {u"manufacturer"_s,u"Synthetic"_s},{u"partNumber"_s,u"P-1"_s},{u"description"_s,value},{u"verification"_s,u"unreviewed"_s}}};
        cat::setUserLabel(library,library.catalogParts.front(),value);
        return library;
    }
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,m_settings.path());
        QVERIFY(configureIsolatedProfile(m_settings.path()));
        configureProductionProfile();
        QCOMPARE(QCoreApplication::organizationName(),u"Twisted Builds"_s);
        QCOMPARE(QCoreApplication::applicationName(),u"Harness Designer"_s);
        QVERIFY(store::userLibraryPath().endsWith(u"/library.json"));
        const auto production = store::userLibraryPath();
        const auto recovery = Autosave::recoveryDirectory();
        const auto settings = QSettings().fileName();
        const QHash<QString, QVariant> preferences{
            {u"ui/theme"_s, 2}, {u"preferences/defaultUnits"_s, u"mm"_s},
            {u"preferences/autosaveMinutes"_s, 7}, {u"preferences/wheelPans"_s, true},
            {u"window/geometry"_s, QByteArray("existing geometry")},
            {u"window/dockState"_s, QByteArray("existing dock positions")},
            {u"view/workspaceGrid"_s, false}, {u"view/split"_s, true},
            {u"recentFiles"_s, QStringList{u"older-project.tbh"_s}}};
        for (auto it = preferences.cbegin(); it != preferences.cend(); ++it)
            QSettings().setValue(it.key(), it.value());
        QVERIFY(QDir().mkpath(recovery));
        const auto recoveryFile = QDir(recovery).filePath(u"existing-recovery.tbh"_s);
        QVERIFY(write(recoveryFile, "existing recovery"));
        configureDevelopmentProfile();
        QVERIFY(store::userLibraryPath().endsWith(u"/library-catalog-review-1.6.json"));
        QVERIFY(store::userLibraryPath() != production);
        QVERIFY(Autosave::recoveryDirectory() != recovery);
        QVERIFY(QSettings().fileName() != settings);
        QVERIFY(!QSettings().contains(u"window/geometry"_s));
        configureProductionProfile();
        QCOMPARE(QSettings().fileName(), settings);
        QCOMPARE(store::userLibraryPath(), production);
        for (auto it = preferences.cbegin(); it != preferences.cend(); ++it)
            QCOMPARE(QSettings().value(it.key()), it.value());
        QCOMPARE(bytes(recoveryFile), QByteArray("existing recovery"));
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
        m_directory = QFileInfo(store::userLibraryPath()).absolutePath();
        QVERIFY(QDir().mkpath(m_directory));
    }
    void cleanupTestCase()
    {
        QVERIFY(QDir(m_directory).removeRecursively()); // unique disposable test profile
    }
    void historicalRecoveryAndAuthoritativeProduction()
    {
        const auto destination = store::userLibraryPath();
        const auto source = QDir(m_directory).filePath(u"library-catalog-review-1.6.json"_s);
        const auto historical = fixture(u"Historical edit"_s);
        const auto production = fixture(u"Owner edit"_s);
        const auto historicBytes = io::serializeLibrary(historical);
        QVERIFY(write(source,historicBytes));
        QVERIFY(store::historicalLibraryPaths().contains(source));
        QVERIFY(!QFile::exists(destination));
        // Discovery never implicitly installs the source into the production profile.
        QString error;
        const auto defaults = store::loadUserLibrary(&error);
        QVERIFY2(error.isEmpty(),qPrintable(error));
        QVERIFY(!defaults.catalogParts.empty());
        QVERIFY(write(destination,io::serializeLibrary(production)));
        QCOMPARE(store::loadUserLibrary(&error),production);
        const auto before = bytes(destination);
        LibraryDialog libraryDialog(production);
        auto *catalog = libraryDialog.findChild<CatalogPage *>();
        QVERIFY(catalog);
        bool inspected=false;
        QTimer::singleShot(0,&libraryDialog,[&]{
            auto *review=qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!review) return;
            for (auto *table : review->findChildren<QTableWidget *>()) {
                if (table->accessibleName() != u"Import decisions") continue;
                inspected = table->rowCount()==2;
                for (int i=0;i<table->rowCount();++i) inspected &= table->item(i,0)->checkState()==Qt::Unchecked;
            }
            review->reject();
        });
        catalog->reviewHistoricalLibrary(source);
        QVERIFY(inspected);
        QCOMPARE(bytes(source),historicBytes);
        QCOMPARE(bytes(destination),before);
        QVERIFY(write(source,"{invalid preview"));
        bool warned = false;
        QTimer::singleShot(0,&libraryDialog,[&]{
            if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                warned = message->text().contains(source);
                message->accept();
            }
        });
        catalog->reviewHistoricalLibrary(source);
        QVERIFY(warned);
        QCOMPARE(bytes(source),QByteArray("{invalid preview"));
        QCOMPARE(bytes(destination),before);
        QVERIFY(write(source,historicBytes));
        auto preview=cat::previewCsv(cat::exportCsv(historical),production);
        QCOMPARE(cat::apply(production,preview),production);
        QList<int> selected;
        for (const auto &r:preview.rows) if(r.change==cat::Change::Conflict) selected << r.line;
        const auto changed=cat::apply(production,preview,selected);
        QCOMPARE(changed.wireTypes.front().name,historical.wireTypes.front().name);
        for (const auto &r:cat::previewCsv(cat::exportCsv(historical),changed).rows) QCOMPARE(r.change,cat::Change::Duplicate);
        QVERIFY(store::saveUserLibrary(changed,&error,&production));
        QCOMPARE(bytes(store::userLibraryBackupPath()),before);
        QCOMPARE(bytes(source),historicBytes);
        QVERIFY(QFile::remove(destination));
        QVERIFY(QFile::remove(source));
        QVERIFY(QFile::remove(store::userLibraryBackupPath()));
    }
    void failureProtection()
    {
        const auto path=store::userLibraryPath(), backup=store::userLibraryBackupPath();
        const auto original=fixture(u"First"_s), replacement=fixture(u"Second"_s);
        const auto before=io::serializeLibrary(original);
        QString error;
        QVERIFY(write(path,before));
        {
            QLockFile lock(path+u".lock"_s);
            QVERIFY(lock.tryLock(0));
            QVERIFY(!store::saveUserLibrary(replacement,&error,&original));
            QCOMPARE(bytes(path),before);
        }
        QVERIFY(QDir().mkpath(backup));
        QVERIFY(!store::saveUserLibrary(replacement,&error,&original));
        QCOMPARE(bytes(path),before);
        QVERIFY(QDir().rmdir(backup));
        {
            QSaveFile interrupted(path);
            QVERIFY(interrupted.open(QIODevice::WriteOnly));
            QCOMPARE(interrupted.write("partial"),qint64(7));
        }
        QCOMPARE(bytes(path),before);
        QVERIFY(store::saveUserLibrary(replacement,&error,&original));
        QVERIFY(!store::saveUserLibrary(original,&error,&original));
        QCOMPARE(bytes(path),io::serializeLibrary(replacement));
        QCOMPARE(bytes(backup),before);
        QVERIFY(write(path,"{invalid"));
        QVERIFY(!store::saveUserLibrary(original,&error));
        QCOMPARE(bytes(path),QByteArray("{invalid"));
        QCOMPARE(bytes(backup),before);
        QVERIFY(QFile::remove(path));
        QVERIFY(QFile::remove(backup));
    }

    void unwritableLibraryDirectoryPreservesContents()
    {
        if (qEnvironmentVariableIsSet("TBH_TEST_PRESERVE_PERMISSIONS"))
            QSKIP("The directory access-control test requires changing permissions on a disposable directory.");
        const auto path = store::userLibraryPath();
        const auto original = fixture(u"Existing library"_s);
        const auto before = io::serializeLibrary(original);
        QVERIFY(write(path, before));
        // Restrict only this disposable profile directory. Windows' read-only directory
        // attribute does not restrict file creation, so exercise its actual access control.
#ifdef Q_OS_WIN
        QProcess identity;
        identity.start(u"whoami.exe"_s, {u"/user"_s, u"/fo"_s, u"csv"_s, u"/nh"_s});
        QVERIFY(identity.waitForFinished());
        const auto sid = QRegularExpression(u"S-1-[0-9-]+"_s)
            .match(QString::fromLocal8Bit(identity.readAllStandardOutput())).captured();
        QVERIFY(!sid.isEmpty());
        const auto directory = QDir::toNativeSeparators(m_directory);
        const auto principal = u"*"_s + sid;
        QCOMPARE(QProcess::execute(u"icacls.exe"_s, {directory, u"/deny"_s, principal + u":(WD,AD)"_s}), 0);
#else
        const auto permissions = QFile::permissions(m_directory);
        QVERIFY(QFile::setPermissions(m_directory, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
#endif
        QString error;
        const bool saved = store::saveUserLibrary(fixture(u"Attempted replacement"_s), &error, &original);
#ifdef Q_OS_WIN
        const int restored = QProcess::execute(u"icacls.exe"_s, {directory, u"/remove:d"_s, principal});
        QCOMPARE(restored, 0);
#else
        QVERIFY(QFile::setPermissions(m_directory, permissions));
#endif
        QVERIFY2(!saved, "The restricted directory must reject library writes.");
        QVERIFY(!error.isEmpty());
        QCOMPARE(bytes(path), before);
        QVERIFY(!QFile::exists(store::userLibraryBackupPath()));
        QVERIFY(QFile::remove(path));
    }

    void missingFactoryPackKeepsApplicationSelectorsAndProjectParts()
    {
        const auto manifest = io::readResource(u":/catalog/manifest.json"_s);
        QVERIFY(manifest.has_value());
        const auto result=cat::loadFactoryCatalog(*manifest,[](const QString &path)->std::optional<QByteArray>{
            if (path.endsWith(u"catalog-review-1-38-2026-12.json")) return std::nullopt;
            return io::readResource(path);
        });
        QVERIFY(result.hasBase);
        QCOMPARE(result.errors.size(),qsizetype(1));
        // Later packs contain three complete sourced rows from the missing pack.
        QCOMPARE(result.library.catalogParts.size(),size_t(2047));
        const auto *recovered=documentedConnector(result.library,u"TE Connectivity"_s,u"1473416-2"_s);
        QVERIFY(recovered);
        QCOMPARE(recovered->value(u"keyCode").toString(),u"4"_s);
        auto lib=result.library;
        addCatalogSelectorParts(lib);
        const auto *record=documentedConnector(lib,u"TE Connectivity"_s,u"DTM06-4S"_s);
        QVERIFY(record);
        const auto reference=catalogReference(*record);
        QVERIFY(lib.connectorPart(u"DTM06-4S"_s));
        CatalogPicker picker(u"Connector fault fixture"_s);
        std::vector<CatalogChoice> choices;
        for (const auto &part:lib.catalogParts) if(part.value(u"category").toString()==u"connectors")
            choices.push_back({catalogReference(part),catalogChoiceLabel(part),part});
        picker.setChoices(std::move(choices));
        picker.findChild<QLineEdit *>()->setText(u"DTM06-4S"_s);
        auto *list=picker.findChild<QListWidget *>();
        QVERIFY(list);
        for(int i=0;i<list->count();++i) if(list->item(i)->data(Qt::UserRole).toString()==reference) list->setCurrentRow(i);
        QVERIFY(list->currentItem());
        QTest::keyClick(list,Qt::Key_Return);
        QCOMPARE(picker.chosenId(),reference);
        QVERIFY(picker.canApply());
        Harness h;
        Connector c; c.id=u"c1"_s;c.label=u"C1"_s;c.manufacturer=u"TE Connectivity"_s;c.partNumber=u"DTM06-4S"_s;
        c.extra[u"catalogRef"]=reference;
        for(int i=1;i<=4;++i)c.pins.push_back(Pin{u"p%1"_s.arg(i),QString::number(i)});
        h.connectors={c};
        Document document;
        document.model()->setUserLibrary(result.library);
        document.model()->reset(h);
        QTemporaryDir files;
        auto path=files.filePath(u"partial-factory.tbh"_s);
        QString error;
        QVERIFY2(document.saveAs(path,&error),qPrintable(error));
        Document reopened;
        QVERIFY2(reopened.open(path,&error),qPrintable(error));
        QVERIFY(catalogConnectorRecord(reopened.model()->library(),reopened.model()->harness().connectors.front()));
        const auto bom=bom::buildBom(reopened.model()->harness(),reopened.model()->library());
        QVERIFY(std::any_of(bom.parts.begin(),bom.parts.end(),[](const auto &line){return line.partNumber==u"DTM06-4S" && line.quantity==1;}));
    }
};
QTEST_MAIN(TestProfileStorage)
#include "tst_profile_storage.moc"
