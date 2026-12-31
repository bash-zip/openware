// OpenWare AutoClicker — main application window implementation.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMenu>
#include <QMessageBox>
#include <QStatusBar>
#include <QPushButton>
#include <QRadioButton>
#include <QShortcut>
#include <QSpinBox>
#include <QSystemTrayIcon>
#include <QThread>
#include <QVBoxLayout>

namespace ow {

namespace {
QIcon loadIcon(const QString &name)
{
    return QIcon(QStringLiteral(":/icons/%1").arg(name));
}
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , settings_(QSettings::NativeFormat, QSettings::UserScope,
                QStringLiteral("OpenWare"), QStringLiteral("AutoClicker"))
#ifdef OW_HAVE_X11
    , clicker_(settings_.value(QStringLiteral("xdisplay")).toString())
#endif
{
    setWindowTitle(tr("OpenWare AutoClicker"));
    setWindowIcon(loadIcon(QStringLiteral("com.openware.AutoClicker.svg")));
    setFixedSize(380, 320);

    hotkeyName_ = settings_.value(QStringLiteral("hotkey"), QStringLiteral("F6")).toString();
    suppressWaylandWarning_ =
        settings_.value(QStringLiteral("suppressWaylandWarning"), false).toBool();

    buildUi();

    statusTimer_.setInterval(100);
    connect(&statusTimer_, &QTimer::timeout, this, &MainWindow::updateStatus);
    statusTimer_.start();
    updateStatus();

    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland")))
        warnAboutWayland();
}

MainWindow::~MainWindow() = default;

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *form = new QFormLayout(central);
    form->setContentsMargins(12, 12, 12, 8);
    form->setSpacing(8);

    // Interval with a human-readable hint.
    auto *intervalBox = new QWidget(central);
    auto *intervalLayout = new QHBoxLayout(intervalBox);
    intervalLayout->setContentsMargins(0, 0, 0, 0);
    intervalMs_ = new QSpinBox(intervalBox);
    intervalMs_->setRange(1, 3'600'000);
    intervalMs_->setSingleStep(50);
    intervalMs_->setSuffix(QStringLiteral(" ms"));
    intervalMs_->setValue(settings_.value(QStringLiteral("intervalMs"), 1000).toInt());
    connect(intervalMs_, &QSpinBox::valueChanged, this, &MainWindow::updatePlan);
    intervalLayout->addWidget(intervalMs_);
    auto *intervalHint = new QLabel(intervalBox);
    intervalHint->setObjectName(QStringLiteral("intervalHint"));
    intervalLayout->addStretch();
    intervalLayout->addWidget(intervalHint);
    form->addRow(tr("Click every:"), intervalBox);
    intervalHint->setText(humanInterval());

    buttonCombo_ = new QComboBox(central);
    buttonCombo_->addItem(tr("Left button"), 1);
    buttonCombo_->addItem(tr("Middle button"), 2);
    buttonCombo_->addItem(tr("Right button"), 3);
    buttonCombo_->setCurrentIndex(settings_.value(QStringLiteral("button"), 0).toInt());
    form->addRow(tr("Mouse button:"), buttonCombo_);

    typeCombo_ = new QComboBox(central);
    typeCombo_->addItem(tr("Single click"));
    typeCombo_->addItem(tr("Double click"));
    typeCombo_->setCurrentIndex(settings_.value(QStringLiteral("doubleClick"), false).toBool() ? 1 : 0);
    form->addRow(tr("Click type:"), typeCombo_);

    // Location.
    auto *locationBox = new QWidget(central);
    auto *locationLayout = new QHBoxLayout(locationBox);
    locationLayout->setContentsMargins(0, 0, 0, 0);
    followRadio_ = new QRadioButton(tr("Follow mouse"), locationBox);
    fixedRadio_ = new QRadioButton(tr("Fixed point:"), locationBox);
    pickButton_ = new QPushButton(tr("Pick…"), locationBox);
    pickButton_->setEnabled(false);
    positionLabel_ = new QLabel(locationBox);
    locationLayout->addWidget(followRadio_);
    locationLayout->addWidget(fixedRadio_);
    locationLayout->addWidget(pickButton_);
    locationLayout->addStretch();
    form->addRow(tr("Click where:"), locationBox);
    form->addRow(QString(), positionLabel_);

    const bool fixed = settings_.value(QStringLiteral("fixedPoint"), false).toBool();
    (fixed ? fixedRadio_ : followRadio_)->setChecked(true);
    pickButton_->setEnabled(fixed);
    connect(followRadio_, &QRadioButton::toggled, this, [this](bool on) {
        pickButton_->setEnabled(!on);
        if (on)
            positionLabel_->clear();
        updatePlan();
    });
    connect(pickButton_, &QPushButton::clicked, this, &MainWindow::pickFixedPoint);

    // Repetition.
    repeatCount_ = new QSpinBox(central);
    repeatCount_->setRange(0, 1'000'000);
    repeatCount_->setSpecialValueText(tr("Infinite"));
    repeatCount_->setValue(settings_.value(QStringLiteral("repeat"), 0).toInt());
    form->addRow(tr("Repeats (0 = infinite):"), repeatCount_);

