// OpenWare Unsearchable — settings dialog.
// SPDX-License-Identifier: MIT
#pragma once

#include <QDialog>
#include <QStringList>
#include <QListWidget>

namespace ow {

// Configure indexed directories and exclusions. Edits are applied only when
// the dialog is accepted.
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(const QStringList &roots, const QStringList &excludes,
                   QWidget *parent = nullptr);

    QStringList roots() const;
    QStringList excludes() const;

private:
    QListWidget *rootsList_ = nullptr;
    QListWidget *excludesList_ = nullptr;
};

} // namespace ow
