// OpenWare Macro — main application window.
// SPDX-License-Identifier: MIT
#pragma once

#include "macrodoc.h"

#include <QMainWindow>
#include <QMutex>
#include <QSettings>
#include <QTimer>

#ifdef OW_HAVE_X11
#include "x11hotkeys.h"
#include "x11player.h"
#include "x11recorder.h"
#endif

class QLabel;
class QToolButton;
class QAction;

namespace ow {

class ActionListDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void toggleRecording();
    void togglePlayback();
    void togglePlayPause();
    void openMacro();
    void saveMacro();
    void showActionList();
    void updateStatus();
    void setAlwaysOnTop(bool on);
    void about();

private:
    void buildUi();
    void buildMenu();
    void applyHotkeys();
    void stopPlaybackInternal();
    void stopRecordingInternal();
    void warnAboutWayland();
    QToolButton *makeButton(const QString &iconName, const QString &text,
                            const char *slot);

    MacroDoc doc_;
    QSettings settings_;
    QTimer statusTimer_;

    QToolButton *recButton_ = nullptr;
    QToolButton *playButton_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    ActionListDialog *actionList_ = nullptr;

    double speed_ = 1.0;
    int loops_ = 1;
    bool infinite_ = false;
    QString recordHotkey_ = QStringLiteral("F8");
    QString playHotkey_ = QStringLiteral("F9");
    bool suppressWaylandWarning_ = false;

#ifdef OW_HAVE_X11
    X11Recorder recorder_;
    X11Player player_;
    X11Hotkeys hotkeys_;
    bool recording_ = false;
    QMutex recordMutex_;
    qint64 lastMoveMs_ = 0;
#endif

    QAction *alwaysOnTopAction_ = nullptr;
    int lastState_ = -1;
};

} // namespace ow
