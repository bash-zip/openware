// OpenWare Imager — main application window implementation.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include "writeworker.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QCoreApplication>
#include <QProcess>
#include <QProgressBar>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QPushButton>
#include <QVBoxLayout>

#include <QDir>

namespace ow {

namespace {
struct MetaTypeRegistration {
    MetaTypeRegistration()
    {
        qRegisterMetaType<ow::WriteResult>("ow::WriteResult");
    }
};
const MetaTypeRegistration registration;

QString humanSize(qint64 bytes)
{
    if (bytes < 0)
        return QStringLiteral("unknown size");
    const qreal kb = 1024.0;
    if (bytes < kb)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < kb * kb)
        return QStringLiteral("%1 KiB").arg(bytes / kb, 0, 'f', 1);
    if (bytes < kb * kb * kb)
        return QStringLiteral("%1 MiB").arg(bytes / (kb * kb), 0, 'f', 1);
    return QStringLiteral("%1 GiB").arg(bytes / (kb * kb * kb), 0, 'f', 2);
}
} // namespace

MainWindow::MainWindow(const QString &autoSource, const QString &autoDevice,
                       bool autoVerify, QWidget *parent)
    : QMainWindow(parent), sourcePath_(autoSource), autoDevice_(autoDevice), autoVerify_(autoVerify)
{
    setWindowTitle(tr("OpenWare Imager"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/com.openware.Imager.svg")));
    resize(680, 480);
    buildUi();
    refreshDevices();
    updateControls();
    if (!sourcePath_.isEmpty() && !autoDevice_.isEmpty()) {
        // Elevated relaunch: start immediately.
        writeButton_->setEnabled(true);
        startWriteInternal();
    }
}

MainWindow::~MainWindow()
{
    if (thread_ && thread_->isRunning()) {
        if (worker_)
            worker_->requestCancel();
        thread_->quit();
        thread_->wait();
    }
}

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);

    // 1. Source image.
    layout->addWidget(new QLabel(tr("1. Choose the image file"), central));
    auto *srcRow = new QHBoxLayout();
    sourceButton_ = new QPushButton(tr("Choose Image…"), central);
    sourceLabel_ = new QLabel(tr("<no image selected>"), central);
    sourceLabel_->setWordWrap(true);
    srcRow->addWidget(sourceButton_);
    srcRow->addWidget(sourceLabel_, 1);
    layout->addLayout(srcRow);

    // 2. Target device.
    layout->addWidget(new QLabel(tr("2. Choose the target device"), central));
    auto *devRow = new QHBoxLayout();
    deviceCombo_ = new QComboBox(central);
    deviceCombo_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    refreshButton_ = new QPushButton(tr("Refresh"), central);
    devRow->addWidget(deviceCombo_, 1);
    devRow->addWidget(refreshButton_);
    layout->addLayout(devRow);
    deviceWarning_ = new QLabel(central);
    deviceWarning_->setWordWrap(true);
    layout->addWidget(deviceWarning_);

    // 3. Safety + write.
    layout->addWidget(new QLabel(tr("3. Write"), central));
    verifyCheck_ = new QCheckBox(tr("Verify after write (recommended; reads the device back and compares hashes)"), central);
    verifyCheck_->setChecked(true);
    layout->addWidget(verifyCheck_);
    confirmCheck_ = new QCheckBox(tr("I understand ALL existing data on the target device will be destroyed"), central);
    layout->addWidget(confirmCheck_);
    auto *writeRow = new QHBoxLayout();
    writeButton_ = new QPushButton(tr("Write Image"), central);
    writeButton_->setMinimumHeight(36);
    cancelButton_ = new QPushButton(tr("Cancel"), central);
    cancelButton_->setEnabled(false);
    writeRow->addWidget(writeButton_);
    writeRow->addWidget(cancelButton_);
    writeRow->addStretch();
    layout->addLayout(writeRow);

    hashLabel_ = new QLabel(central);
    hashLabel_->setWordWrap(true);
    layout->addWidget(hashLabel_);
    layout->addStretch();

    setCentralWidget(central);

    progress_ = new QProgressBar(this);
    progress_->setVisible(false);
    progress_->setMaximumWidth(280);
    statusBar()->addPermanentWidget(progress_);
    statusLabel_ = new QLabel(tr("Ready"), this);
    statusBar()->addWidget(statusLabel_);

    connect(sourceButton_, &QPushButton::clicked, this, &MainWindow::chooseSource);
    connect(refreshButton_, &QPushButton::clicked, this, &MainWindow::refreshDevices);
    connect(confirmCheck_, &QCheckBox::toggled, this, &MainWindow::updateControls);
    connect(deviceCombo_, &QComboBox::currentIndexChanged, this, &MainWindow::updateControls);
    connect(writeButton_, &QPushButton::clicked, this, &MainWindow::startWrite);
    connect(cancelButton_, &QPushButton::clicked, this, [this]() {
        if (worker_)
            worker_->requestCancel();
        statusLabel_->setText(tr("Cancelling…"));
    });
}

