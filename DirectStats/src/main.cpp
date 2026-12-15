// OpenWare DirectStats — application entry point.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("OpenWareDirectStats"));
    QApplication::setOrganizationName(QStringLiteral("OpenWare"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Visual disk usage analyser (WinDirStat-inspired)."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("directory"),
                                 QStringLiteral("Directory to analyse on start."),
                                 QStringLiteral("[directory]"));

    // Hidden helper for generating documentation screenshots:
    //   OpenWareDirectStats --screenshot out.png [directory]
    QString shotPath;
    QStringList arguments = app.arguments();
    for (int i = 0; i + 1 < arguments.size(); ++i) {
        if (arguments.at(i) == QStringLiteral("--screenshot")) {
            shotPath = arguments.at(i + 1);
            arguments.removeAt(i);
            arguments.removeAt(i);
            break;
        }
    }
    parser.parse(arguments);
    const QStringList args = parser.positionalArguments();

    ow::MainWindow window;
    window.show();
    if (!args.isEmpty())
        QTimer::singleShot(0, &window, [&window, args]() {
            window.openPath(args.first());
        });
    if (!shotPath.isEmpty()) {
        QTimer::singleShot(5000, &app, [&app, &window, shotPath]() {
            window.grab().save(shotPath);
            app.quit();
        });
        return app.exec();
    }
    return app.exec();
}
