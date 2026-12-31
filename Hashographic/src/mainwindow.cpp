// OpenWare Hashographic — main application window implementation.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include "hashworker.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QStatusBar>
#include <QColor>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <QDir>

namespace ow {

namespace {
// Registers the hash map meta-type for queued cross-thread signals.
struct MetaTypeRegistration {
    MetaTypeRegistration()
    {
        qRegisterMetaType<QHash<ow::HashAlgo, QString>>("QHash<ow::HashAlgo,QString>");
    }
};
const MetaTypeRegistration registration;
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("OpenWare Hashographic"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/com.openware.Hashographic.svg")));
    resize(1000, 640);
    setAcceptDrops(true);
    buildUi();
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
    auto *layout = new QHBoxLayout(central);

    // Left: input files.
    auto *left = new QVBoxLayout();
    files_ = new QListWidget(central);
    files_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    files_->setAlternatingRowColors(true);
    left->addWidget(files_, 1);
    auto *leftButtons = new QHBoxLayout();
    auto *addFilesBtn = new QPushButton(tr("Add Files…"), central);
    auto *addFolderBtn = new QPushButton(tr("Add Folder…"), central);
    auto *removeBtn = new QPushButton(tr("Remove"), central);
    auto *clearBtn = new QPushButton(tr("Clear"), central);
    leftButtons->addWidget(addFilesBtn);
    leftButtons->addWidget(addFolderBtn);
    leftButtons->addWidget(removeBtn);
    leftButtons->addWidget(clearBtn);
    leftButtons->addStretch();
    left->addLayout(leftButtons);

    // Algorithm checkboxes.
    auto *algoBox = new QWidget(central);
    auto *algoLayout = new QHBoxLayout(algoBox);
    algoLayout->setContentsMargins(0, 0, 0, 0);
    algoLayout->addWidget(new QLabel(tr("Algorithms:"), central));
    const QList<HashAlgo> defaults = { HashAlgo::Sha256, HashAlgo::Sha512, HashAlgo::Blake3 };
    for (const AlgoInfo &info : allAlgorithms()) {
        auto *check = new QCheckBox(QString::fromLatin1(info.name), algoBox);
        const bool available = FileHasher::isAvailable(info.algo);
        check->setChecked(available && defaults.contains(info.algo));
        check->setEnabled(available);
        if (!available)
            check->setToolTip(tr("%1 is not available in this build.").arg(QString::fromLatin1(info.name)));
        algoLayout->addWidget(check);
        algoChecks_.append(check);
    }
    algoLayout->addStretch();
    left->addWidget(algoBox);
    layout->addLayout(left, 2);

    // Right: results + actions.
    auto *right = new QVBoxLayout();
    hashButton_ = new QPushButton(tr("Hash Files"), central);
    hashButton_->setMinimumHeight(34);
    cancelButton_ = new QPushButton(tr("Cancel"), central);
    cancelButton_->setEnabled(false);
    auto *actionRow = new QHBoxLayout();
    actionRow->addWidget(hashButton_);
    actionRow->addWidget(cancelButton_);
    actionRow->addStretch();
    right->addLayout(actionRow);

    auto *compareBtn = new QPushButton(tr("Compare Two Files…"), central);
    auto *verifyBtn = new QPushButton(tr("Verify Checksums…"), central);
    auto *copyBtn = new QPushButton(tr("Copy Selected Hash"), central);
    auto *toolRow = new QHBoxLayout();
    toolRow->addWidget(compareBtn);
    toolRow->addWidget(verifyBtn);
    toolRow->addWidget(copyBtn);
    toolRow->addStretch();
    right->addLayout(toolRow);

    results_ = new QTableWidget(central);
    results_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    results_->setAlternatingRowColors(true);
    results_->setWordWrap(false);
    right->addWidget(results_, 1);

    verifyLabel_ = new QLabel(central);
    verifyLabel_->setWordWrap(true);
    right->addWidget(verifyLabel_);

    layout->addLayout(right, 3);
    setCentralWidget(central);

    progress_ = new QProgressBar(this);
    progress_->setRange(0, 0);
    progress_->setVisible(false);
    progress_->setMaximumWidth(220);
    statusBar()->addPermanentWidget(progress_);
    statusLabel_ = new QLabel(tr("Drop files or folders here"), this);
    statusBar()->addWidget(statusLabel_);

    connect(addFilesBtn, &QPushButton::clicked, this, &MainWindow::addFiles);
    connect(addFolderBtn, &QPushButton::clicked, this, &MainWindow::addFolder);
    connect(removeBtn, &QPushButton::clicked, this, &MainWindow::removeSelected);
    connect(clearBtn, &QPushButton::clicked, this, &MainWindow::clearAll);
    connect(hashButton_, &QPushButton::clicked, this, &MainWindow::hashAll);
    connect(cancelButton_, &QPushButton::clicked, this, [this]() {
        if (worker_)
            worker_->requestCancel();
    });
    connect(compareBtn, &QPushButton::clicked, this, &MainWindow::compareTwoFiles);
    connect(verifyBtn, &QPushButton::clicked, this, &MainWindow::verifyChecksums);
    connect(copyBtn, &QPushButton::clicked, this, &MainWindow::copyCell);
    connect(results_, &QTableWidget::cellDoubleClicked, this, &MainWindow::copyCell);
}

void MainWindow::addFiles()
{
    const QStringList paths = QFileDialog::getOpenFileNames(
        this, tr("Add Files"), QDir::homePath());
    for (const QString &p : paths) {
        if (!files_->findItems(p, Qt::MatchExactly).isEmpty())
            continue;
        files_->addItem(p);
    }
    updateButtons();
}

void MainWindow::addFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Add Folder (hashed recursively)"), QDir::homePath());
    if (dir.isEmpty())
        return;
    QDirIterator it(dir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    int added = 0;
    while (it.hasNext()) {
        const QString p = it.next();
        if (files_->findItems(p, Qt::MatchExactly).isEmpty()) {
            files_->addItem(p);
            ++added;
        }
    }
    statusBar()->showMessage(tr("%1 files added from %2").arg(added).arg(dir), 8000);
    updateButtons();
}

void MainWindow::removeSelected()
{
    qDeleteAll(files_->selectedItems());
    updateButtons();
}

void MainWindow::clearAll()
{
    files_->clear();
    results_->setRowCount(0);
    verifyLabel_->clear();
    expectedChecksums_.clear();
    updateButtons();
}

QList<HashAlgo> MainWindow::selectedAlgos() const
{
    QList<HashAlgo> algos;
    for (int i = 0; i < algoChecks_.size(); ++i)
        if (algoChecks_.at(i)->isChecked())
            algos.append(HashAlgo(i));
    return algos;
}

void MainWindow::updateButtons()
{
    hashButton_->setEnabled(files_->count() > 0 && !hashing_);
}

void MainWindow::hashAll()
{
    if (hashing_)
        return;
    const QList<HashAlgo> algos = selectedAlgos();
    if (algos.isEmpty()) {
        QMessageBox::information(this, tr("OpenWare Hashographic"),
                                 tr("Select at least one algorithm."));
        return;
    }
    QStringList paths;
    for (int i = 0; i < files_->count(); ++i)
        paths.append(files_->item(i)->text());

    // Results table: rows = files, columns = algorithms.
    results_->clear();
    results_->setColumnCount(algos.size() + 1);
    QStringList headers;
    headers.append(tr("File"));
    for (HashAlgo a : algos)
        headers.append(algoName(a));
    results_->setHorizontalHeaderLabels(headers);
    results_->setRowCount(paths.size());
    for (int i = 0; i < paths.size(); ++i) {
        auto *item = new QTableWidgetItem(QFileInfo(paths.at(i)).fileName());
        item->setToolTip(paths.at(i));
        results_->setItem(i, 0, item);
        for (int c = 1; c <= algos.size(); ++c)
            results_->setItem(i, c, new QTableWidgetItem(QStringLiteral("…")));
    }
    results_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);

