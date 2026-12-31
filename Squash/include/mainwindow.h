// OpenWare Squash — main application window.
// SPDX-License-Identifier: MIT
#pragma once

#include "archivelib.h"

#include <QMainWindow>

class QComboBox;
class QLineEdit;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTabWidget;
class QThread;

namespace ow {

class ArchiveWorker;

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
    // Create tab.
    void addPaths();
    void removePaths();
    void clearPaths();
    void chooseOutput();
    void updateOutputName();
    void startCreate();

    // Extract tab.
    void chooseArchive();
    void chooseDest();
    void startList();
    void startExtract();

    void onProgress(const ow::ProgressInfo &info);
    void onListingReady(const QList<ow::ArchiveEntryInfo> &entries);
    void onFinished(bool ok, const QString &error);

private:
    void buildUi();
    QWidget *buildCreateTab();
    QWidget *buildExtractTab();
    void startWorker(ArchiveWorker *worker);
    void setBusy(bool busy);
    QString pickFormatForFile(const QString &fileName) const;

    QTabWidget *tabs_ = nullptr;

    // Create tab widgets.
    QListWidget *inputList_ = nullptr;
    QComboBox *formatCombo_ = nullptr;
    QSpinBox *levelSpin_ = nullptr;
    QLineEdit *outputLabel_ = nullptr;
    QPushButton *createButton_ = nullptr;
    QString outputPath_;

    // Extract tab widgets.
    QLabel *archiveLabel_ = nullptr;
    QLabel *destLabel_ = nullptr;
    QTableWidget *entryTable_ = nullptr;
    QPushButton *listButton_ = nullptr;
    QPushButton *extractButton_ = nullptr;
    QString archivePath_;
    QString destDir_;

    // Shared.
    QProgressBar *progress_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QPushButton *cancelButton_ = nullptr;
    ArchiveWorker *worker_ = nullptr;
    QThread *thread_ = nullptr;
    bool busy_ = false;
    bool closingPending_ = false;
};

} // namespace ow
