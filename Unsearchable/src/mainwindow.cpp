// OpenWare Unsearchable — main application window implementation.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include "database.h"
#include "settingsdialog.h"

#include <QClipboard>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QFormLayout>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTreeWidget>
#include <QThread>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace ow {

namespace {
constexpr int kMaxDisplayedResults = 10000;
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    qRegisterMetaType<QVector<ow::IndexEntry>>("QVector<ow::IndexEntry>");
    setWindowTitle(tr("OpenWare Unsearchable"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/com.openware.Unsearchable.svg")));
    resize(1000, 640);

    indexPath_ = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                 + QStringLiteral("/OpenWare/Unsearchable/index.sqlite");
    QDir().mkpath(QFileInfo(indexPath_).absolutePath());

    indexer_ = new Indexer(indexPath_, this);
    connect(indexer_, &Indexer::finished, this, &MainWindow::onIndexFinished,
            Qt::QueuedConnection);
    connect(indexer_, &Indexer::progress, this, &MainWindow::onIndexProgress,
            Qt::QueuedConnection);
    connect(indexer_, &Indexer::directoryAdded, this, [this](const QString &path) {
        // Hook watches as directories are discovered (throttled below).
        QMetaObject::invokeMethod(this, [this, path]() {
            watcher_.addWatch(path);
        }, Qt::QueuedConnection);
    });

    buildUi();

    // Load persisted configuration.
    {
        QSqlDatabase db = Database::openConnection(indexPath_, QStringLiteral("main"));
        Database index(db);
        QString error;
        index.loadConfig(&roots_, &excludes_, &error);
        if (roots_.isEmpty()) {
            roots_ = QStringList{ QStandardPaths::writableLocation(QStandardPaths::HomeLocation) };
            excludes_ = QStringList{ QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) + QStringLiteral("/.cache") };
        }
        loadIndexIntoMemory();
    }
    updateStatus();

    // Typing searches immediately (debounced by ~120 ms).
    searchDebounce_.setSingleShot(true);
    searchDebounce_.setInterval(120);
    connect(&searchDebounce_, &QTimer::timeout, this, &MainWindow::runSearch);

    // Live index updates from inotify.
    connect(&watcher_, &FsWatcher::fileCreated, this, &MainWindow::onFileCreated);
    connect(&watcher_, &FsWatcher::fileDeleted, this, &MainWindow::onFileDeleted);
    connect(&watcher_, &FsWatcher::fileModified, this, &MainWindow::onFileModified);
    connect(&watcher_, &FsWatcher::fileMoved, this, &MainWindow::onFileMoved);
    connect(&watcher_, &FsWatcher::rescanNeeded, this, [this]() {
        statusBar()->showMessage(tr("Filesystem events overflowed; re-indexing to stay accurate"), 10000);
        startIndexing(false);
    });
    connect(&watcher_, &FsWatcher::watchLimitReached, this, [this]() {
        statusBar()->showMessage(tr("inotify watch limit reached; recent changes may need a manual reindex"), 15000);
    });

    // Start incremental verification of the persisted index in the background.
    startIndexing(false);
}

MainWindow::~MainWindow() = default;

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(8, 8, 8, 4);
    layout->setSpacing(6);

    searchEdit_ = new QLineEdit(central);
    searchEdit_->setPlaceholderText(
        tr("Search as you type \u2014 try \u201creport pdf\u201d, \u201cext:png\u201d, "
           "\u201cpath:Downloads size>100MB date>2026-01-01\u201d"));
    searchEdit_->setClearButtonEnabled(true);
    layout->addWidget(searchEdit_);

    results_ = new QTreeWidget(central);
    results_->setColumnCount(4);
    results_->setHeaderLabels({ tr("Name"), tr("Path"), tr("Size"), tr("Modified") });
    results_->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    results_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    results_->header()->resizeSection(0, 240);
    results_->header()->resizeSection(2, 90);
    results_->header()->resizeSection(3, 140);
    results_->setUniformRowHeights(true);
    results_->setAlternatingRowColors(true);
    results_->setRootIsDecorated(false);
    results_->setAllColumnsShowFocus(true);
    results_->setContextMenuPolicy(Qt::CustomContextMenu);
    results_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(results_, 1);

    setCentralWidget(central);

