// OpenWare Squash — main application window implementation.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include "archiveworker.h"

#include <QComboBox>
#include <QCloseEvent>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QStatusBar>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QTabWidget>
#include <QVBoxLayout>

#include <QDir>

namespace ow {

namespace {
struct MetaTypeRegistration {
    MetaTypeRegistration()
    {
        qRegisterMetaType<ow::ProgressInfo>("ow::ProgressInfo");
        qRegisterMetaType<QList<ow::ArchiveEntryInfo>>("QList<ow::ArchiveEntryInfo>");
    }
};
const MetaTypeRegistration registration;

QString humanSize(qint64 bytes)
{
    if (bytes < 0)
        return QStringLiteral("?");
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

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("OpenWare Squash"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/com.openware.Squash.svg")));
    resize(860, 600);
    setAcceptDrops(true);
    buildUi();
    updateOutputName();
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
    tabs_ = new QTabWidget(this);
    tabs_->addTab(buildCreateTab(), tr("Create"));
    tabs_->addTab(buildExtractTab(), tr("Extract"));
    setCentralWidget(tabs_);

    progress_ = new QProgressBar(this);
    progress_->setVisible(false);
    progress_->setMaximumWidth(280);
    statusBar()->addPermanentWidget(progress_);
    cancelButton_ = new QPushButton(tr("Cancel"), this);
    cancelButton_->setEnabled(false);
    statusBar()->addPermanentWidget(cancelButton_);
    statusLabel_ = new QLabel(tr("Drop files here to compress"), this);
    statusBar()->addWidget(statusLabel_);

    connect(cancelButton_, &QPushButton::clicked, this, [this]() {
        if (worker_)
            worker_->requestCancel();
    });
}

QWidget *MainWindow::buildCreateTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QHBoxLayout(page);

    inputList_ = new QListWidget(page);
    inputList_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    inputList_->setAlternatingRowColors(true);
    layout->addWidget(inputList_, 1);

    auto *right = new QVBoxLayout();
    auto *row = new QHBoxLayout();
    auto *addBtn = new QPushButton(tr("Add Files/Folders…"), page);
    auto *removeBtn = new QPushButton(tr("Remove"), page);
    auto *clearBtn = new QPushButton(tr("Clear"), page);
    row->addWidget(addBtn);
    row->addWidget(removeBtn);
    row->addWidget(clearBtn);
    row->addStretch();
    right->addLayout(row);

    auto *fmtRow = new QHBoxLayout();
    fmtRow->addWidget(new QLabel(tr("Format:"), page));
    formatCombo_ = new QComboBox(page);
    int selectable = 0;
    for (const SquashFormat &f : formats()) {
        if (!f.canCreate)
            continue;
        formatCombo_->addItem(f.name, f.id);
        ++selectable;
    }
    formatCombo_->setCurrentIndex(1); // tar.gz default
    fmtRow->addWidget(formatCombo_, 1);
    fmtRow->addWidget(new QLabel(tr("Level:"), page));
    levelSpin_ = new QSpinBox(page);
    levelSpin_->setRange(1, 9);
    levelSpin_->setValue(6);
    levelSpin_->setToolTip(tr("Compression level 1 (fastest) to 9 (smallest). Ignored by plain tar and zip."));
    fmtRow->addWidget(levelSpin_);
    right->addLayout(fmtRow);

    auto *outRow = new QHBoxLayout();
    outputLabel_ = new QLineEdit(page);
    outputLabel_->setReadOnly(true);
    auto *outBtn = new QPushButton(tr("Save As…"), page);
    outRow->addWidget(outputLabel_, 1);
    outRow->addWidget(outBtn);
    right->addLayout(outRow);

    createButton_ = new QPushButton(tr("Create Archive"), page);
    createButton_->setMinimumHeight(34);
    right->addWidget(createButton_);
    right->addStretch();

    layout->addLayout(right, 2);
    connect(addBtn, &QPushButton::clicked, this, &MainWindow::addPaths);
    connect(removeBtn, &QPushButton::clicked, this, &MainWindow::removePaths);
    connect(clearBtn, &QPushButton::clicked, this, &MainWindow::clearPaths);
    connect(outBtn, &QPushButton::clicked, this, &MainWindow::chooseOutput);
    connect(formatCombo_, &QComboBox::currentIndexChanged, this, &MainWindow::updateOutputName);
    connect(createButton_, &QPushButton::clicked, this, &MainWindow::startCreate);
    return page;
}

QWidget *MainWindow::buildExtractTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *arcRow = new QHBoxLayout();
    arcRow->addWidget(new QLabel(tr("Archive:"), page));
    archiveLabel_ = new QLabel(tr("<not selected>"), page);
    archiveLabel_->setWordWrap(true);
    auto *arcBtn = new QPushButton(tr("Choose…"), page);
    arcRow->addWidget(archiveLabel_, 1);
    arcRow->addWidget(arcBtn);
    layout->addLayout(arcRow);

