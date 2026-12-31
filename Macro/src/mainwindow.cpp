// OpenWare Macro — main application window implementation.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include "actionlistdialog.h"
#include "macroglobals.h"

#include <QApplication>
#include <QCheckBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMenuBar>
#include <QMutex>
#include <QStyle>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>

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
                QStringLiteral("OpenWare"), QStringLiteral("Macro"))
#ifdef OW_HAVE_X11
    , recorder_(settings_.value(QStringLiteral("xdisplay")).toString())
    , player_(settings_.value(QStringLiteral("xdisplay")).toString())
#endif
{
    setWindowTitle(tr("OpenWare Macro"));
    setWindowIcon(loadIcon(QStringLiteral("com.openware.Macro.svg")));
    resize(360, 96);
    setFixedSize(360, 96);

    speed_ = settings_.value(QStringLiteral("speed"), 1.0).toDouble();
    loops_ = settings_.value(QStringLiteral("loops"), 1).toInt();
    infinite_ = settings_.value(QStringLiteral("infinite"), false).toBool();
    recordHotkey_ = settings_.value(QStringLiteral("recordHotkey"), QStringLiteral("F8")).toString();
    playHotkey_ = settings_.value(QStringLiteral("playHotkey"), QStringLiteral("F9")).toString();
    suppressWaylandWarning_ = settings_.value(QStringLiteral("suppressWaylandWarning"), false).toBool();

    buildUi();
    buildMenu();
    applyHotkeys();

    connect(&statusTimer_, &QTimer::timeout, this, &MainWindow::updateStatus);
    statusTimer_.start(120);
    updateStatus();

    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland")))
        warnAboutWayland();
}

MainWindow::~MainWindow()
{
#ifdef OW_HAVE_X11
    hotkeys_.stop();
    stopRecordingInternal();
    stopPlaybackInternal();
#endif
}

QToolButton *MainWindow::makeButton(const QString &iconName, const QString &text,
                                    const char *slot)
{
    auto *button = new QToolButton(this);
    button->setIcon(loadIcon(iconName));
    button->setText(text);
    button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    connect(button, SIGNAL(clicked()), this, slot);
    return button;
}

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(8, 6, 8, 4);
    layout->setSpacing(4);

    auto *buttons = new QHBoxLayout();
    buttons->setSpacing(2);
    buttons->addWidget(makeButton(QStringLiteral("open"), tr("Open"),
                                  SLOT(openMacro())));
    buttons->addWidget(makeButton(QStringLiteral("save"), tr("Save"),
                                  SLOT(saveMacro())));
    recButton_ = makeButton(QStringLiteral("record"), tr("Rec"),
                            SLOT(toggleRecording()));
    buttons->addWidget(recButton_);
    playButton_ = makeButton(QStringLiteral("play"), tr("Play"),
                             SLOT(togglePlayback()));
    buttons->addWidget(playButton_);
    buttons->addWidget(makeButton(QStringLiteral("list"), tr("Actions"),
                                  SLOT(showActionList())));
    layout->addLayout(buttons);

    statusLabel_ = new QLabel(tr("Ready"), central);
    statusLabel_->setAlignment(Qt::AlignCenter);
    statusLabel_->setObjectName(QStringLiteral("statusLabel"));
    layout->addWidget(statusLabel_);

    setCentralWidget(central);
}

