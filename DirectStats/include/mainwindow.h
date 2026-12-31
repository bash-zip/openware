// OpenWare DirectStats — main application window.
// SPDX-License-Identifier: MIT
#pragma once

#include "nodes.h"
#include "scanner.h"

#include <QMainWindow>
#include <QTreeWidget>

class QLabel;
class QLineEdit;
class QProgressBar;
class QToolButton;

namespace ow {

class ExtensionPanel;
class TreemapWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // Open (scan) the given directory; used by the command line.
    void openPath(const QString &path);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void chooseAndScan();
    void cancelScan();
    void onScanFinished(ow::TreeNode *root, quint64 freeBytes, quint64 scannedFiles);
    void onScanFailed(const QString &message);
    void onProgress(const QString &path);
    void onTreeSelectionChanged();
    void onTreemapSelected(const ow::TreeNode *node);
    void openSelected();
    void openContainingFolder();
    void showProperties();
    void copyPath();
    void searchChanged(const QString &text);
    void applyExtensionFilter(const QString &extension, bool active);

private:
    void buildUi();
    void populateTree();
    void selectNode(const TreeNode *node); // sync tree <- treemap
    void contextMenuFor(const TreeNode *node, const QPoint &globalPos);

    Scanner scanner_;
    TreeNode *root_ = nullptr;

    // UI
    QLineEdit *pathEdit_ = nullptr;
    QToolButton *scanButton_ = nullptr;
    QToolButton *cancelButton_ = nullptr;
    QLineEdit *searchEdit_ = nullptr;
    QTreeWidget *tree_ = nullptr;
    TreemapWidget *treemap_ = nullptr;
    ExtensionPanel *extensionPanel_ = nullptr;
    QProgressBar *progress_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QString filterExtension_;

    // Search mode: tree shows a flat result list instead of the hierarchy.
    bool searchMode_ = false;
};

} // namespace ow
