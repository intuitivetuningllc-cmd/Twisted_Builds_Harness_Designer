// SPDX-License-Identifier: GPL-3.0-or-later
#include "DevelopmentProfile.h"
#include "LibraryStore.h"
#include "Translations.h"
#include "io/CatalogCsv.h"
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
    tbh::app::configureDevelopmentProfile();
    QApplication::setApplicationDisplayName(
        QApplication::translate("main", "Twisted Builds Harness Designer (%1)").arg(QStringLiteral(TBH_PREVIEW_NAME)));
    QApplication::setApplicationVersion(QStringLiteral(TBH_APP_VERSION));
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
    parser.addPositionalArgument(QStringLiteral("file"),
                                 QApplication::translate("main", "Harness file to open."));
    parser.process(app);
    if (parser.isSet(catalog)) {
        QString error;
        const auto baseline = tbh::app::libraryStore::defaultLibrary(&error);
        namespace cat = tbh::io::catalog;
        const QByteArray csv = cat::exportCsv(baseline);
        const auto preview = cat::previewCsv(csv, {});
        const auto copy = cat::apply({}, preview);
        if (!error.isEmpty() || baseline.catalogParts.empty() || !preview.error.isEmpty()
            || copy.catalogParts != baseline.catalogParts || cat::exportCsv(copy) != csv) {
            qCritical("Catalog validation failed: %s", qPrintable(error + preview.error));
            return 1;
        }
        QSaveFile file(parser.value(catalog));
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

    tbh::app::Theme theme;
    tbh::app::MainWindow window(&theme);
    // Maximize within the desktop work area, retaining the normal restored size
    // and native frame/controls. The non-GUI export paths above remain unchanged.
    window.showMaximized();
    if (!parser.positionalArguments().isEmpty())
        window.openFile(parser.positionalArguments().constFirst());
    return app.exec();
}
