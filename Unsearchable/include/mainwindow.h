// OpenWare Unsearchable — main application window.
// SPDX-License-Identifier: MIT
#pragma once

#include "entry.h"
#include "fswatcher.h"
#include "indexer.h"

#include <QElapsedTimer>
#include <QMainWindow>
#include <QAction>
#include <QTimer>

#include <vector>

class QLabel;
class QLineEdit;
class QProgressBar;
class QAction;
class QSettings;
class QTreeWidget;

namespace ow {

class Database;
class SettingsDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    void searchTextChanged(const QString &text);
    void runSearch();
    void onSearchDone(QVector<ow::IndexEntry> results, qint64 elapsedMs);
    void onIndexFinished(bool ok, const QString &error, quint64 total, bool cancelled);
    void onIndexProgress(const QString &path, quint64 entries);
    void openSelection();
    void openContainingFolder();
    void copyPath();
    void showProperties();
    void reindex(bool full);
    void openSettings();
    void contextMenu(const QPoint &pos);
    void onFileCreated(const QString &path, bool isDir);
    void onFileDeleted(const QString &path, bool wasDir);
    void onFileModified(const QString &path);
    void onFileMoved(const QString &from, const QString &to, bool isDir);
    bool shouldSkipEntry(const QString &path) const;

private:
    void buildUi();
    void loadIndexIntoMemory();
    void startIndexing(bool fullRebuild);
    void hookWatcher();
    void updateStatus();
    void applyWatcherToIndex();
    void indexDirectoryTree(const QString &rootPath);

    QString indexPath_;
    std::vector<IndexEntry> index_;
    QTimer searchDebounce_;
    QTimer watcherHookTimer_;

    QLineEdit *searchEdit_ = nullptr;
    QTreeWidget *results_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QProgressBar *progress_ = nullptr;
    QAction *reindexButton_ = nullptr;

    Indexer *indexer_ = nullptr;
    FsWatcher watcher_;

    QStringList roots_;
    QStringList excludes_;
    QElapsedTimer searchTimer_;

    // Workers report into queued slots; guard with this flag.
    bool indexing_ = false;
};

} // namespace ow