    entryTable_ = new QTableWidget(0, 3, page);
    entryTable_->setHorizontalHeaderLabels({ tr("Name"), tr("Size"), tr("Modified") });
    entryTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    entryTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    entryTable_->setAlternatingRowColors(true);
    layout->addWidget(entryTable_, 1);

    auto *destRow = new QHBoxLayout();
    destRow->addWidget(new QLabel(tr("Extract to:"), page));
    destLabel_ = new QLabel(tr("<same folder as archive>"), page);
    destLabel_->setWordWrap(true);
    auto *destBtn = new QPushButton(tr("Choose…"), page);
    destRow->addWidget(destLabel_, 1);
    destRow->addWidget(destBtn);
    layout->addLayout(destRow);

    auto *actionRow = new QHBoxLayout();
    listButton_ = new QPushButton(tr("List Contents"), page);
    extractButton_ = new QPushButton(tr("Extract"), page);
    extractButton_->setMinimumHeight(34);
    actionRow->addWidget(listButton_);
    actionRow->addWidget(extractButton_);
    actionRow->addStretch();
    layout->addLayout(actionRow);

    connect(arcBtn, &QPushButton::clicked, this, &MainWindow::chooseArchive);
    connect(destBtn, &QPushButton::clicked, this, &MainWindow::chooseDest);
    connect(listButton_, &QPushButton::clicked, this, &MainWindow::startList);
    connect(extractButton_, &QPushButton::clicked, this, &MainWindow::startExtract);
    return page;
}

void MainWindow::addPaths()
{
    // Files first…
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Add Files"));
    for (const QString &f : files)
        if (inputList_->findItems(f, Qt::MatchExactly).isEmpty())
            inputList_->addItem(f);
    // …then folders.
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Add Folder"));
    if (!dir.isEmpty() && inputList_->findItems(dir, Qt::MatchExactly).isEmpty())
        inputList_->addItem(dir);
}

void MainWindow::removePaths()
{
    qDeleteAll(inputList_->selectedItems());
}

void MainWindow::clearPaths()
{
    inputList_->clear();
}

void MainWindow::chooseOutput()
{
    const QString id = formatCombo_->currentData().toString();
    const SquashFormat *fmt = formatById(id);
    QString filter;
    if (fmt)
        filter = QStringLiteral("%1 archive (*%2)").arg(fmt->name, fmt->extension);
    QString path = QFileDialog::getSaveFileName(this, tr("Save Archive"),
                                                outputLabel_->text(), filter);
    if (path.isEmpty())
        return;
    if (fmt && !path.endsWith(fmt->extension, Qt::CaseInsensitive))
        path += fmt->extension;
    outputPath_ = path;
    outputLabel_->setText(path);
}

void MainWindow::updateOutputName()
{
    if (outputPath_.isEmpty())
        return;
    // Re-append the newly selected extension to the previous base name.
    const QString id = formatCombo_->currentData().toString();
    const SquashFormat *fmt = formatById(id);
    if (!fmt)
        return;
    QFileInfo info(outputPath_);
    QString base = info.completeBaseName();
    // Strip old compound extensions like ".tar.gz".
    for (const SquashFormat &f : formats()) {
        if (base.endsWith(f.extension, Qt::CaseInsensitive)) {
            base.chop(f.extension.length());
            break;
        }
    }
    outputPath_ = info.absolutePath() + QLatin1Char('/') + base + fmt->extension;
    outputLabel_->setText(outputPath_);
}

void MainWindow::startCreate()
{
    if (busy_)
        return;
    QStringList paths;
    for (int i = 0; i < inputList_->count(); ++i)
        paths.append(inputList_->item(i)->text());
    if (paths.isEmpty()) {
        QMessageBox::information(this, tr("OpenWare Squash"),
                                 tr("Add at least one file or folder."));
        return;
    }
    if (outputPath_.isEmpty()) {
        chooseOutput();
        if (outputPath_.isEmpty())
            return;
    }
    QFileInfo outInfo(outputPath_);
    if (outInfo.exists()) {
        if (QMessageBox::question(this, tr("Overwrite?"),
                                  tr("%1 already exists. Overwrite?").arg(outputPath_))
            != QMessageBox::Yes)
            return;
    }

    CreateOptions options;
    options.paths = paths;
    options.outputPath = outputPath_;
    options.formatId = formatCombo_->currentData().toString();
    options.level = levelSpin_->value();

    setBusy(true);
    statusLabel_->setText(tr("Creating %1…").arg(QFileInfo(outputPath_).fileName()));
    startWorker(new ArchiveWorker(ArchiveWorker::Mode::Create, options, QString(), QString()));
}

void MainWindow::chooseArchive()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Choose Archive"), QDir::homePath(),
        tr("Archives (*.zip *.7z *.rar *.tar *.tar.gz *.tgz *.tar.bz2 *.tbz2 *.tar.xz *.txz "
           "*.tar.zst *.tzst *.tar.lz *.tar.lzma *.tar.lzo *.tar.br *.tar.sz *.tar.Z);;All files (*)"));
    if (path.isEmpty())
        return;
    archivePath_ = path;
    archiveLabel_->setText(path);
    entryTable_->setRowCount(0);
}