    // Start/stop.
    toggleButton_ = new QPushButton(tr("Start Clicking (F6)"), central);
    toggleButton_->setMinimumHeight(36);
    connect(toggleButton_, &QPushButton::clicked, this, &MainWindow::toggleClicking);
    form->addRow(toggleButton_);

    statusLabel_ = new QLabel(tr("Ready"), central);
    statusLabel_->setAlignment(Qt::AlignCenter);
    form->addRow(statusLabel_);

    setCentralWidget(central);

    // Menu.
    QMenu *options = menuBar()->addMenu(tr("&Options"));
    QAction *hotkeyAction = options->addAction(tr("Toggle &Hotkey\u2026"));
    connect(hotkeyAction, &QAction::triggered, this, &MainWindow::configureHotkey);
    QAction *aboutAction = options->addAction(tr("About OpenWare AutoClicker"));
    connect(aboutAction, &QAction::triggered, this, [this]() {
        QMessageBox::information(this, tr("About OpenWare AutoClicker"),
            tr("<b>OpenWare AutoClicker 1.0</b><br>"
               "Automatic mouse clicking with configurable interval, button "
               "and position. Requires X11 (or XWayland)."
               "<br><br>MIT License \u2014 https://github.com/bash-zip/openware"));
    });

#ifdef OW_HAVE_X11
    applyHotkey();
#endif
    updatePlan();

    // Tray icon: a always-reachable Start/Stop, independent of window focus.
    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        tray_ = new QSystemTrayIcon(loadIcon(QStringLiteral("com.openware.AutoClicker.svg")), this);
        tray_->setToolTip(tr("OpenWare AutoClicker"));
        auto *menu = new QMenu(this);
        auto *toggle = menu->addAction(tr("Start/Stop (F6)"));
        connect(toggle, &QAction::triggered, this, &MainWindow::toggleClicking);
        tray_->setContextMenu(menu);
        connect(tray_, &QSystemTrayIcon::activated, this,
                [this](QSystemTrayIcon::ActivationReason reason) {
                    if (reason == QSystemTrayIcon::Trigger)
                        toggleClicking();
                });
        tray_->show();
    }

    // Escape always stops clicking when the window has focus.
    auto *escape = new QShortcut(Qt::Key_Escape, this);
    escape->setContext(Qt::WindowShortcut);
    connect(escape, &QShortcut::activated, this, [this]() {
        if (clicking_)
            toggleClicking();
    });
}

QString MainWindow::humanInterval() const
{
    const int ms = intervalMs_->value();
    if (ms < 1000)
        return tr("%1 clicks/second").arg(1000.0 / ms, 0, 'f', 1);
    return tr("one click every %1 s").arg(ms / 1000.0, 0, 'f', 2);
}

ClickPlan MainWindow::currentPlan() const
{
    ClickPlan plan;
    plan.intervalMs = intervalMs_->value();
    plan.button = buttonCombo_->currentData().toInt();
    plan.doubleClick = typeCombo_->currentIndex() == 1;
    plan.location = fixedRadio_->isChecked() ? ClickLocation::FixedPoint
                                             : ClickLocation::FollowMouse;
    plan.fixedX = settings_.value(QStringLiteral("fixedX"), 0).toInt();
    plan.fixedY = settings_.value(QStringLiteral("fixedY"), 0).toInt();
    plan.repeatCount = repeatCount_->value();
    return plan;
}

void MainWindow::updatePlan()
{
    // Persist current settings so restarts keep them.
    settings_.setValue(QStringLiteral("intervalMs"), intervalMs_->value());
    settings_.setValue(QStringLiteral("button"), buttonCombo_->currentIndex());
    settings_.setValue(QStringLiteral("doubleClick"), typeCombo_->currentIndex() == 1);
    settings_.setValue(QStringLiteral("fixedPoint"), fixedRadio_->isChecked());
    settings_.setValue(QStringLiteral("repeat"), repeatCount_->value());
    for (QWidget *hint : { intervalMs_->parentWidget() }) {
        auto *label = hint->findChild<QLabel *>(QStringLiteral("intervalHint"));
        if (label)
            label->setText(humanInterval());
    }
    updateStatus();
}

void MainWindow::pickFixedPoint()
{
    // 3-2-1 countdown, then capture the pointer position via the cursor.
    auto *counter = new QLabel(this);
    counter->setAlignment(Qt::AlignCenter);
    statusBar()->showMessage(tr("Move the mouse to the target position\u2026"), 4000);
    for (int i = 3; i > 0; --i) {
        counter->setText(QStringLiteral("%1\u2026").arg(i));
        counter->show();
        QApplication::processEvents(QEventLoop::AllEvents, 300);
        QThread::msleep(300);
    }
    counter->hide();
    delete counter;
    const QPoint p = QCursor::pos();
    settings_.setValue(QStringLiteral("fixedX"), p.x());
    settings_.setValue(QStringLiteral("fixedY"), p.y());
    positionLabel_->setText(tr("Clicking at (%1, %2)").arg(p.x()).arg(p.y()));
}

