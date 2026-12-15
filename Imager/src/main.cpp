// OpenWare Imager — application entry point.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("OpenWareImager"));
    QApplication::setOrganizationName(QStringLiteral("OpenWare"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    // Hidden helper for generating documentation screenshots:
    //   OpenWareImager --screenshot out.png
    QString shotPath;
    for (int i = 1; i < argc - 1; ++i)
        if (QByteArray(argv[i]) == QByteArrayLiteral("--screenshot"))
            shotPath = QString::fromLocal8Bit(argv[i + 1]);

    // Elevated relaunch mode: --source <file> --device <node> [--verify].
    QString source, device;
    bool verifyFlag = false;
    if (shotPath.isEmpty()) {
        QCommandLineParser parser;
        parser.setApplicationDescription(QStringLiteral("Write disk images to USB drives and SD cards."));
        parser.addHelpOption();
        parser.addVersionOption();
        parser.addOptions({
            { { QStringLiteral("s"), QStringLiteral("source") }, QStringLiteral("Image file to write"), QStringLiteral("file") },
            { { QStringLiteral("d"), QStringLiteral("device") }, QStringLiteral("Target device node (e.g. /dev/sdb)"), QStringLiteral("node") },
            { { QStringLiteral("v"), QStringLiteral("verify") }, QStringLiteral("Verify after writing") },
        });
        parser.process(app);
        source = parser.value(QStringLiteral("source"));
        device = parser.value(QStringLiteral("device"));
        verifyFlag = parser.isSet(QStringLiteral("verify"));
    }

    ow::MainWindow window(source, device, verifyFlag);
    if (!shotPath.isEmpty())
        window.populateForScreenshot();
    window.show();
    if (!shotPath.isEmpty()) {
        QTimer::singleShot(400, &app, [&app, &window, shotPath]() {
            window.grab().save(shotPath);
            app.quit();
        });
        return app.exec();
    }
    return app.exec();
}