void MainWindow::buildMenu()
{
    auto *bar = menuBar();
    QMenu *menu = bar->addMenu(tr("&Options"));

    QMenu *speedMenu = menu->addMenu(tr("Play &Speed"));
    const QList<QPair<QString, double>> speeds = {
        { tr("0.1x"), 0.1 }, { tr("0.25x"), 0.25 }, { tr("0.5x"), 0.5 },
        { tr("1x"), 1.0 }, { tr("2x"), 2.0 }, { tr("4x"), 4.0 },
        { tr("8x"), 8.0 }, { tr("20x"), 20.0 }, { tr("100x"), 100.0 },
    };
    for (const auto &s : speeds) {
        QAction *a = speedMenu->addAction(s.first);
        a->setCheckable(true);
        a->setChecked(std::fabs(speed_ - s.second) < 0.0001);
        connect(a, &QAction::triggered, this, [this, a, s, speedMenu]() {
            speed_ = s.second;
            settings_.setValue(QStringLiteral("speed"), speed_);
            for (QAction *other : speedMenu->actions())
                other->setChecked(other == a);
        });
    }

    QMenu *loopMenu = menu->addMenu(tr("Play &Loops"));
    QAction *infAction = loopMenu->addAction(tr("Continuous Playback"));
    infAction->setCheckable(true);
    infAction->setChecked(infinite_);
    connect(infAction, &QAction::triggered, this, [this, infAction]() {
        infinite_ = infAction->isChecked();
        settings_.setValue(QStringLiteral("infinite"), infinite_);
    });
    for (int n : { 1, 2, 5, 10, 100 }) {
        QAction *a = loopMenu->addAction(tr("Play %1 times").arg(n));
        a->setCheckable(true);
        a->setChecked(!infinite_ && loops_ == n);
        connect(a, &QAction::triggered, this, [this, a, n, infAction, loopMenu]() {
            infinite_ = false;
            loops_ = n;
            settings_.setValue(QStringLiteral("infinite"), infinite_);
            settings_.setValue(QStringLiteral("loops"), loops_);
            infAction->setChecked(false);
            for (QAction *other : loopMenu->actions())
                if (other != infAction)
                    other->setChecked(other == a);
        });
    }

    menu->addSeparator();
    QAction *recHotkeyAction = menu->addAction(tr("Recording Hotkey\u2026"));
    connect(recHotkeyAction, &QAction::triggered, this, [this]() {
        QString text = recordHotkey_;
        if (ActionListDialog::promptForHotkey(this, tr("Recording hotkey (e.g. F8 or Ctrl+Alt+R)"), &text)) {
            recordHotkey_ = text;
            settings_.setValue(QStringLiteral("recordHotkey"), recordHotkey_);
            applyHotkeys();
        }
    });
    QAction *playHotkeyAction = menu->addAction(tr("Playback Hotkey\u2026"));
    connect(playHotkeyAction, &QAction::triggered, this, [this]() {
        QString text = playHotkey_;
        if (ActionListDialog::promptForHotkey(this, tr("Playback hotkey (e.g. F9 or Ctrl+Alt+P)"), &text)) {
            playHotkey_ = text;
            settings_.setValue(QStringLiteral("playHotkey"), playHotkey_);
            applyHotkeys();
        }
    });

    alwaysOnTopAction_ = menu->addAction(tr("Always on Top"));
    alwaysOnTopAction_->setCheckable(true);
    alwaysOnTopAction_->setChecked(settings_.value(QStringLiteral("alwaysOnTop"), true).toBool());
    connect(alwaysOnTopAction_, &QAction::triggered, this, [this]() {
        setAlwaysOnTop(alwaysOnTopAction_->isChecked());
    });
    setAlwaysOnTop(alwaysOnTopAction_->isChecked());

    QAction *showCaptions = menu->addAction(tr("Show Captions"));
    showCaptions->setCheckable(true);
    showCaptions->setChecked(true);
    connect(showCaptions, &QAction::triggered, this, [this](bool on) {
        for (QToolButton *b : findChildren<QToolButton *>())
            b->setToolButtonStyle(on ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonIconOnly);
    });

    menu->addSeparator();
    QAction *aboutAction = menu->addAction(tr("About OpenWare Macro 1.0"));
    connect(aboutAction, &QAction::triggered, this, &MainWindow::about);
}

void MainWindow::setAlwaysOnTop(bool on)
{
    // Keep the small recorder toolbar above other windows; on Wayland this is
    // a request the compositor may ignore.
    if (on) {
        setWindowFlag(Qt::WindowStaysOnTopHint, true);
        show();
    } else {
        setWindowFlag(Qt::WindowStaysOnTopHint, false);
        show();
    }
    if (alwaysOnTopAction_)
        settings_.setValue(QStringLiteral("alwaysOnTop"), on);
}

void MainWindow::about()
{
    QMessageBox::information(this, tr("About OpenWare Macro"),
        tr("<b>OpenWare Macro 1.0</b><br>"
           "A lightweight mouse and keyboard macro recorder for Linux."
           "<br><br>Recordings stay on this machine and are never transmitted."
           "<br><br>MIT License \u2014 https://github.com/bash-zip/openware"));
}