void MainWindow::chooseDest()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose Destination Folder"));
    if (dir.isEmpty())
        return;
    destDir_ = dir;
    destLabel_->setText(dir);
}

void MainWindow::startList()
{
    if (busy_ || archivePath_.isEmpty())
        return;
    setBusy(true);
    statusLabel_->setText(tr("Listing %1…").arg(QFileInfo(archivePath_).fileName()));
    startWorker(new ArchiveWorker(ArchiveWorker::Mode::List, CreateOptions(), archivePath_, QString()));
}

void MainWindow::startExtract()
{
    if (busy_ || archivePath_.isEmpty())
        return;
    QString dest = destDir_;
    if (dest.isEmpty()) {
        dest = QFileInfo(archivePath_).absolutePath() + QLatin1Char('/')
               + QFileInfo(archivePath_).completeBaseName();
        destLabel_->setText(dest + tr("  (default)"));
    }
    QDir().mkpath(dest);
    setBusy(true);
    statusLabel_->setText(tr("Extracting to %1…").arg(dest));
    startWorker(new ArchiveWorker(ArchiveWorker::Mode::Extract, CreateOptions(), archivePath_, dest));
}

void MainWindow::startWorker(ArchiveWorker *worker)
{
    worker_ = worker;
    auto *thread = new QThread(this);
    thread_ = thread;
    worker->moveToThread(thread);
    connect(thread, &QThread::started, worker, &ArchiveWorker::run);
    connect(worker, &ArchiveWorker::progress, this, &MainWindow::onProgress, Qt::QueuedConnection);
    connect(worker, &ArchiveWorker::listingReady, this, &MainWindow::onListingReady, Qt::QueuedConnection);
    connect(worker, &ArchiveWorker::finished, this, &MainWindow::onFinished, Qt::QueuedConnection);
    connect(worker, &ArchiveWorker::finished, thread, &QThread::quit, Qt::DirectConnection);
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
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

void MainWindow::onProgress(const ProgressInfo &info)
{
    if (info.bytesTotal > 0) {
        progress_->setRange(0, 100);
        const qint64 pct = info.bytesDone * 100 / info.bytesTotal;
        progress_->setValue(int(qBound<qint64>(qint64(0), pct, qint64(100))));
    } else {
        progress_->setRange(0, 0);
    }
    statusLabel_->setText(info.currentPath);
}

void MainWindow::onListingReady(const QList<ArchiveEntryInfo> &entries)
{
    entryTable_->setRowCount(entries.size());
    qint64 total = 0;
    for (int i = 0; i < entries.size(); ++i) {
        const ArchiveEntryInfo &e = entries.at(i);
        auto *name = new QTableWidgetItem(e.path);
        if (e.isDir) {
            name->setText(e.path + QLatin1Char('/'));
            name->setIcon(style()->standardIcon(QStyle::SP_DirIcon));
        } else {
            name->setIcon(style()->standardIcon(QStyle::SP_FileIcon));
        }
        entryTable_->setItem(i, 0, name);
        entryTable_->setItem(i, 1, new QTableWidgetItem(e.isDir ? QString() : humanSize(qint64(e.size))));
        entryTable_->setItem(i, 2, new QTableWidgetItem(
            e.mtime.isValid() ? e.mtime.toString(QStringLiteral("yyyy-MM-dd hh:mm")) : QString()));
        if (!e.isDir)
            total += qint64(e.size);
    }
    statusLabel_->setText(tr("%1 entries, %2 uncompressed")
                              .arg(entries.size()).arg(humanSize(total)));
}

void MainWindow::onFinished(bool ok, const QString &error)
{
    worker_ = nullptr;
    setBusy(false);
    if (error == QLatin1String("cancelled")) {
        statusLabel_->setText(tr("Cancelled"));
        return;
    }
    if (!ok) {
        statusLabel_->setText(tr("Failed"));
        QMessageBox::critical(this, tr("OpenWare Squash"), error);
        return;
    }
    statusLabel_->setText(tr("Done"));
}

void MainWindow::setBusy(bool busy)
{
    busy_ = busy;
    progress_->setVisible(busy);
    progress_->setRange(0, 0);
    cancelButton_->setEnabled(busy);
    createButton_->setEnabled(!busy);
    listButton_->setEnabled(!busy);
    extractButton_->setEnabled(!busy);
}

void MainWindow::populateForScreenshot()
{
    const QStringList demoInputs = {
        QStringLiteral("/home/user/Projects/openware/Squash"),
        QStringLiteral("/home/user/Projects/openware/README.md"),
        QStringLiteral("/home/user/Projects/openware/LICENSE"),
    };
    for (const QString &p : demoInputs)
        inputList_->addItem(p);
    outputPath_ = QStringLiteral("/home/user/Backups/openware-squash-src.tar.zst");
    outputLabel_->setText(outputPath_);
    formatCombo_->setCurrentIndex(4); // tar + zstd

    // Show the Extract tab with a listing.
    tabs_->setCurrentIndex(1);
    archivePath_ = QStringLiteral("/home/user/Downloads/openware-suite-1.2.tar.gz");
    archiveLabel_->setText(archivePath_);
    destLabel_->setText(QStringLiteral("/home/user/Downloads/openware-suite-1.2"));
    const QVector<QPair<QString, QPair<qint64, QString>>> demoEntries = {
        { QStringLiteral("openware/"), { 0, QStringLiteral("2026-12-15 09:12") } },
        { QStringLiteral("openware/Macro/"), { 0, QStringLiteral("2026-12-15 09:12") } },
        { QStringLiteral("openware/Macro/src/mainwindow.cpp"), { 48213, QStringLiteral("2026-12-15 09:12") } },
        { QStringLiteral("openware/Macro/include/macrodoc.h"), { 3157, QStringLiteral("2026-12-14 18:44") } },
        { QStringLiteral("openware/DirectStats/src/treemap.cpp"), { 21564, QStringLiteral("2026-12-15 09:13") } },
        { QStringLiteral("openware/README.md"), { 12980, QStringLiteral("2026-12-15 09:15") } },
        { QStringLiteral("openware/LICENSE"), { 1071, QStringLiteral("2026-12-01 20:02") } },
    };
    entryTable_->setRowCount(demoEntries.size());
    for (int i = 0; i < demoEntries.size(); ++i) {
        entryTable_->setItem(i, 0, new QTableWidgetItem(demoEntries.at(i).first));
        entryTable_->setItem(i, 1, new QTableWidgetItem(
            demoEntries.at(i).second.first > 0
                ? humanSize(demoEntries.at(i).second.first) : QString()));
        entryTable_->setItem(i, 2, new QTableWidgetItem(demoEntries.at(i).second.second));
    }
    statusLabel_->setText(tr("7 entries, 85.0 KiB uncompressed"));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (busy_ && thread_ && thread_->isRunning()) {
        closingPending_ = true;
        worker_->requestCancel();
        statusLabel_->setText(tr("Stopping…"));
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    for (const QUrl &url : event->mimeData()->urls()) {
        const QString path = url.toLocalFile();
        if (!QFileInfo(path).exists())
            continue;
        if (QFileInfo(path).isFile()
            && (path.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)
                || path.endsWith(QStringLiteral(".7z"), Qt::CaseInsensitive)
                || path.endsWith(QStringLiteral(".rar"), Qt::CaseInsensitive)
                || path.contains(QStringLiteral(".tar."), Qt::CaseInsensitive))) {
            // An archive dropped: switch to Extract.
            archivePath_ = path;
            archiveLabel_->setText(path);
            tabs_->setCurrentIndex(1);
        } else if (inputList_->findItems(path, Qt::MatchExactly).isEmpty()) {
            inputList_->addItem(path);
        }
    }
}

} // namespace ow
