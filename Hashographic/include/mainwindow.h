// OpenWare Hashographic — main application window.
// SPDX-License-Identifier: MIT
#pragma once

#include "hasher.h"

#include <QHash>
#include <QMainWindow>

#include <atomic>

class QCheckBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTableWidget;
class QThread;

namespace ow {

class HashWorker;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // Fills the window with representative demo data (used for --screenshot).
    void populateForScreenshot();

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void addFiles();
    void addFolder();
    void removeSelected();
    void clearAll();
    void hashAll();
    void compareTwoFiles();
    void verifyChecksums();
    void copyCell();
    void onFileDone(const QString &path, const QHash<ow::HashAlgo, QString> &hashes);
    void onAllDone(bool ok, const QString &error);
    void onProgress(const QString &path, qint64 bytesDone);

private:
    void buildUi();
    QList<HashAlgo> selectedAlgos() const;
    void updateButtons();

    QListWidget *files_ = nullptr;
    QTableWidget *results_ = nullptr;
    QList<QCheckBox *> algoChecks_;
    QPushButton *hashButton_ = nullptr;
    QPushButton *cancelButton_ = nullptr;
    QProgressBar *progress_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QLabel *verifyLabel_ = nullptr;

    QStringList expectedChecksums_; // from Verify dialog
    QList<HashAlgo> currentAlgos_;  // algorithms used for the current results table
    std::atomic<bool> cancel_{false};
    HashWorker *worker_ = nullptr;
    QThread *thread_ = nullptr;
    bool hashing_ = false;
    bool closingPending_ = false;
};

} // namespace ow
