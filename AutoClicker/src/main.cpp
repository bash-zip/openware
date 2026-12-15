// OpenWare AutoClicker — application entry point.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include <QApplication>
#include <QTimer>
#ifdef OW_HAVE_X11
#include <X11/Xlib.h>
#endif

int main(int argc, char *argv[])
{{
    XInitThreads();

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("OpenWareAutoClicker"));
    QApplication::setOrganizationName(QStringLiteral("OpenWare"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    // Hidden helper for generating documentation screenshots:
    //   OpenWareAutoClicker --screenshot out.png
    QString shotPath;
    for (int i = 1; i < argc - 1; ++i)
        if (QByteArray(argv[i]) == QByteArrayLiteral("--screenshot"))
            shotPath = QString::fromLocal8Bit(argv[i + 1]);

    ow::MainWindow window;
    window.show();
    if (!shotPath.isEmpty()) {{
        QTimer::singleShot(500, &app, [&app, &window, shotPath]() {{
            window.grab().save(shotPath);
            app.quit();
        }});
        return app.exec();
    }}
    return app.exec();
}}
