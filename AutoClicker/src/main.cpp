// OpenWare AutoClicker — application entry point.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include <QApplication>

#ifdef OW_HAVE_X11
#include <X11/Xlib.h>
#endif

int main(int argc, char *argv[])
{
#ifdef OW_HAVE_X11
    // Required for using Xlib from multiple threads (clicker, hotkey).
    XInitThreads();
#endif
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("OpenWareAutoClicker"));
    QApplication::setOrganizationName(QStringLiteral("OpenWare"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    ow::MainWindow window;
    window.show();
    return app.exec();
}
