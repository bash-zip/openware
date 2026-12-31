// OpenWare DirectStats — main application window implementation.
// SPDX-License-Identifier: MIT
#include "mainwindow.h"

#include "extensionpanel.h"
#include "treemap.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QThread>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <QSettings>

namespace ow {

namespace {
constexpr char kSettingsScanAcrossFs[] = "scanAcrossFilesystems";
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    qRegisterMetaType<ow::TreeNode *>("ow::TreeNode*");
    setWindowTitle(tr("OpenWare DirectStats"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/com.openware.DirectStats.svg")));
    resize(1200, 760);
    buildUi();

    connect(&scanner_, &Scanner::scanFinished, this, &MainWindow::onScanFinished,
            Qt::QueuedConnection);
    connect(&scanner_, &Scanner::scanFailed, this, &MainWindow::onScanFailed,
            Qt::QueuedConnection);
    connect(&scanner_, &Scanner::progressChanged, this, &MainWindow::onProgress,
            Qt::QueuedConnection);
}

MainWindow::~MainWindow() = default;

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(6, 6, 6, 0);
    rootLayout->setSpacing(6);

    // Top bar: path entry + Scan + Cancel + search
    auto *top = new QHBoxLayout();
    pathEdit_ = new QLineEdit(central);
    pathEdit_->setPlaceholderText(tr("Directory to analyse, e.g. /home"));
    pathEdit_->setClearButtonEnabled(true);
    scanButton_ = new QToolButton(central);
    scanButton_->setText(tr(" Scan "));
    scanButton_->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
    scanButton_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    cancelButton_ = new QToolButton(central);
    cancelButton_->setText(tr("Cancel"));
    cancelButton_->setEnabled(false);
    searchEdit_ = new QLineEdit(central);
    searchEdit_->setPlaceholderText(tr("Search results\u2026"));
    searchEdit_->setClearButtonEnabled(true);
    top->addWidget(pathEdit_, 1);
    top->addWidget(scanButton_);
    top->addWidget(cancelButton_);
    top->addWidget(searchEdit_, 1);
    rootLayout->addLayout(top);

    // Main split: left column (tree + extensions), right treemap.
    auto *split = new QSplitter(Qt::Horizontal, central);

    auto *leftSplit = new QSplitter(Qt::Vertical, split);
    tree_ = new QTreeWidget(leftSplit);
    tree_->setColumnCount(3);
    tree_->setHeaderLabels({ tr("Name"), tr("Size"), tr("Files") });
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->setUniformRowHeights(true);
    tree_->setAlternatingRowColors(true);

    extensionPanel_ = new ExtensionPanel(leftSplit);
    leftSplit->addWidget(tree_);
    leftSplit->addWidget(extensionPanel_);
    leftSplit->setStretchFactor(0, 3);
    leftSplit->setStretchFactor(1, 1);

    treemap_ = new TreemapWidget(split);
    split->addWidget(leftSplit);
    split->addWidget(treemap_);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 2);
    rootLayout->addWidget(split, 1);

    setCentralWidget(central);

    // Status bar with progress.
    progress_ = new QProgressBar(this);
    progress_->setRange(0, 0); // busy indicator
    progress_->setVisible(false);
    progress_->setMaximumWidth(220);
    statusLabel_ = new QLabel(tr("Ready"), this);
    statusBar()->addPermanentWidget(progress_);
    statusBar()->addWidget(statusLabel_);

    // Wiring.
    connect(scanButton_, &QToolButton::clicked, this, &MainWindow::chooseAndScan);
    connect(cancelButton_, &QToolButton::clicked, this, &MainWindow::cancelScan);
    connect(pathEdit_, &QLineEdit::returnPressed, this, &MainWindow::chooseAndScan);
    connect(searchEdit_, &QLineEdit::textChanged, this, &MainWindow::searchChanged);
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *, QTreeWidgetItem *) {
        onTreeSelectionChanged();
    });
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it, int) {
        if (it) {
            auto *node = static_cast<TreeNode *>(it->data(0, Qt::UserRole).value<void *>());
            if (node) {
                if (node->isDir)
                    treemap_->setRoot(node);
                else
                    QDesktopServices::openUrl(QUrl::fromLocalFile(node->fullPath));
            }
        }
    });
    connect(treemap_, &TreemapWidget::nodeSelected, this, &MainWindow::onTreemapSelected);
    connect(treemap_, &TreemapWidget::nodeActivated, this, [this](const TreeNode *n) {
        if (n->isDir)
            treemap_->setRoot(n);
        else
            QDesktopServices::openUrl(QUrl::fromLocalFile(n->fullPath));
    });
    connect(extensionPanel_, &ExtensionPanel::extensionSelected, this,
            &MainWindow::applyExtensionFilter);

    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        auto *item = tree_->itemAt(pos);
        if (!item)
            return;
        auto *node = static_cast<TreeNode *>(item->data(0, Qt::UserRole).value<void *>());
        if (node)
            contextMenuFor(node, tree_->viewport()->mapToGlobal(pos));
    });
}

