// OpenWare Unsearchable — application entry point.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include <QApplication>
#include <QTimer>

int main(int argc, char *argv[])
{{

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("OpenWareUnsearchable"));
    QApplication::setOrganizationName(QStringLiteral("OpenWare"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    // Hidden helper for generating documentation screenshots:
    //   OpenWareUnsearchable --screenshot out.png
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
