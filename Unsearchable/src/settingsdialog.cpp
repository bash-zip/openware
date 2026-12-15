// OpenWare Unsearchable — settings dialog implementation.
// SPDX-License-Identifier: MIT
#include "settingsdialog.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QPushButton>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace ow {

namespace {
QWidget *makeListEditor(const QString &title, const QStringList &items,
                        QListWidget **outList, QWidget *parent)
{
    auto *box = new QWidget(parent);
    auto *layout = new QVBoxLayout(box);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new QLabel(title, box));
    auto *list = new QListWidget(box);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    for (const QString &item : items) {
        // Show ~ for home, expand on use.
        list->addItem(item);
    }
    layout->addWidget(list);
    auto *buttons = new QHBoxLayout();
    auto *add = new QPushButton(QObject::tr("Add…"), box);
    auto *remove = new QPushButton(QObject::tr("Remove Selected"), box);
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch();
    layout->addLayout(buttons);
    QObject::connect(add, &QPushButton::clicked, box, [list]() {
        const QString dir = QFileDialog::getExistingDirectory(
            list, QObject::tr("Choose Directory"), QStringLiteral("/"));
        if (!dir.isEmpty())
            list->addItem(dir);
    });
    QObject::connect(remove, &QPushButton::clicked, box, [list]() {
        const QList<QListWidgetItem *> selected = list->selectedItems();
        for (QListWidgetItem *item : selected)
            delete item;
    });
    *outList = list;
    return box;
}
} // namespace

SettingsDialog::SettingsDialog(const QStringList &roots, const QStringList &excludes,
                               QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Index Settings \u2014 OpenWare Unsearchable"));
    resize(560, 480);
    auto *layout = new QVBoxLayout(this);
    rootsList_ = nullptr;
    excludesList_ = nullptr;
    layout->addWidget(makeListEditor(
        tr("Indexed directories:"), roots, &rootsList_, this));
    layout->addWidget(makeListEditor(
        tr("Excluded directories (never indexed):"), excludes, &excludesList_, this));
    auto *note = new QLabel(tr("Changes take effect after a reindex, which starts "
                               "automatically when you close this dialog."), this);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

QStringList SettingsDialog::roots() const
{
    QStringList out;
    for (int i = 0; i < rootsList_->count(); ++i)
        out.append(rootsList_->item(i)->text());
    return out;
}

QStringList SettingsDialog::excludes() const
{
    QStringList out;
    for (int i = 0; i < excludesList_->count(); ++i)
        out.append(excludesList_->item(i)->text());
    return out;
}

} // namespace ow
