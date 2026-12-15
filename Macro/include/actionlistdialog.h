// OpenWare Macro — recorded action list editor.
// SPDX-License-Identifier: MIT
#pragma once

#include "macrodoc.h"

#include <QDialog>
#include <QTableWidget>

class QLabel;

namespace ow {

class ActionListDialog : public QDialog {
    Q_OBJECT
public:
    explicit ActionListDialog(QWidget *parent = nullptr);

    void setDocument(MacroDoc *doc);

    // Small helper reused by the options menu for hotkey entry.
    static bool promptForHotkey(QWidget *parent, const QString &title, QString *text);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    void removeSelected();
    void clearAll();
    void itemChangedSlot(QTableWidgetItem *item);

private:
    void reload();

    MacroDoc *doc_ = nullptr;
    QTableWidget *table_ = nullptr;
    QLabel *summary_ = nullptr;
    bool updating_ = false;
};

} // namespace ow
