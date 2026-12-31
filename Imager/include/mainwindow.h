// OpenWare Imager — main application window.
// SPDX-License-Identifier: MIT
#pragma once

#include "imager.h"

#include <QMainWindow>

class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QThread;

namespace ow {

class WriteWorker;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    // Auto-start mode used when relaunched with administrator rights.
    explicit MainWindow(const QString &autoSource, const QString &autoDevice,
                        bool autoVerify, QWidget *parent = nullptr);
    ~MainWindow() override;

    // Fills the window with representative demo data (used for --screenshot).
    void populateForScreenshot();

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void chooseSource();
    void refreshDevices();
    void startWrite();
    void onProgress(qint64 bytesDone, qint64 bytesTotal, int phase);
    void onFinished(bool ok, const QString &error, const ow::WriteResult &result);
    void relaunchAsRoot();

private:
    void buildUi();
    void setBusy(bool busy);
    void updateControls();
    void startWriteInternal();
    QString selectedDeviceNode() const;

    QString sourcePath_;
    QString autoDevice_; // non-empty: elevated relaunch, device fixed
    bool autoVerify_ = false;
    bool busy_ = false;

    QLabel *sourceLabel_ = nullptr;
    QPushButton *sourceButton_ = nullptr;
    QComboBox *deviceCombo_ = nullptr;
    QPushButton *refreshButton_ = nullptr;
    QLabel *deviceWarning_ = nullptr;
    QCheckBox *verifyCheck_ = nullptr;
    QCheckBox *confirmCheck_ = nullptr;
    QPushButton *writeButton_ = nullptr;
    QPushButton *cancelButton_ = nullptr;
    QProgressBar *progress_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QLabel *hashLabel_ = nullptr;

    WriteWorker *worker_ = nullptr;
    QThread *thread_ = nullptr;
    bool closingPending_ = false;
};

} // namespace ow