    // Toolbar buttons.
    auto *toolbar = addToolBar(QStringLiteral("main"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    auto *settingsBtn = toolbar->addAction(style()->standardIcon(QStyle::SP_FileDialogDetailedView),
                                           tr("Settings"));
    connect(settingsBtn, &QAction::triggered, this, &MainWindow::openSettings);
    reindexButton_ = toolbar->addAction(style()->standardIcon(QStyle::SP_BrowserReload),
                                        tr("Reindex"));
    connect(reindexButton_, &QAction::triggered, this, [this]() { reindex(true); });

    // Status bar.
    progress_ = new QProgressBar(this);
    progress_->setRange(0, 0);
    progress_->setVisible(false);
    progress_->setMaximumWidth(220);
    statusBar()->addPermanentWidget(progress_);
    statusLabel_ = new QLabel(this);
    statusBar()->addWidget(statusLabel_);

    connect(searchEdit_, &QLineEdit::textChanged, this, &MainWindow::searchTextChanged);
    connect(results_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it, int) {
        if (it)
            QDesktopServices::openUrl(QUrl::fromLocalFile(it->text(1)));
    });
    connect(results_, &QTreeWidget::customContextMenuRequested, this,
            &MainWindow::contextMenu);
}

void MainWindow::loadIndexIntoMemory()
{
    QSqlDatabase db = Database::openConnection(indexPath_, QStringLiteral("main"));
    Database index(db);
    QString error;
    index.loadAll(&index_, &error);
}

void MainWindow::searchTextChanged(const QString &text)
{
    Q_UNUSED(text);
    searchDebounce_.start();
}

void MainWindow::runSearch()
{
    const QString text = searchEdit_->text();
    results_->clear();
    if (text.trimmed().isEmpty()) {
        updateStatus();
        return;
    }
    QString error;
    const Query q = Query::parse(text, &error);
    if (!error.isEmpty()) {
        statusLabel_->setText(error);
        return;
    }

    searchTimer_.restart();
    // Linear scan of the in-memory index; hundreds of thousands of entries
    // complete in a few milliseconds.
    QVector<IndexEntry> hits;
    hits.reserve(1024);
    int scanned = 0;
    for (const IndexEntry &e : index_) {
        if (q.matches(e)) {
            if (hits.size() < kMaxDisplayedResults)
                hits.append(e);
            else
                break;
        }
        ++scanned;
    }

    std::stable_sort(hits.begin(), hits.end(), [&q](const IndexEntry &a, const IndexEntry &b) {
        int cmp = 0;
        switch (q.sortKey) {
        case SortKey::Path: cmp = QString::compare(a.path, b.path, Qt::CaseInsensitive); break;
        case SortKey::Name: cmp = QString::compare(a.fileName(), b.fileName(), Qt::CaseInsensitive); break;
        case SortKey::Size: cmp = a.size < b.size ? -1 : (a.size == b.size ? 0 : 1); break;
        case SortKey::Modified: cmp = a.mtime < b.mtime ? -1 : (a.mtime == b.mtime ? 0 : 1); break;
        }
        return q.sortAscending ? cmp < 0 : cmp > 0;
    });

    onSearchDone(hits, searchTimer_.elapsed());
}

void MainWindow::onSearchDone(QVector<IndexEntry> results, qint64 elapsedMs)
{
    results_->setUpdatesEnabled(false);
    results_->clear();
    for (const IndexEntry &e : results) {
        auto *item = new QTreeWidgetItem();
        item->setText(0, e.fileName());
        item->setText(1, e.path);
        item->setText(2, e.isDir ? tr("Folder") : formatSize(e.size));
        item->setText(3, formatTime(e.mtime));
        item->setData(0, Qt::UserRole, qlonglong(e.size));
        item->setData(3, Qt::UserRole, qlonglong(e.mtime));
        item->setToolTip(0, e.path);
        results_->addTopLevelItem(item);
    }
    results_->setUpdatesEnabled(true);
    statusLabel_->setText(tr("%1 results in %2 ms")
                              .arg(results.size()).arg(elapsedMs));
}

void MainWindow::startIndexing(bool fullRebuild)
{
    if (indexer_->isRunning())
        return;
    indexing_ = true;
    progress_->setVisible(true);
    reindexButton_->setEnabled(false);
    statusLabel_->setText(fullRebuild ? tr("Building index\u2026")
                                      : tr("Updating index\u2026"));
    indexer_->startScan(roots_, excludes_, fullRebuild);
}

void MainWindow::onIndexProgress(const QString &path, quint64 entries)
{
    statusLabel_->setText(tr("Indexing\u2026 %1 (%2 entries)").arg(path).arg(entries));
}

void MainWindow::onIndexFinished(bool ok, const QString &error, quint64 total,
                                 bool cancelled)
{
    progress_->setVisible(false);
    reindexButton_->setEnabled(true);
    indexing_ = false;

    if (cancelled) {
        statusLabel_->setText(tr("Indexing cancelled"));
        return;
    }
    if (!ok) {
        statusLabel_->setText(tr("Indexing failed"));
        QMessageBox::critical(this, tr("Indexing Failed"),
                              tr("The index could not be updated:\n%1").arg(error));
        return;
    }
    loadIndexIntoMemory();
    hookWatcher();
    updateStatus();
    if (!searchEdit_->text().trimmed().isEmpty())
        runSearch();
}

void MainWindow::hookWatcher()
{
    if (!watcher_.isActive()) {
        statusBar()->showMessage(tr("inotify unavailable; index updates require reindexing"),
                                 10000);
        return;
    }
    // Ensure watches cover all indexed directories. addWatch is a no-op for
    // already-watched dirs, so this is cheap after the first run.
    for (const IndexEntry &e : index_) {
        if (e.isDir)
            watcher_.addWatch(e.path);
    }
    updateStatus();
}

void MainWindow::updateStatus()
{
    statusLabel_->setText(tr("%L1 entries indexed \u2022 %2 watched folders")
                              .arg(qlonglong(index_.size()))
                              .arg(watcher_.watchCount()));
}

void MainWindow::reindex(bool full)
{
    if (indexing_)
        return;
    startIndexing(full);
}

void MainWindow::openSettings()
{
    SettingsDialog dialog(roots_, excludes_, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    roots_ = dialog.roots();
    excludes_ = dialog.excludes();
    {
        QSqlDatabase db = Database::openConnection(indexPath_, QStringLiteral("main"));
        Database index(db);
        index.saveConfig(roots_, excludes_);
    }
    startIndexing(true);
}

void MainWindow::openSelection()
{
    auto *item = results_->currentItem();
    if (item)
        QDesktopServices::openUrl(QUrl::fromLocalFile(item->text(1)));
}

void MainWindow::openContainingFolder()
{
    auto *item = results_->currentItem();
    if (!item)
        return;
    const QString dir = QFileInfo(item->text(1)).absolutePath();
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void MainWindow::copyPath()
{
    auto *item = results_->currentItem();
    if (!item)
        return;
    QGuiApplication::clipboard()->setText(item->text(1));
    statusBar()->showMessage(tr("Path copied"), 3000);
}

void MainWindow::showProperties()
{
    auto *item = results_->currentItem();
    if (!item)
        return;
    const QString path = item->text(1);
    QFileInfo info(path);
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Properties \u2014 %1").arg(info.fileName()));
    auto *form = new QFormLayout(&dialog);
    auto add = [&form](const QString &k, const QString &v) {
        auto *label = new QLabel(v);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        label->setWordWrap(true);
        form->addRow(k, label);
    };
    add(tr("Name:"), info.fileName());
    add(tr("Full path:"), path);
    add(tr("Type:"), info.isDir() ? tr("Directory") : tr("File"));
    add(tr("Size (index):"), item->text(2));
    add(tr("Modified (index):"), item->text(3));
    if (info.exists()) {
        add(tr("Size on disk now:"), info.isDir() ? tr("\u2014") : formatSize(quint64(info.size())));
        add(tr("Modified now:"), info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
    } else {
        add(tr("Status:"), tr("No longer exists on disk (stale index entry)"));
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
    form->addRow(buttons);
    dialog.exec();
}

void MainWindow::contextMenu(const QPoint &pos)
{
    auto *item = results_->itemAt(pos);
    if (!item)
        return;
    QMenu menu(this);
    menu.addAction(tr("&Open"), this, SLOT(openSelection()));
    menu.addAction(tr("Open Containing &Folder"), this, SLOT(openContainingFolder()));
    menu.addAction(tr("&Copy Path"), this, SLOT(copyPath()));
    menu.addAction(tr("&Properties\u2026"), this, SLOT(showProperties()));
    menu.exec(results_->viewport()->mapToGlobal(pos));
}

void MainWindow::applyWatcherToIndex()
{
    hookWatcher();
}

void MainWindow::onFileCreated(const QString &path, bool isDir)
{
    if (shouldSkipEntry(path))
        return;
    QFileInfo info(path);
    if (!info.exists())
        return;
    if (isDir) {
        indexDirectoryTree(path);
        return;
    }
    IndexEntry e;
    e.path = path;
    e.isDir = false;
    e.mtime = info.lastModified().toSecsSinceEpoch();
    e.size = quint64(info.size());

    // Update memory (replace a stale entry for the same path, if any).
    bool replaced = false;
    for (IndexEntry &existing : index_) {
        if (existing.path == e.path) {
            existing = e;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        index_.push_back(e);

    // Update DB.
    {
        QSqlDatabase db = Database::openConnection(indexPath_, QStringLiteral("main"));
        Database index(db);
        index.upsert(e);
    }
    updateStatus();
    if (!searchEdit_->text().trimmed().isEmpty())
        searchDebounce_.start(); // refresh visible results
}

void MainWindow::indexDirectoryTree(const QString &rootPath)
{
    if (shouldSkipEntry(rootPath))
        return;
    const QFileInfo rootInfo(rootPath);
    if (!rootInfo.exists() || !rootInfo.isDir())
        return;

    std::vector<IndexEntry> added;
    std::function<void(const QString &)> walk = [&](const QString &dirPath) {
        if (shouldSkipEntry(dirPath))
            return;
        watcher_.addWatch(dirPath);
        const QFileInfo dirInfo(dirPath);
        IndexEntry de;
        de.path = dirPath;
        de.isDir = true;
        de.mtime = dirInfo.lastModified().toSecsSinceEpoch();
        de.size = 0;
        added.push_back(de);

        const QFileInfoList children = QDir(dirPath).entryInfoList(
            QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
            QDir::NoSort);
        for (const QFileInfo &fi : children) {
            if (fi.isSymLink())
                continue;
            if (fi.isDir()) {
                walk(fi.absoluteFilePath());
            } else if (fi.isFile()) {
                IndexEntry fe;
                fe.path = fi.absoluteFilePath();
                fe.isDir = false;
                fe.size = quint64(fi.size());
                fe.mtime = fi.lastModified().toSecsSinceEpoch();
                added.push_back(fe);
            }
        }
    };
    walk(rootPath);
    if (added.empty())
        return;

    // Merge into memory, replacing stale entries with the same paths.
    QSet<QString> addedPaths;
    addedPaths.reserve(int(added.size() * 2));
    for (const IndexEntry &e : added)
        addedPaths.insert(e.path);
    index_.erase(std::remove_if(index_.begin(), index_.end(),
                                [&addedPaths](const IndexEntry &e) {
                                    return addedPaths.contains(e.path);
                                }),
                 index_.end());
    index_.insert(index_.end(), added.begin(), added.end());

    {
        QSqlDatabase db = Database::openConnection(indexPath_, QStringLiteral("main"));
        Database index(db);
        db.transaction();
        index.upsertBatch(added, nullptr);
        db.commit();
    }
    updateStatus();
    if (!searchEdit_->text().trimmed().isEmpty())
        searchDebounce_.start();
}

void MainWindow::onFileModified(const QString &path)
{
    if (shouldSkipEntry(path))
        return;
    const QFileInfo info(path);
    if (!info.exists() || info.isDir())
        return;
    IndexEntry e;
    e.path = path;
    e.isDir = false;
    e.mtime = info.lastModified().toSecsSinceEpoch();
    e.size = quint64(info.size());

    bool replaced = false;
    for (IndexEntry &existing : index_) {
        if (existing.path == e.path) {
            existing = e;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        index_.push_back(e);

    {
        QSqlDatabase db = Database::openConnection(indexPath_, QStringLiteral("main"));
        Database index(db);
        index.upsert(e);
    }
    updateStatus();
    if (!searchEdit_->text().trimmed().isEmpty())
        searchDebounce_.start();
}

void MainWindow::onFileDeleted(const QString &path, bool wasDir)
{
    if (shouldSkipEntry(path))
        return;
    // Update memory.
    const QString prefix = path + QLatin1Char('/');
    index_.erase(std::remove_if(index_.begin(), index_.end(),
                                [&](const IndexEntry &e) {
                                    return e.path == path
                                        || (wasDir && e.path.startsWith(prefix));
                                }),
                 index_.end());

    // Update DB.
    {
        QSqlDatabase db = Database::openConnection(indexPath_, QStringLiteral("main"));
        Database index(db);
        if (wasDir)
            index.removePrefix(path);
        else
            index.removePath(path);
    }
    if (wasDir)
        watcher_.removeWatchPrefix(path);
    updateStatus();
    if (!searchEdit_->text().trimmed().isEmpty())
        searchDebounce_.start();
}

void MainWindow::onFileMoved(const QString &from, const QString &to, bool isDir)
{
    onFileDeleted(from, isDir);
    onFileCreated(to, isDir);
}

bool MainWindow::shouldSkipEntry(const QString &path) const
{
    if (indexing_)
        return true; // the scan will cover it
    if (path == indexPath_ || path == indexPath_ + QLatin1String("-wal")
        || path == indexPath_ + QLatin1String("-shm"))
        return true;
    const QStringList exclusions = Indexer::effectiveExcludes(roots_, excludes_);
    for (const QString &ex : exclusions) {
        if (path == ex || path.startsWith(ex + QLatin1Char('/')))
            return true;
    }
    return false;
}

} // namespace ow