void MainWindow::warnAboutWayland()
{
    if (suppressWaylandWarning_)
        return;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Information);
    box.setWindowTitle(tr("Wayland session detected"));
    box.setText(tr(
        "You are running a Wayland session.\n\n"
        "Wayland security prevents applications from recording the global "
        "keyboard or mouse. OpenWare Macro therefore:\n"
        "  \u2022 cannot record input from native Wayland windows;\n"
        "  \u2022 can record and replay input only for applications running "
        "under XWayland (X11 compatibility mode), when an X server is available.\n\n"
        "For full functionality, log in with an X11 session."));
    QCheckBox *dontShow = nullptr;
#ifdef QT_WIDGETS_LIB
    dontShow = new QCheckBox(tr("Don't show this again"), &box);
    box.setCheckBox(dontShow);
#endif
    box.exec();
    if (dontShow && dontShow->isChecked()) {
        suppressWaylandWarning_ = true;
        settings_.setValue(QStringLiteral("suppressWaylandWarning"), true);
    }
}

void MainWindow::toggleRecording()
{
#ifdef OW_HAVE_X11
    if (recording_) {
        stopRecordingInternal();
        updateStatus();
        return;
    }
    if (player_.isRunning()) {
        QMessageBox::warning(this, tr("OpenWare Macro"),
                             tr("Cannot record while playback is running."));
        return;
    }
    if (actionList_)
        actionList_->hide();
    doc_.clear();
    lastMoveMs_ = 0;
    QString error;
    // The callback runs on the recorder thread; doc_ is guarded by recordMutex_.
    if (!recorder_.start([this](const MacroAction &a) {
            QMutexLocker lock(&recordMutex_);
            if (a.type == ActionType::MouseMove) {
                // Throttle recorded mouse moves to ~60 Hz and skip repeats.
                if (a.t - lastMoveMs_ < 15)
                    return;
                lastMoveMs_ = a.t;
                if (!doc_.isEmpty()
                    && doc_.actions.last().type == ActionType::MouseMove
                    && doc_.actions.last().pos == a.pos)
                    return;
            }
            doc_.add(a);
        }, &error)) {
        QMessageBox::critical(this, tr("Recording failed"), error);
        return;
    }
    recording_ = true;
#endif
    updateStatus();
}

void MainWindow::togglePlayback()
{
#ifdef OW_HAVE_X11
    if (player_.isRunning()) {
        stopPlaybackInternal();
        updateStatus();
        return;
    }
    if (recording_) {
        QMessageBox::warning(this, tr("OpenWare Macro"),
                             tr("Cannot play while recording."));
        return;
    }
    if (doc_.isEmpty()) {
        QMessageBox::information(this, tr("OpenWare Macro"),
                                 tr("Nothing recorded yet. Press %1 to record first.")
                                     .arg(recordHotkey_));
        return;
    }
    QString error;
    if (!player_.start(doc_.actions, speed_, infinite_ ? 0 : loops_, &error)) {
        QMessageBox::critical(this, tr("Playback failed"), error);
        return;
    }
#endif
    updateStatus();
}

void MainWindow::togglePlayPause()
{
#ifdef OW_HAVE_X11
    if (player_.isRunning()) {
        if (player_.isPaused())
            player_.resume();
        else
            player_.pause();
        updateStatus();
        return;
    }
#endif
    togglePlayback();
}

void MainWindow::openMacro()
{
    if (recording_) {
        QMessageBox::information(this, tr("OpenWare Macro"),
                                 tr("Stop recording before opening a macro."));
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open Macro"), defaultMacroDirectory(),
        tr("OpenWare Macros (*.owmacro);;All Files (*)"));
    if (path.isEmpty())
        return;
    QString error;
    MacroDoc loaded;
    if (!loaded.loadFromFile(path, &error)) {
        QMessageBox::critical(this, tr("Open Failed"), error);
        return;
    }
    doc_ = loaded;
    if (actionList_)
        actionList_->setDocument(&doc_);
    updateStatus();
}

void MainWindow::saveMacro()
{
    if (recording_) {
        QMessageBox::information(this, tr("OpenWare Macro"),
                                 tr("Stop recording before saving a macro."));
        return;
    }
    if (doc_.isEmpty()) {
        QMessageBox::information(this, tr("OpenWare Macro"), tr("Nothing to save."));
        return;
    }
    QString suggested = defaultMacroDirectory() + QStringLiteral("/macro.owmacro");
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save Macro"), suggested,
        tr("OpenWare Macros (*.owmacro);;All Files (*)"));
    if (path.isEmpty())
        return;
    QString error;
    if (!doc_.saveToFile(path, &error)) {
        QMessageBox::critical(this, tr("Save Failed"), error);
        return;
    }
    updateStatus();
}

