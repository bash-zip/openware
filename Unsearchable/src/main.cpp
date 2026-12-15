// OpenWare Unsearchable — application entry point.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("OpenWareUnsearchable"));
    QApplication::setOrganizationName(QStringLiteral("OpenWare"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    ow::MainWindow window;
    window.show();
    return app.exec();
}
