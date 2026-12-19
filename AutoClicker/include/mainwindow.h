// OpenWare AutoClicker — main application window.
// SPDX-License-Identifier: MIT
#pragma once

#include "clickplan.h"

#include <QMainWindow>
#include <QSettings>
#include <QTimer>

#ifdef OW_HAVE_X11
#include "x11clicker.h"
#include "x11hotkey.h"
#endif

class QLabel;
class QPushButton;
class QSpinBox;
class QComboBox;
class QRadioButton;
class QSystemTrayIcon;

namespace ow {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void toggleClicking();
    void pickFixedPoint();
    void updateStatus();
    void updatePlan();
    void configureHotkey();
    void warnAboutWayland();

private:
    void buildUi();
    QString humanInterval() const;
    ClickPlan currentPlan() const;

    QSettings settings_;
    QTimer statusTimer_;

    QComboBox *buttonCombo_ = nullptr;
    QComboBox *typeCombo_ = nullptr;
    QSpinBox *intervalMs_ = nullptr;
    QRadioButton *followRadio_ = nullptr;
    QRadioButton *fixedRadio_ = nullptr;
    QPushButton *pickButton_ = nullptr;
    QSpinBox *repeatCount_ = nullptr;
    QLabel *positionLabel_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QPushButton *toggleButton_ = nullptr;
    QSystemTrayIcon *tray_ = nullptr;
    QString hotkeyError_;
    void updateOwnWindowRect();

    long clicksAtStart_ = 0;
    QString hotkeyName_ = QStringLiteral("F6");
    bool suppressWaylandWarning_ = false;

#ifdef OW_HAVE_X11
    X11Clicker clicker_;
    X11Hotkey hotkey_;
    bool clicking_ = false;
    void applyHotkey();
#endif
};

} // namespace ow