void MainWindow::openPath(const QString &path)
{
    if (QFileInfo(path).isDir()) {
        pathEdit_->setText(path);
        chooseAndScan();
    }
}

void MainWindow::chooseAndScan()
{
    if (scanner_.isRunning()) {
        statusBar()->showMessage(tr("A scan is already running."), 3000);
        return;
    }
    QString dir = pathEdit_->text().trimmed();
    if (dir.isEmpty() || !QFileInfo::exists(dir)) {
        dir = QFileDialog::getExistingDirectory(this, tr("Choose Directory to Analyse"),
                                                QStringLiteral("/"));
        if (dir.isEmpty())
            return;
        pathEdit_->setText(dir);
    }
    if (!QFileInfo(dir).isDir()) {
        QMessageBox::warning(this, tr("OpenWare DirectStats"),
                             tr("%1 is not a directory.").arg(dir));
        return;
    }

    ScanOptions options;
    options.rootPath = dir;
    options.stayOnFilesystem = !QSettings(QSettings::NativeFormat, QSettings::UserScope,
                                          QStringLiteral("OpenWare"), QStringLiteral("DirectStats"))
                                     .value(kSettingsScanAcrossFs, false).toBool();

    searchEdit_->clear();
    filterExtension_.clear();
    treemap_->clearFilterExtension();

    // Delete previous tree.
    TreeNode *old = root_;
    root_ = nullptr;
    delete old;

    tree_->clear();
    treemap_->setRoot(nullptr);
    extensionPanel_->populate(nullptr);

    progress_->setVisible(true);
    cancelButton_->setEnabled(true);
    scanButton_->setEnabled(false);
    statusLabel_->setText(tr("Scanning %1\u2026").arg(dir));

    if (!scanner_.start(options)) {
        progress_->setVisible(false);
        cancelButton_->setEnabled(false);
        scanButton_->setEnabled(true);
        statusLabel_->setText(tr("Scan failed to start"));
    }
}

void MainWindow::cancelScan()
{
    scanner_.requestCancel();
    cancelButton_->setEnabled(false);
    statusLabel_->setText(tr("Cancelling\u2026"));
}

void MainWindow::onScanFailed(const QString &message)
{
    progress_->setVisible(false);
    cancelButton_->setEnabled(false);
    scanButton_->setEnabled(true);
    statusLabel_->setText(tr("Scan failed"));
    QMessageBox::critical(this, tr("Scan Failed"), message);
}

void MainWindow::onScanFinished(TreeNode *root, quint64 freeBytes, quint64 scannedFiles)
{
    progress_->setVisible(false);
    cancelButton_->setEnabled(false);
    scanButton_->setEnabled(true);

    root_ = root;
    if (root_ && root_->errorCount > 0) {
        statusLabel_->setText(tr("Done: %1 \u2022 %2 files \u2022 %3 unreadable entries (skipped)")
                                  .arg(formatSize(root_->size))
                                  .arg(root_->fileCount)
                                  .arg(root_->errorCount));
    } else {
        statusLabel_->setText(tr("Done: %1 \u2022 %2 files")
                                  .arg(formatSize(root_ ? root_->size : 0))
                                  .arg(root_ ? root_->fileCount : 0));
    }
    statusBar()->showMessage(tr("Free space: %1").arg(formatSize(freeBytes)), 15000);
    Q_UNUSED(scannedFiles);

    populateTree();
    treemap_->setRoot(root_);
    extensionPanel_->populate(root_);
}

void MainWindow::onProgress(const QString &path)
{
    if (!scanner_.isRunning())
        return;
    statusLabel_->setText(tr("Scanning\u2026 %1").arg(path));
}

