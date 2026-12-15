// OpenWare Macro — recorded action list editor implementation.
// SPDX-License-Identifier: MIT
#include "actionlistdialog.h"

#include <QDialogButtonBox>
#include <QHeaderView>
#include <QInputEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>

#include <algorithm>

namespace ow {

ActionListDialog::ActionListDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Recorded Actions \u2014 OpenWare Macro"));
    resize(520, 420);

    auto *layout = new QVBoxLayout(this);

    table_ = new QTableWidget(this);
    table_->setColumnCount(3);
    table_->setHorizontalHeaderLabels({ tr("Time (ms)"), tr("Type"), tr("Detail") });
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table_->verticalHeader()->setVisible(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::DoubleClicked);
    layout->addWidget(table_, 1);

    summary_ = new QLabel(this);
    layout->addWidget(summary_);

    auto *buttons = new QDialogButtonBox(this);
    auto *removeBtn = buttons->addButton(tr("Remove Selected"),
                                         QDialogButtonBox::ActionRole);
    auto *clearBtn = buttons->addButton(tr("Clear All"), QDialogButtonBox::DestructiveRole);
    auto *closeBtn = buttons->addButton(QDialogButtonBox::Close);
    layout->addWidget(buttons);

    connect(removeBtn, &QPushButton::clicked, this, &ActionListDialog::removeSelected);
    connect(clearBtn, &QPushButton::clicked, this, &ActionListDialog::clearAll);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(table_, &QTableWidget::itemChanged, this, &ActionListDialog::itemChangedSlot);
}

void ActionListDialog::setDocument(MacroDoc *doc)
{
    doc_ = doc;
    reload();
}

void ActionListDialog::reload()
{
    updating_ = true;
    table_->setUpdatesEnabled(false);
    table_->setRowCount(0);
    if (doc_) {
        table_->setRowCount(doc_->actions.size());
        for (int i = 0; i < doc_->actions.size(); ++i) {
            const MacroAction &a = doc_->actions.at(i);
            auto *timeItem = new QTableWidgetItem(QString::number(a.t));
            timeItem->setFlags(timeItem->flags() | Qt::ItemIsEditable);
            QString type;
            switch (a.type) {
            case ActionType::Delay: type = tr("Delay"); break;
            case ActionType::MouseMove: type = tr("Mouse Move"); break;
            case ActionType::MouseDown: type = tr("Mouse Down"); break;
            case ActionType::MouseUp: type = tr("Mouse Up"); break;
            case ActionType::KeyDown: type = tr("Key Down"); break;
            case ActionType::KeyUp: type = tr("Key Up"); break;
            }
            table_->setItem(i, 0, timeItem);
            table_->setItem(i, 1, new QTableWidgetItem(type));
            table_->setItem(i, 2, new QTableWidgetItem(
                a.type == ActionType::Delay ? QString() : MacroDoc::actionDescription(a)));
            // Stash the row index for time edits.
            table_->item(i, 0)->setData(Qt::UserRole, i);
        }
    }
    table_->setUpdatesEnabled(true);
    if (doc_)
        summary_->setText(tr("%1 actions \u2022 total %2 s")
            .arg(doc_->actions.size()).arg(doc_->durationMs() / 1000.0, 0, 'f', 2));
    else
        summary_->clear();
    updating_ = false;
}

void ActionListDialog::removeSelected()
{
    if (!doc_)
        return;
    const QList<QTableWidgetItem *> selection = table_->selectedItems();
    QSet<int> rows;
    for (QTableWidgetItem *it : selection)
        rows.insert(it->row());
    // Remove from the end so indices stay valid.
    QList<int> sorted = rows.values();
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    for (int r : sorted)
        doc_->removeAt(r);
    reload();
}

void ActionListDialog::clearAll()
{
    if (!doc_)
        return;
    if (QMessageBox::question(this, tr("Clear All"),
            tr("Remove all %1 recorded actions?").arg(doc_->actions.size()))
        != QMessageBox::Yes)
        return;
    doc_->clear();
    reload();
}

void ActionListDialog::itemChangedSlot(QTableWidgetItem *item)
{
    if (updating_ || !doc_ || item->column() != 0)
        return;
    bool ok = false;
    const qint64 newT = item->text().toLongLong(&ok);
    const int index = item->data(Qt::UserRole).toInt();
    if (!ok || index < 0 || index >= doc_->actions.size()) {
        reload();
        return;
    }
    doc_->actions[index].t = qMax<qint64>(0, newT);
    // Keep the timeline monotonic.
    for (int i = 1; i < doc_->actions.size(); ++i)
        if (doc_->actions[i].t < doc_->actions[i - 1].t)
            doc_->actions[i].t = doc_->actions[i - 1].t;
    reload();
}

void ActionListDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Delete && !table_->selectedItems().isEmpty()) {
        removeSelected();
        return;
    }
    QDialog::keyPressEvent(event);
}

bool ActionListDialog::promptForHotkey(QWidget *parent, const QString &title, QString *text)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(
        tr("Enter a key combination, e.g. F8, F9, Ctrl+Alt+R.\n"
           "Note: global hotkeys work on X11 only."), &dialog));
    auto *edit = new QLineEdit(&dialog);
    edit->setText(*text);
    layout->addWidget(edit);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    *text = edit->text().trimmed();
    return true;
}

} // namespace ow
