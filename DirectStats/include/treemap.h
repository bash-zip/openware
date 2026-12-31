// OpenWare DirectStats — interactive treemap widget.
// SPDX-License-Identifier: MIT
#pragma once

#include "nodes.h"

#include <QWidget>
#include <QElapsedTimer>

namespace ow {

// Squarified treemap layout of the children of `node` inside `rect`.
// Only children with size > 0 are laid out; results are appended as
// (node, rect) pairs. Directories are recursively laid out inside their own
// rects when space allows.
void buildTreemap(const TreeNode *node, const QRectF &rect,
                  QList<QPair<const TreeNode *, QRectF>> *out);

// Renders the scan result and handles selection.
class TreemapWidget : public QWidget {
    Q_OBJECT
public:
    explicit TreemapWidget(QWidget *parent = nullptr);

    void setRoot(const TreeNode *root);
    void setFilterExtension(const QString &extension); // dim non-matching leaves
    void clearFilterExtension();
    bool hasFilter() const { return filterActive_; }
    QString filterExtension() const { return filterExtension_; }

    const TreeNode *nodeAt(const QPointF &pos) const;

signals:
    void nodeSelected(const ow::TreeNode *node);
    void nodeActivated(const ow::TreeNode *node); // double click / enter

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    QSize minimumSizeHint() const override { return { 200, 150 }; }

private:
    void rebuild();

    const TreeNode *root_ = nullptr;
    QList<QPair<const TreeNode *, QRectF>> rects_;
    QHash<const TreeNode *, QRectF> dirRects_;
    const TreeNode *selected_ = nullptr;
    QString filterExtension_;
    bool filterActive_ = false;
};

} // namespace ow