void MainWindow::populateTree()
{
    tree_->clear();
    if (!root_)
        return;

    // Build hierarchy; cap children per directory to keep the UI responsive
    // on huge folders (the rest is still counted and visible in the treemap).
    constexpr int kMaxChildren = 4000;

    std::function<void(const TreeNode *, QTreeWidgetItem *)> addNode =
        [&](const TreeNode *n, QTreeWidgetItem *parent) {
            auto *item = new QTreeWidgetItem();
            item->setText(0, n->name + (n->isMountPoint ? tr("  [mount point]") : QString()));
            item->setText(1, n->isDir ? formatSize(n->size) : formatSize(n->size));
            item->setText(2, n->isDir ? QString::number(n->fileCount) : QString());
            item->setData(1, Qt::UserRole + 1, QVariant::fromValue<qulonglong>(n->size));
            item->setData(0, Qt::UserRole, QVariant::fromValue<void *>(const_cast<TreeNode *>(n)));
            item->setIcon(0, style()->standardIcon(n->isDir ? QStyle::SP_DirIcon
                                                            : QStyle::SP_FileIcon));
            if (!n->isDir && !n->extension.isEmpty())
                item->setData(0, Qt::DecorationRole, colorForExtension(n->extension));

            if (parent)
                parent->addChild(item);
            else
                tree_->addTopLevelItem(item);

            if (n->isDir) {
                const int total = n->children.size();
                const int shown = qMin(total, kMaxChildren);
                for (int i = 0; i < shown; ++i)
                    addNode(n->children.at(i), item);
                if (total > kMaxChildren) {
                    auto *more = new QTreeWidgetItem();
                    more->setText(0, tr("\u2026 %1 more entries (see treemap or search)")
                                             .arg(total - kMaxChildren));
                    more->setDisabled(true);
                    item->addChild(more);
                }
            }
            // Sort children by size, largest first, for the initial view.
            if (item->childCount() > 1) {
                QList<QTreeWidgetItem *> kids;
                while (item->childCount() > 0)
                    kids.append(item->takeChild(0));
                std::stable_sort(kids.begin(), kids.end(),
                                 [](QTreeWidgetItem *a, QTreeWidgetItem *b) {
                                     return a->data(1, Qt::UserRole + 1).toULongLong()
                                         > b->data(1, Qt::UserRole + 1).toULongLong();
                                 });
                item->addChildren(kids);
            }
        };

    addNode(root_, nullptr);
    tree_->setSortingEnabled(false);
}

void MainWindow::onTreeSelectionChanged()
{
    auto *item = tree_->currentItem();
    if (!item)
        return;
    auto *node = static_cast<TreeNode *>(item->data(0, Qt::UserRole).value<void *>());
    if (node) {
        statusLabel_->setText(tr("%1 \u2022 %2 \u2022 %3")
                                  .arg(node->fullPath, formatSize(node->size),
                                       formatTime(node->mtime)));
    }
}

void MainWindow::onTreemapSelected(const TreeNode *node)
{
    if (!node)
        return;
    statusLabel_->setText(tr("%1 \u2022 %2 \u2022 %3")
                              .arg(node->fullPath, formatSize(node->size),
                                   formatTime(node->mtime)));
}

void MainWindow::selectNode(const TreeNode *node)
{
    // Sync tree selection to the node (only in hierarchy mode).
    if (searchMode_ || !node)
        return;
    // Walk up to collect path of names.
    QList<const TreeNode *> chain;
    for (const TreeNode *n = node; n && n != root_; n = n->parent)
        chain.prepend(n);
    QTreeWidgetItem *item = tree_->topLevelItem(0);
    for (const TreeNode *n : chain) {
        if (!item)
            break;
        QTreeWidgetItem *next = nullptr;
        for (int i = 0; i < item->childCount(); ++i) {
            auto *child = item->child(i);
            auto *cn = static_cast<TreeNode *>(child->data(0, Qt::UserRole).value<void *>());
            if (cn == n) {
                next = child;
                break;
            }
        }
        if (!next)
            break;
        item = next;
    }
    if (item) {
        tree_->scrollToItem(item);
        tree_->setCurrentItem(item);
    }
}

void MainWindow::openSelected()
{
    auto *item = tree_->currentItem();
    if (!item)
        return;
    auto *node = static_cast<TreeNode *>(item->data(0, Qt::UserRole).value<void *>());
    if (node)
        QDesktopServices::openUrl(QUrl::fromLocalFile(node->fullPath));
}

void MainWindow::openContainingFolder()
{
    auto *item = tree_->currentItem();
    if (!item)
        return;
    auto *node = static_cast<TreeNode *>(item->data(0, Qt::UserRole).value<void *>());
    if (!node)
        return;
    if (node->isRoot()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(node->fullPath));
    } else {
        QDesktopServices::openUrl(QUrl::fromLocalFile(
            QFileInfo(node->fullPath).absolutePath()));
    }
}

void MainWindow::showProperties()
{
    auto *item = tree_->currentItem();
    if (!item)
        return;
    auto *node = static_cast<TreeNode *>(item->data(0, Qt::UserRole).value<void *>());
    if (!node)
        return;

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Properties \u2014 %1").arg(node->name));
    auto *form = new QFormLayout(&dialog);
    auto row = [&form](const QString &k, const QString &v) {
        auto *label = new QLabel(v);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        label->setWordWrap(true);
        form->addRow(k, label);
    };
    row(tr("Name:"), node->name);
    row(tr("Path:"), node->fullPath);
    row(tr("Type:"), node->isDir ? tr("Directory") : tr("File"));
    row(tr("Size on disk:"), formatSize(node->size));
    if (node->isDir) {
        row(tr("Files:"), QString::number(node->fileCount));
        row(tr("Subdirectories:"), QString::number(node->dirCount));
        row(tr("Unreadable entries:"), QString::number(node->errorCount));
    }
    row(tr("Modified:"), formatTime(node->mtime));
    if (!node->isDir)
        row(tr("Category:"), categoryForExtension(node->extension));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    form->addRow(buttons);
    dialog.exec();
}

