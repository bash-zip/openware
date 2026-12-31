// OpenWare DirectStats — extension statistics panel implementation.
// SPDX-License-Identifier: MIT
#include "extensionpanel.h"

#include <QHeaderView>
#include <QItemSelectionModel>

namespace ow {

namespace {

// QTableWidgetItem that sorts numerically using UserRole+1 when present.
class NumericItem : public QTableWidgetItem {
public:
    using QTableWidgetItem::QTableWidgetItem;
    bool operator<(const QTableWidgetItem &other) const override
    {
        const QVariant a = data(Qt::UserRole + 1);
        const QVariant b = other.data(Qt::UserRole + 1);
        if (a.isValid() && b.isValid())
            return a.toLongLong() < b.toLongLong();
        return QTableWidgetItem::operator<(other);
    }
};

struct ExtStat {
    quint64 size = 0;
    quint64 count = 0;
};

} // namespace

ExtensionPanel::ExtensionPanel(QWidget *parent)
    : QTableWidget(parent)
{
    setColumnCount(3);
    setHorizontalHeaderLabels({ QObject::tr("Extension"), QObject::tr("Files"),
                                QObject::tr("Total Size") });
    horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    verticalHeader()->setVisible(false);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setSortingEnabled(true);

    connect(this, &QTableWidget::itemSelectionChanged, this, [this]() {
        const int row = currentRow();
        if (row < 0) {
            hasSelection_ = false;
            selectedExtension_.clear();
            lastClickedRow_ = -1;
            emit extensionSelected(QString(), false);
            return;
        }
        auto *item = this->item(row, 0);
        selectedExtension_ = item ? item->data(Qt::UserRole).toString() : QString();
        hasSelection_ = true;
        emit extensionSelected(selectedExtension_, true);
    });
    connect(this, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (row == lastClickedRow_ && hasSelection_) {
            // Clicking the active extension again clears the filter.
            lastClickedRow_ = -1;
            selectionModel()->clear();
            return;
        }
        lastClickedRow_ = row;
    });
}

void ExtensionPanel::populate(const TreeNode *root)
{
    setSortingEnabled(false);
    clearSelection();
    setRowCount(0);

    QHash<QString, ExtStat> stats;
    if (root) {
        root->walk([&stats](const TreeNode *n) {
            if (!n->isDir && n->size > 0) {
                ExtStat &s = stats[n->extension];
                s.size += n->size;
                s.count += 1;
            }
        });
    }

    QList<QPair<QString, ExtStat>> rows;
    rows.reserve(stats.size());
    for (auto it = stats.constBegin(); it != stats.constEnd(); ++it)
        rows.append({ it.key(), it.value() });
    std::sort(rows.begin(), rows.end(),
              [](const auto &a, const auto &b) { return a.second.size > b.second.size; });

    setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const QString ext = rows.at(i).first;
        const ExtStat &s = rows.at(i).second;
        const QString display = ext.isEmpty() ? QObject::tr("(no extension)") : QStringLiteral(".") + ext;

        auto *extItem = new QTableWidgetItem(display);
        extItem->setData(Qt::UserRole, ext);
        extItem->setData(Qt::DecorationRole, colorForExtension(ext));
        extItem->setToolTip(categoryForExtension(ext));

        auto *countItem = new NumericItem();
        countItem->setData(Qt::DisplayRole, qlonglong(s.count));
        countItem->setData(Qt::UserRole + 1, qlonglong(s.count));
        countItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

        auto *sizeItem = new NumericItem(formatSize(s.size));
        sizeItem->setData(Qt::UserRole + 1, qlonglong(s.size));
        sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        sizeItem->setToolTip(QStringLiteral("%L1 bytes").arg(qlonglong(s.size)));

        setItem(i, 0, extItem);
        setItem(i, 1, countItem);
        setItem(i, 2, sizeItem);
    }
    setSortingEnabled(true);
    sortByColumn(2, Qt::DescendingOrder);
    selectedExtension_.clear();
    hasSelection_ = false;
    lastClickedRow_ = -1;
}

} // namespace ow