    // Start worker.
    hashing_ = true;
    currentAlgos_ = algos;
    cancel_.store(false);
    progress_->setVisible(true);
    hashButton_->setEnabled(false);
    cancelButton_->setEnabled(true);
    verifyLabel_->clear();

    auto *thread = new QThread(this);
    thread_ = thread;
    worker_ = new HashWorker(paths, algos);
    worker_->moveToThread(thread);
    connect(thread, &QThread::started, worker_, &HashWorker::run);
    connect(worker_, &HashWorker::fileDone, this, &MainWindow::onFileDone, Qt::QueuedConnection);
    connect(worker_, &HashWorker::progress, this, &MainWindow::onProgress, Qt::QueuedConnection);
    connect(worker_, &HashWorker::allDone, this, &MainWindow::onAllDone, Qt::QueuedConnection);
    connect(worker_, &HashWorker::allDone, thread, &QThread::quit, Qt::DirectConnection);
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

void MainWindow::onProgress(const QString &path, qint64)
{
    statusLabel_->setText(tr("Hashing %1…").arg(QFileInfo(path).fileName()));
}

void MainWindow::onFileDone(const QString &path, const QHash<HashAlgo, QString> &hashes)
{
    // Find the row for this file (last matching wins: duplicates hashed once each).
    int row = -1;
    for (int i = 0; i < results_->rowCount(); ++i) {
        auto *item = results_->item(i, 0);
        if (item && item->toolTip() == path)
            row = i;
    }
    if (row < 0)
        return;
    for (int c = 1; c < results_->columnCount() && c - 1 < currentAlgos_.size(); ++c) {
        const HashAlgo algo = currentAlgos_.at(c - 1);
        if (!hashes.contains(algo))
            continue;
        results_->setItem(row, c, new QTableWidgetItem(hashes.value(algo)));

        // Verification highlight.
        for (const QString &expected : expectedChecksums_) {
            if (FileHasher::checksumsMatch(expected, hashes.value(algo))) {
                results_->item(row, c)->setBackground(QColor(0x2e7d32));
                results_->item(row, c)->setForeground(QColor(Qt::white));
                verifyLabel_->setText(tr("✓ %1 matches a provided checksum (%2).")
                                          .arg(QFileInfo(path).fileName(), algoName(algo)));
            }
        }
    }
}

void MainWindow::onAllDone(bool ok, const QString &error)
{
    hashing_ = false;
    worker_ = nullptr;
    progress_->setVisible(false);
    cancelButton_->setEnabled(false);
    updateButtons();
    if (error == QLatin1String("cancelled")) {
        statusLabel_->setText(tr("Cancelled"));
        return;
    }
    if (!ok) {
        statusLabel_->setText(tr("Failed"));
        QMessageBox::critical(this, tr("Hashing Failed"), error);
        return;
    }
    statusLabel_->setText(tr("Done: %1 files hashed").arg(results_->rowCount()));
}

void MainWindow::compareTwoFiles()
{
    const QString a = QFileDialog::getOpenFileName(this, tr("Choose First File"));
    if (a.isEmpty())
        return;
    const QString b = QFileDialog::getOpenFileName(this, tr("Choose Second File"));
    if (b.isEmpty())
        return;

    QString error;
    QHash<HashAlgo, QString> ha, hb;
    QList<HashAlgo> algos = { HashAlgo::Sha256, HashAlgo::Sha512 };
    if (FileHasher::isAvailable(HashAlgo::Blake3))
        algos.append(HashAlgo::Blake3);
    const bool okA = FileHasher::hashFile(a, algos, &ha, {}, nullptr, &error);
    if (!okA) {
        QMessageBox::critical(this, tr("OpenWare Hashographic"), error);
        return;
    }
    const bool okB = FileHasher::hashFile(b, algos, &hb, {}, nullptr, &error);
    if (!okB) {
        QMessageBox::critical(this, tr("OpenWare Hashographic"), error);
        return;
    }

    QString details;
    bool identical = true;
    for (HashAlgo algo : algos) {
        if (!ha.contains(algo) || !hb.contains(algo))
            continue;
        const bool same = ha.value(algo) == hb.value(algo);
        identical &= same;
        details += QStringLiteral("%1: %2\n")
                       .arg(algoName(algo), same
                                                 ? tr("identical")
                                                 : tr("DIFFERENT (%1 vs %2)")
                                                       .arg(ha.value(algo).left(16) + QStringLiteral("…"),
                                                            hb.value(algo).left(16) + QStringLiteral("…")));
    }
    QMessageBox::information(this, tr("Compare Files"),
        identical ? tr("The files are identical.\n\n%1").arg(details)
                  : tr("The files are DIFFERENT.\n\n%1").arg(details));
}

void MainWindow::verifyChecksums()
{
    if (hashing_) {
        QMessageBox::information(this, tr("Verify Checksums"),
                                 tr("Wait for the current hash run to finish or cancel it first."));
        return;
    }
    bool ok = false;
    const QString text = QInputDialog::getMultiLineText(
        this, tr("Verify Checksums"),
        tr("Paste expected checksum(s), one per line, or a checksum file's\n"
           "content (e.g. the output of sha256sum -c or a .md5/.sha256 file):"),
        QString(), &ok);
    if (!ok)
        return;
    expectedChecksums_.clear();
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QString normalized = FileHasher::normalizeChecksum(line);
        if (!normalized.isEmpty())
            expectedChecksums_.append(normalized);
    }
    if (expectedChecksums_.isEmpty()) {
        QMessageBox::information(this, tr("Verify Checksums"),
                                 tr("No valid checksum found in the provided text."));
        return;
    }
    verifyLabel_->setText(tr("%1 checksum(s) loaded — hashing now highlights matching files.")
                              .arg(expectedChecksums_.size()));
    // Re-hash with the loaded expectations.
    hashAll();
}

void MainWindow::copyCell()
{
    auto *item = results_->currentItem();
    if (!item || item->column() == 0)
        return;
    QGuiApplication::clipboard()->setText(item->text());
    statusBar()->showMessage(tr("Hash copied"), 3000);
}

void MainWindow::populateForScreenshot()
{
    const QStringList demoFiles = {
        QStringLiteral("/home/user/Downloads/ubuntu-24.04.3-desktop-amd64.iso"),
        QStringLiteral("/home/user/Projects/openware-release.tar.zst"),
        QStringLiteral("/home/user/Music/archive.flac"),
    };
    for (const QString &f : demoFiles)
        files_->addItem(f);

    results_->setColumnCount(4);
    results_->setHorizontalHeaderLabels(
        { tr("File"), tr("MD5"), tr("SHA-256"), tr("BLAKE3") });
    results_->setRowCount(2);
    const QVector<QStringList> rows = {
        { QStringLiteral("ubuntu-24.04.3-desktop-amd64.iso"),
          QStringLiteral("8f2a4c91e7b3d50a6c1f09e2ab34cd78"),
          QStringLiteral("45b4b24f5f5a1b03d6e292d3a27f1e0dc40a54e2f3f4813ba7bda3b1c04a2f17"),
          QStringLiteral("c1a9d68f3e2b40719fae05d28b3c67f41902abde5f6037c8d914b2a6e08f3457") },
        { QStringLiteral("openware-release.tar.zst"),
          QStringLiteral("5b6cd019a3f2e8471d02c4b9a65e7f30"),
          QStringLiteral("9f3a6c1e8d05b274fa39e6c2b81d4057e3c6a91b8f24d0e5b7c3a619f2e8d40b"),
          QStringLiteral("7b20e4f6c8a1d3590fa2b6c7e41d08f39a5b2c6d1e8f04a7b3c9d2e5f6081a34") },
    };
    for (int r = 0; r < rows.size(); ++r)
        for (int c = 0; c < rows.at(r).size(); ++c)
            results_->setItem(r, c, new QTableWidgetItem(rows.at(r).at(c)));
    results_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);

    statusLabel_->setText(tr("Done: 2 files hashed"));
    verifyLabel_->setText(tr("✓ ubuntu-24.04.3-desktop-amd64.iso matches a provided checksum (SHA-256)."));
    results_->item(0, 2)->setBackground(QColor(0x2e7d32));
    results_->item(0, 2)->setForeground(QColor(Qt::white));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (hashing_ && thread_ && thread_->isRunning()) {
        closingPending_ = true;
        worker_->requestCancel();
        statusLabel_->setText(tr("Stopping…"));
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
}

// Drag & drop.
void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    int added = 0;
    for (const QUrl &url : event->mimeData()->urls()) {
        const QString path = url.toLocalFile();
        QFileInfo info(path);
        if (info.isFile()) {
            if (files_->findItems(path, Qt::MatchExactly).isEmpty()) {
                files_->addItem(path);
                ++added;
            }
        } else if (info.isDir()) {
            QDirIterator it(path, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString p = it.next();
                if (files_->findItems(p, Qt::MatchExactly).isEmpty()) {
                    files_->addItem(p);
                    ++added;
                }
            }
        }
    }
    updateButtons();
    statusBar()->showMessage(tr("%1 files added").arg(added), 5000);
}

} // namespace ow