void MainWindow::toggleClicking()
{
#ifdef OW_HAVE_X11
    if (clicking_ || clicker_.isRunning()) {
        clicker_.stop();
        clicking_ = false;
        setWindowFlag(Qt::WindowStaysOnTopHint, false);
        show();
        toggleButton_->setStyleSheet(QString());
        updateStatus();
        return;
    }
    ClickPlan plan = currentPlan();
    QString error;
    if (!clicker_.start(plan, &error)) {
        QMessageBox::critical(this, tr("OpenWare AutoClicker"), error);
        return;
    }
    clicking_ = true;
    clicksAtStart_ = 0;
    updateOwnWindowRect();
    // Keep the Stop button reachable above other windows while clicking.
    setWindowFlag(Qt::WindowStaysOnTopHint, true);
    show(); // changing window flags hides the window
    toggleButton_->setText(tr("STOP Clicking (%1)").arg(hotkeyName_));
    toggleButton_->setStyleSheet(
        QStringLiteral("QPushButton { background: #b00020; color: white; font-weight: bold; }"));
#else
    QMessageBox::warning(this, tr("OpenWare AutoClicker"),
                         tr("This build has no X11 support, so autoclicking is unavailable."));
#endif
    updateStatus();
}

void MainWindow::updateOwnWindowRect()
{
    clicker_.setOwnWindowRect(frameGeometry());
}

void MainWindow::moveEvent(QMoveEvent *)
{
    if (clicking_)
        updateOwnWindowRect();
}

void MainWindow::resizeEvent(QResizeEvent *)
{
    if (clicking_)
        updateOwnWindowRect();
}

void MainWindow::updateStatus()
{
#ifdef OW_HAVE_X11
    if (clicking_ || clicker_.isRunning()) {
        updateOwnWindowRect();
        const long sent = clicker_.clicksSent();
        const long total = repeatCount_->value();
        statusLabel_->setText(total > 0
            ? tr("Clicking\u2026 %1/%2").arg(sent).arg(total)
            : tr("Clicking\u2026 %1 clicks sent").arg(sent));
        if (clicking_ && !clicker_.isRunning()) {
            // Natural completion (finite repeats).
            clicking_ = false;
            setWindowFlag(Qt::WindowStaysOnTopHint, false);
            show();
            toggleButton_->setStyleSheet(QString());
            toggleButton_->setText(tr("Start Clicking (%1)").arg(hotkeyName_));
            statusLabel_->setText(tr("Finished: %1 clicks").arg(sent));
        }
        return;
    }
#endif
    if (statusLabel_->text() != tr("Ready"))
        toggleButton_->setText(tr("Start Clicking (%1)").arg(hotkeyName_));
}

void MainWindow::configureHotkey()
{
    bool ok = false;
    const QString text = QInputDialog::getText(
        this, tr("Toggle Hotkey"),
        tr("Key combination (e.g. F6 or Ctrl+Alt+A).\n"
           "Global hotkeys work on X11 only."),
        QLineEdit::Normal, hotkeyName_, &ok);
    if (!ok)
        return;
    hotkeyName_ = text.trimmed();
    settings_.setValue(QStringLiteral("hotkey"), hotkeyName_);
#ifdef OW_HAVE_X11
    applyHotkey();
#endif
    toggleButton_->setText(clicking_ ? tr("Stop Clicking (%1)").arg(hotkeyName_)
                                     : tr("Start Clicking (%1)").arg(hotkeyName_));
}

#ifdef OW_HAVE_X11
void MainWindow::applyHotkey()
{
    hotkey_.stop();
    hotkeyError_.clear();
    QString error;
    if (!hotkey_.setKey(hotkeyName_, &error)) {
        hotkeyError_ = tr("Global hotkey %1 is unavailable: %2. "
                          "Use the window or tray button to start/stop.")
                           .arg(hotkeyName_, error);
        statusBar()->showMessage(hotkeyError_);
        return;
    }
    hotkey_.onPress = [this]() {
        QMetaObject::invokeMethod(this, "toggleClicking", Qt::QueuedConnection);
    };
    statusBar()->showMessage(tr("Toggle hotkey: %1").arg(hotkeyName_), 8000);
}
#endif

void MainWindow::warnAboutWayland()
{
    if (suppressWaylandWarning_)
        return;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Information);
    box.setWindowTitle(tr("Wayland session detected"));
    box.setText(tr(
        "You are running a Wayland session.\n\n"
        "Wayland security prevents applications from clicking into other "
        "native Wayland windows. OpenWare AutoClicker can click only inside "
        "applications running under XWayland (X11 compatibility mode), and "
        "global hotkeys will not work.\n\n"
        "For full functionality, log in with an X11 session."));
    auto *dontShow = new QCheckBox(tr("Don't show this again"), &box);
    box.setCheckBox(dontShow);
    box.exec();
    if (dontShow->isChecked()) {
        suppressWaylandWarning_ = true;
        settings_.setValue(QStringLiteral("suppressWaylandWarning"), true);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
#ifdef OW_HAVE_X11
    hotkey_.stop();
    clicker_.stop();
#else
    Q_UNUSED(event);
#endif
}

} // namespace ow
