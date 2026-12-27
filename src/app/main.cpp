// SPDX-License-Identifier: GPL-3.0-or-later
#include "DevelopmentProfile.h"
#include "UiWatchdog.h"
#include "diagnostics/LocalDiagnostics.h"
#include "BuildInfo.h"
#include "LibraryStore.h"
#include "Translations.h"
#include "io/CatalogCsv.h"
#include "io/PrivateResources.h"
#include "ui/MainWindow.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QIcon>
#include <QSaveFile>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
#if TBH_ACCEPTANCE_TEST_BUILD
    tbh::app::configureAcceptanceProfile(QString::fromLatin1(tbh::app::buildInfo::catalogRevision),
                                        QString::fromLatin1(tbh::app::buildInfo::acceptanceProfileSuffix));
#elif TBH_DEVELOPMENT_PREVIEW
    tbh::app::configureDevelopmentProfile();
#else
    tbh::app::configureProductionProfile();
#endif
    QApplication::setApplicationDisplayName(tbh::app::buildInfo::displayName(tbh::app::developmentProfileActive()));
    QApplication::setApplicationVersion(QString::fromLatin1(TBH_ACCEPTANCE_TEST_BUILD
        ? tbh::app::buildInfo::catalogRevision : tbh::app::buildInfo::applicationVersion));
#ifndef Q_OS_MACOS
    // macOS takes the Dock icon from the bundle's .icns instead.
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/twisted-harness-designer.png")));
#endif
    tbh::app::installTranslators(app);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption templates(QStringLiteral("write-catalog-templates"),
        QApplication::translate("main", "Write the catalog CSV and AI instructions archive, then exit."),
        QStringLiteral("file"));
    parser.addOption(templates);
    const QCommandLineOption catalog(QStringLiteral("write-reviewed-catalog"),
        QApplication::translate("main", "Validate and export the bundled catalog CSV, then exit."),
        QStringLiteral("file"));
    parser.addOption(catalog);
    const QCommandLineOption active(QStringLiteral("write-active-catalog"),
        QApplication::translate("main", "Export the active user catalog from an isolated profile, then exit."),
        QStringLiteral("file"));
    parser.addOption(active);
    const QCommandLineOption isolated(QStringLiteral("isolated-profile"),
        QApplication::translate("main", "Use a separate local directory for application settings, libraries and recovery files."),
        QStringLiteral("directory"));
    parser.addOption(isolated);
    const QCommandLineOption privateLibrary(QStringLiteral("private-library"),
        QApplication::translate("main", "Read the verified local catalog and device definitions from this directory."),
        QStringLiteral("directory"));
    parser.addOption(privateLibrary);
    parser.addPositionalArgument(QStringLiteral("file"),
                                 QApplication::translate("main", "Harness file to open."));
    parser.process(app);
    if (TBH_PRIVATE_LIBRARY_ONLY && !parser.isSet(privateLibrary)) {
        qCritical("This local build requires --private-library <directory>.");
        return 1;
    }
    if (parser.isSet(privateLibrary)) {
        QString error;
        if (!tbh::io::loadPrivateResources(parser.value(privateLibrary), &error)) {
            qCritical("Private library validation failed: %s", qPrintable(error));
            return 1;
        }
    }
    if (parser.isSet(isolated) && !tbh::app::configureIsolatedProfile(parser.value(isolated))) {
        qCritical("Unable to initialize the isolated profile directory.");
        return 1;
    }
    if (parser.isSet(catalog) || parser.isSet(active)) {
        if (parser.isSet(active) && (!parser.isSet(isolated) || parser.isSet(catalog))) {
            qCritical("Select one export and provide an isolated profile for an active library export.");
            return 1;
        }
        QString error;
        const auto baseline = parser.isSet(active) ? tbh::app::libraryStore::loadUserLibrary(&error)
                                                    : tbh::app::libraryStore::defaultLibrary(&error);
        namespace cat = tbh::io::catalog;
        const QByteArray csv = cat::exportCsv(baseline);
        const auto preview = cat::previewCsv(csv, {});
        const auto copy = cat::apply({}, preview);
        if (!error.isEmpty() || baseline.catalogParts.empty() || !preview.error.isEmpty()
            || copy.catalogParts != baseline.catalogParts || cat::exportCsv(copy) != csv) {
            qCritical("Catalog validation failed: %s", qPrintable(error + preview.error));
            return 1;
        }
        QSaveFile file(parser.value(parser.isSet(active) ? active : catalog));
        if (!file.open(QIODevice::WriteOnly) || file.write(csv) != csv.size() || !file.commit()) {
            qCritical("%s", qPrintable(file.errorString()));
            return 1;
        }
        return 0;
    }
    if (parser.isSet(templates)) {
        QString error;
        const auto zip = tbh::io::catalog::templateArchive(&error);
        QSaveFile file(parser.value(templates));
        if (!zip || !file.open(QIODevice::WriteOnly) || file.write(*zip) != zip->size() || !file.commit()) {
            qCritical("%s", qPrintable(zip ? file.errorString() : error));
            return 1;
        }
        return 0;
    }

    tbh::diagnostics::initialize(tbh::app::profileDataDirectory() + QStringLiteral("/diagnostics"),
        QString::fromLatin1(tbh::app::buildInfo::applicationVersion) + QStringLiteral(" CatalogReview") + QString::fromLatin1(tbh::app::buildInfo::catalogRevision)
        + u' ' + QString::fromLatin1(tbh::app::buildInfo::gitRevision));
    tbh::app::UiWatchdog watchdog;
    tbh::app::Theme theme;
    tbh::app::MainWindow window(&theme);
    // Maximize within the desktop work area, retaining the normal restored size
    // and native frame/controls. The non-GUI export paths above remain unchanged.
    if (window.restoredWindowGeometry()) window.show();
    else window.showMaximized();
    if (!parser.positionalArguments().isEmpty())
        window.openFile(parser.positionalArguments().constFirst());
    return app.exec();
}
