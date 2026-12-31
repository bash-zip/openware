// OpenWare DirectStats — extension statistics panel.
// SPDX-License-Identifier: MIT
#pragma once

#include "nodes.h"

#include <QTableWidget>
#include <QHash>

namespace ow {

// Aggregated per-extension statistics: extension, file count, total size.
class ExtensionPanel : public QTableWidget {
    Q_OBJECT
public:
    explicit ExtensionPanel(QWidget *parent = nullptr);

    void populate(const TreeNode *root);

    // Currently selected extension ("" = none / "(no extension)" handled
    // internally), or an empty optional-style flag via hasSelection().
    QString selectedExtension() const { return selectedExtension_; }
    bool hasSelection() const { return hasSelection_; }

signals:
    // extension may be empty when active (files with no extension).
    void extensionSelected(const QString &extension, bool active);

private:
    QString selectedExtension_;
    bool hasSelection_ = false;
    int lastClickedRow_ = -1;
};

} // namespace ow