void MainWindow::chooseSource()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Choose Image File"), QDir::homePath(),
        tr("Disk images (*.img *.iso *.bin *.raw *.gz *.xz *.zst);;All files (*)"));
    if (path.isEmpty())
        return;
    sourcePath_ = path;
    const QFileInfo info(path);
    sourceLabel_->setText(QStringLiteral("%1 — %2")
                              .arg(info.fileName(),
                                   humanSize(info.size())));
    updateControls();
}

void MainWindow::refreshDevices()
{
    deviceCombo_->blockSignals(true);
    deviceCombo_->clear();
    const QList<BlockDevice> devices = enumerateDevices();
    for (const BlockDevice &dev : devices) {
        const QString label = QStringLiteral("%1 — %2 — %3%4")
                                  .arg(dev.devNode,
                                       dev.model.isEmpty() ? QStringLiteral("(no model)") : dev.model,
                                       humanSize(dev.sizeBytes),
                                       dev.removable ? QStringLiteral(" [removable]") : QString());
        deviceCombo_->addItem(label, dev.devNode);
        // Non-removable devices get a red warning colour in the dropdown.
        if (!dev.removable) {
            deviceCombo_->setItemData(deviceCombo_->count() - 1,
                                      QColor(0xb0, 0x00, 0x20), Qt::ForegroundRole);
        }
    }
    if (!autoDevice_.isEmpty()) {
        const int idx = deviceCombo_->findData(autoDevice_);
        if (idx >= 0)
            deviceCombo_->setCurrentIndex(idx);
    }
    deviceCombo_->blockSignals(false);
    updateControls();
}

QString MainWindow::selectedDeviceNode() const
{
    return autoDevice_.isEmpty() ? deviceCombo_->currentData().toString() : autoDevice_;
}

void MainWindow::updateControls()
{
    const QString devNode = selectedDeviceNode();
    if (!devNode.isEmpty()) {
        const QList<BlockDevice> devices = enumerateDevices();
        for (const BlockDevice &dev : devices) {
            if (dev.devNode == devNode) {
                deviceWarning_->setText(dev.removable
                    ? QString()
                    : tr("⚠ %1 looks like a SYSTEM disk (not removable). "
                         "Writing will destroy the operating system on it!").arg(dev.devNode));
                break;
            }
        }
    }
    if (autoDevice_.isEmpty())
        writeButton_->setEnabled(!sourcePath_.isEmpty() && !devNode.isEmpty()
                                 && confirmCheck_->isChecked() && !busy_);
    else
        writeButton_->setEnabled(!sourcePath_.isEmpty() && !devNode.isEmpty() && !busy_);
}