void MainWindow::copyPath()
{
    auto *item = tree_->currentItem();
    if (!item)
        return;
    auto *node = static_cast<TreeNode *>(item->data(0, Qt::UserRole).value<void *>());
    if (node) {
        QGuiApplication::clipboard()->setText(node->fullPath);
        statusBar()->showMessage(tr("Path copied"), 3000);
    }
}

void MainWindow::contextMenuFor(const TreeNode *node, const QPoint &globalPos)
{
    QMenu menu(this);
    menu.addAction(tr("&Open"), this, [this, node]() {
        if (node->isDir)
            treemap_->setRoot(node);
        else
            QDesktopServices::openUrl(QUrl::fromLocalFile(node->fullPath));
    });
    if (!node->isRoot())
        menu.addAction(tr("Open Containing &Folder"), this, [this, node]() {
            QDesktopServices::openUrl(QUrl::fromLocalFile(
                QFileInfo(node->fullPath).absolutePath()));
        });
    menu.addAction(tr("&Copy Path"), this, [this, node]() {
        QGuiApplication::clipboard()->setText(node->fullPath);
        statusBar()->showMessage(tr("Path copied"), 3000);
    });
    menu.addAction(tr("&Properties\u2026"), this, [this, node]() {
        // Temporarily select so showProperties uses this node.
        auto *item = tree_->currentItem();
        if (item && static_cast<TreeNode *>(item->data(0, Qt::UserRole).value<void *>()) != node) {
            onTreemapSelected(node);
            statusLabel_->setText(node->fullPath);
        }
        // Simplest correct approach: show properties for this node directly.
        // Reuse dialog code via a small duplicate:
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Properties \u2014 %1").arg(node->name));
        auto *form = new QFormLayout(&dialog);
        auto row = [&form](const QString &k, const QString &v) {
            auto *label = new QLabel(v);
            label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
            label->setWordWrap(true);
            form->addRow(k, label);
        };
        row(tr("Name:"), node->name);
        row(tr("Path:"), node->fullPath);
        row(tr("Type:"), node->isDir ? tr("Directory") : tr("File"));
        row(tr("Size on disk:"), formatSize(node->size));
        if (node->isDir) {
            row(tr("Files:"), QString::number(node->fileCount));
            row(tr("Subdirectories:"), QString::number(node->dirCount));
        }
        row(tr("Modified:"), formatTime(node->mtime));
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
        form->addRow(buttons);
        dialog.exec();
    });
    menu.exec(globalPos);
}

void MainWindow::searchChanged(const QString &text)
{
    if (!root_)
        return;
    if (text.isEmpty() && searchMode_) {
        searchMode_ = false;
        populateTree();
        return;
    }
    if (text.isEmpty())
        return;
    searchMode_ = true;

    // Flat result list of matching names (max 2000).
    const QString needle = text;
    struct Hit { const TreeNode *node; };
    QList<const TreeNode *> hits;
    const int maxHits = 2000;
    root_->walk([&](const TreeNode *n) {
        if (hits.size() >= maxHits)
            return;
        if (n != root_ && n->name.contains(needle, Qt::CaseInsensitive))
            hits.append(n);
    });

    tree_->clear();
    tree_->setSortingEnabled(false);
    for (const TreeNode *n : hits) {
        auto *item = new QTreeWidgetItem();
        item->setText(0, n->name);
        item->setText(1, formatSize(n->size));
        item->setText(2, n->isDir ? tr("Directory") : n->extension);
        item->setData(0, Qt::UserRole, QVariant::fromValue<void *>(const_cast<TreeNode *>(n)));
        item->setToolTip(0, n->fullPath);
        tree_->addTopLevelItem(item);
    }
    statusLabel_->setText(hits.size() >= maxHits
        ? tr("%1+ matches (limited)").arg(maxHits)
        : tr("%1 matches").arg(hits.size()));
}

void MainWindow::applyExtensionFilter(const QString &extension, bool active)
{
    filterExtension_ = active ? extension : QString();
    if (active) {
        treemap_->setFilterExtension(extension);
        statusBar()->showMessage(tr("Treemap filter: %1 (click the panel again to clear)")
                                     .arg(extension.isEmpty() ? tr("(no extension)") : extension),
                                 8000);
    } else {
        treemap_->clearFilterExtension();
        statusBar()->showMessage(tr("Treemap filter cleared"), 3000);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    scanner_.requestCancel();
    QMainWindow::closeEvent(event);
}

} // namespace ow
