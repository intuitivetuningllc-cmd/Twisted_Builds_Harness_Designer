// SPDX-License-Identifier: GPL-3.0-or-later
#include "DevelopmentProfile.h"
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
    parser.addPositionalArgument(QStringLiteral("file"),
                                 QApplication::translate("main", "Harness file to open."));
    parser.process(app);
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
    window.show();
    if (!parser.positionalArguments().isEmpty())
        window.openFile(parser.positionalArguments().constFirst());
    return app.exec();
}