void MainWindow::startWrite()
{
    if (busy_)
        return;
    const QString devNode = selectedDeviceNode();
    if (sourcePath_.isEmpty() || devNode.isEmpty())
        return;

    const QMessageBox::StandardButton answer = QMessageBox::warning(
        this, tr("Destroy Device Contents?"),
        tr("ALL data on %1 will be permanently destroyed and replaced with\n%2.\n\nThis cannot be undone. Continue?")
            .arg(devNode, QFileInfo(sourcePath_).fileName()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    startWriteInternal();
}

void MainWindow::startWriteInternal()
{
    const QString devNode = selectedDeviceNode();
    if (devNode.isEmpty())
        return;

    setBusy(true);
    statusLabel_->setText(tr("Writing to %1…").arg(devNode));
    hashLabel_->clear();

    auto *thread = new QThread(this);
    thread_ = thread;
    worker_ = new WriteWorker(sourcePath_, devNode, verifyCheck_->isChecked() || autoVerify_);
    worker_->moveToThread(thread);
    connect(thread, &QThread::started, worker_, &WriteWorker::run);
    connect(worker_, &WriteWorker::progress, this, &MainWindow::onProgress, Qt::QueuedConnection);
    connect(worker_, &WriteWorker::finished, this, &MainWindow::onFinished, Qt::QueuedConnection);
    connect(worker_, &WriteWorker::finished, thread, &QThread::quit, Qt::DirectConnection);
    connect(thread, &QThread::finished, worker_, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, thread]() {
        if (thread_ == thread) {
            thread_ = nullptr;
            worker_ = nullptr;
        }
        thread->deleteLater();
        if (closingPending_) {
            closingPending_ = false;
            QTimer::singleShot(0, this, &QWidget::close);
        }
    });
    thread->start();
}

void MainWindow::onProgress(qint64 bytesDone, qint64 bytesTotal, int phase)
{
    progress_->setVisible(true);
    if (phase == 2) {
        statusLabel_->setText(tr("Verifying…"));
        progress_->setRange(0, 0);
        return;
    }
    if (bytesTotal > 0) {
        const int pct = int(qBound<qint64>(qint64(0), bytesDone * 100 / bytesTotal, qint64(100)));
        progress_->setRange(0, 100);
        progress_->setValue(pct);
        statusLabel_->setText(tr("Writing: %1 of %2 (%3%)")
                                  .arg(humanSize(bytesDone), humanSize(bytesTotal)).arg(pct));
    } else {
        progress_->setRange(0, 0);
        statusLabel_->setText(tr("Writing: %1 so far").arg(humanSize(bytesDone)));
    }
}

void MainWindow::onFinished(bool ok, const QString &error, const WriteResult &result)
{
    worker_ = nullptr;
    setBusy(false);

    if (error == QLatin1String("cancelled")) {
        statusLabel_->setText(tr("Cancelled"));
        return;
    }
    if (!ok) {
        statusLabel_->setText(tr("Failed"));
        if (error.contains(QLatin1String("administrator rights"))) {
            auto *box = new QMessageBox(QMessageBox::Critical, tr("Write Failed"), error,
                                        QMessageBox::Close, this);
            auto *elevate = box->addButton(tr("Relaunch as Administrator…"), QMessageBox::ActionRole);
            box->exec();
            if (box->clickedButton() == elevate)
                relaunchAsRoot();
        } else {
            QMessageBox::critical(this, tr("Write Failed"), error);
        }
        return;
    }

    hashLabel_->setText(tr("Image SHA-256: %1%2")
                            .arg(result.sourceSha256,
                                 result.deviceSha256.isEmpty()
                                     ? QString()
                                     : QStringLiteral("\nDevice SHA-256: %1 (verified ✓)").arg(result.deviceSha256)));
    statusLabel_->setText(tr("Done"));
    QMessageBox::information(this, tr("OpenWare Imager"),
                             result.deviceSha256.isEmpty()
                                 ? tr("Image written successfully.\n\nImage SHA-256: %1").arg(result.sourceSha256)
                                 : tr("Image written and VERIFIED.\n\nSHA-256: %1").arg(result.sourceSha256));
}

void MainWindow::relaunchAsRoot()
{
    const QString devNode = selectedDeviceNode();
    if (sourcePath_.isEmpty() || devNode.isEmpty())
        return;
    const QString appPath = QCoreApplication::applicationFilePath();
    QStringList args{ QStringLiteral("--source"), sourcePath_,
                      QStringLiteral("--device"), devNode };
    if (verifyCheck_->isChecked())
        args.append(QStringLiteral("--verify"));
    if (QProcess::startDetached(QStringLiteral("pkexec"), QStringList{ appPath } + args)) {
        statusLabel_->setText(tr("Relaunched with administrator rights."));
        qApp->quit();
    } else {
        QMessageBox::warning(this, tr("OpenWare Imager"),
                             tr("Could not launch pkexec. Run manually:\n\nsudo %1 --source %2 --device %3")
                                 .arg(appPath, sourcePath_, devNode));
    }
}

void MainWindow::setBusy(bool busy)
{
    busy_ = busy;
    progress_->setVisible(busy);
    progress_->setRange(0, 0);
    writeButton_->setEnabled(!busy);
    cancelButton_->setEnabled(busy);
    sourceButton_->setEnabled(!busy);
    deviceCombo_->setEnabled(!busy && autoDevice_.isEmpty());
    refreshButton_->setEnabled(!busy && autoDevice_.isEmpty());
    confirmCheck_->setEnabled(!busy && autoDevice_.isEmpty());
    verifyCheck_->setEnabled(!busy && autoDevice_.isEmpty());
    updateControls();
}

void MainWindow::populateForScreenshot()
{
    sourcePath_ = QStringLiteral("/home/user/Downloads/ubuntu-24.04.3-desktop-amd64.iso");
    sourceLabel_->setText(QStringLiteral("ubuntu-24.04.3-desktop-amd64.iso — 6.1 GiB"));

    // Representative device list (same shape as refreshDevices() output).
    deviceCombo_->blockSignals(true);
    deviceCombo_->clear();
    deviceCombo_->addItem(QStringLiteral("/dev/sda — Samsung SSD 870 EVO 500GB — 465.8 GiB"), QStringLiteral("/dev/sda"));
    deviceCombo_->setItemData(0, QColor(0xb0, 0x00, 0x20), Qt::ForegroundRole);
    deviceCombo_->addItem(QStringLiteral("/dev/sdb — SanDisk Ultra USB 3.0 — 57.3 GiB [removable]"), QStringLiteral("/dev/sdb"));
    deviceCombo_->setCurrentIndex(1);
    deviceCombo_->blockSignals(false);
    deviceWarning_->setText(tr("⚠ /dev/sda looks like a SYSTEM disk (not removable). "
                               "Writing will destroy the operating system on it!"));

    confirmCheck_->setChecked(true);
    statusLabel_->setText(tr("Ready"));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (busy_ && thread_ && thread_->isRunning()) {
        closingPending_ = true;
        if (worker_)
            worker_->requestCancel();
        statusLabel_->setText(tr("Cancelling…"));
        // Refuse to close instantly; the worker finishes its current chunk.
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
}

} // namespace ow