void MainWindow::showActionList()
{
    if (recording_) {
        QMessageBox::information(this, tr("OpenWare Macro"),
                                 tr("Stop recording before editing the action list."));
        return;
    }
    if (!actionList_) {
        actionList_ = new ActionListDialog(this);
    }
    actionList_->setDocument(&doc_);
    actionList_->show();
    actionList_->raise();
    actionList_->activateWindow();
}

void MainWindow::updateStatus()
{
#ifdef OW_HAVE_X11
    int state = 0; // 0 ready, 1 recording, 2 playing
    QString text;
    if (recording_) {
        state = 1;
        const int n = [this]() { QMutexLocker lock(&recordMutex_); return doc_.actions.size(); }();
        text = tr("Recording\u2026 %1 actions (press %2 to stop)")
                   .arg(n).arg(recordHotkey_);
    } else if (player_.isRunning()) {
        state = 2;
        if (player_.isPaused()) {
            text = tr("Playback paused (press %1 to resume)").arg(playHotkey_);
        } else {
            const int loop = player_.currentLoop();
            const int total = player_.totalLoops();
            text = total == 0
                ? tr("Playing\u2026 loop %1 (\u221e, press %2 to pause)")
                      .arg(loop).arg(playHotkey_)
                : tr("Playing\u2026 loop %1/%2 (press %3 to pause)")
                      .arg(loop).arg(total).arg(playHotkey_);
        }
    }
    if (state != 0) {
        if (lastState_ != state) {
            recButton_->setIcon(loadIcon(QStringLiteral("stop.svg")));
            playButton_->setIcon(loadIcon(QStringLiteral("stop.svg")));
            recButton_->setText(state == 1 ? tr("Stop") : tr("Rec"));
            playButton_->setText(state == 2 ? tr("Stop") : tr("Play"));
            lastState_ = state;
        }
        statusLabel_->setText(text);
        return;
    }
    if (lastState_ != 0) {
        recButton_->setIcon(loadIcon(QStringLiteral("record.svg")));
        playButton_->setIcon(loadIcon(QStringLiteral("play.svg")));
        recButton_->setText(tr("Rec"));
        playButton_->setText(tr("Play"));
        lastState_ = 0;
    }
#endif
    statusLabel_->setText(doc_.isEmpty()
        ? tr("Ready \u2014 press %1 to record").arg(recordHotkey_)
        : tr("Ready \u2014 %1 actions, %2 s (press %3 to play)")
              .arg(doc_.actions.size())
              .arg(doc_.durationMs() / 1000.0, 0, 'f', 1)
              .arg(playHotkey_));
}

void MainWindow::applyHotkeys()
{
#ifdef OW_HAVE_X11
    hotkeys_.stop();
    QString error;
    HotkeySpec rec, play;
    if (X11Hotkeys::parse(recordHotkey_, &rec, &error)
        && X11Hotkeys::parse(playHotkey_, &play, &error)) {
        QList<QPair<QString, HotkeySpec>> list;
        list.append({ QStringLiteral("record"), rec });
        list.append({ QStringLiteral("play"), play });
        hotkeys_.hotkeyCallback = [this](const QString &id) {
            QMetaObject::invokeMethod(this, id == QStringLiteral("record")
                ? SLOT(toggleRecording()) : SLOT(togglePlayPause()),
                Qt::QueuedConnection);
        };
        if (!hotkeys_.setHotkeys(list, &error)) {
            // Non-fatal: buttons still work.
            statusLabel_->setToolTip(error);
        }
    } else {
        statusLabel_->setToolTip(error);
    }
#endif
}

void MainWindow::stopRecordingInternal()
{
#ifdef OW_HAVE_X11
    if (!recording_)
        return;
    recording_ = false;
    recorder_.stop();
    if (actionList_)
        actionList_->setDocument(&doc_);
#endif
}

void MainWindow::stopPlaybackInternal()
{
#ifdef OW_HAVE_X11
    if (player_.isRunning())
        player_.stop();
#endif
}

void MainWindow::closeEvent(QCloseEvent *event)
{
#ifdef OW_HAVE_X11
    hotkeys_.stop();
    stopRecordingInternal();
    stopPlaybackInternal();
#else
    Q_UNUSED(event);
#endif
}

} // namespace ow
