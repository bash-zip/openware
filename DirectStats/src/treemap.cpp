// OpenWare DirectStats — interactive treemap widget implementation.
// SPDX-License-Identifier: MIT
#include "treemap.h"

#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>
#include <cmath>

namespace ow {

namespace {

// Squarified layout (Bruls, Huizing & van Wijk) of weighted items.
// Items must be sorted by decreasing weight. Appends resulting rects.
void squarify(const QList<const TreeNode *> &items, const QList<quint64> &weights,
              quint64 totalWeight, const QRectF &rect,
              QList<QRectF> *out)
{
    Q_ASSERT(items.size() == weights.size());
    out->clear();
    if (items.isEmpty() || totalWeight == 0 || rect.width() <= 0 || rect.height() <= 0)
        return;

    struct Item { const TreeNode *node; double area; };
    QList<Item> work;
    work.reserve(items.size());
    const double scale = (rect.width() * rect.height()) / static_cast<double>(totalWeight);
    for (int i = 0; i < items.size(); ++i)
        work.append({ items.at(i), weights.at(i) * scale });
    // Ensure areas are at least representable; drop zero-area items.
    work.erase(std::remove_if(work.begin(), work.end(),
                              [](const Item &i) { return i.area <= 0.0; }),
               work.end());
    if (work.isEmpty())
        return;

    double x = rect.x(), y = rect.y();
    double w = rect.width(), h = rect.height();
    size_t start = 0;

    while (start < work.size()) {
        // Decide layout direction: lay a "row" along the shorter side.
        const bool horizontal = w <= h; // row is a vertical strip (along height)? We define row along shorter edge.
        // Row along the shorter side: if width < height, the strip is a column
        // of width w occupying part of height h.
        double rowArea = 0;
        double bestRatio = std::numeric_limits<double>::infinity();
        size_t count = 0;
        double rowThick = 0;
        for (size_t i = start; i < work.size(); ++i) {
            const double newArea = rowArea + work[i].area;
            const double thickness = newArea / (horizontal ? h : w);
            // Worst aspect ratio if we put item i in this row.
            double worst = 0;
            double lenSum = 0;
            for (size_t j = start; j <= i; ++j) {
                const double len = work[j].area / thickness;
                lenSum += len;
                const double aspect = len / thickness;
                worst = std::max(worst, aspect);
                worst = std::max(worst, thickness / len);
            }
            Q_UNUSED(lenSum);
            if (worst > bestRatio && count > 0)
                break;
            bestRatio = worst;
            rowArea = newArea;
            rowThick = thickness;
            count = i - start + 1;
        }
        if (count == 0)
            count = 1;

        // Emit the row.
        double offset = horizontal ? y : x;
        const double len = horizontal ? h : w;
        for (size_t i = start; i < start + count; ++i) {
            const double lenItem = work[i].area / rowThick;
            QRectF r;
            if (horizontal) {
                r = QRectF(QPointF(x, offset), QPointF(x + rowThick, offset + lenItem));
            } else {
                r = QRectF(QPointF(offset, y), QPointF(offset + lenItem, y + rowThick));
            }
            out->append(r);
            offset += lenItem;
            Q_UNUSED(len);
        }
        if (horizontal) {
            x += rowThick;
            w -= rowThick;
        } else {
            y += rowThick;
            h -= rowThick;
        }
        start += count;
        if (w <= 0.5 || h <= 0.5)
            break;
    }
}

} // namespace

void buildTreemap(const TreeNode *node, const QRectF &rect,
                  QList<QPair<const TreeNode *, QRectF>> *out)
{
    if (!node || !node->isDir || rect.width() < 2 || rect.height() < 2)
        return;

    QList<const TreeNode *> items;
    QList<quint64> weights;
    for (const TreeNode *c : node->children) {
        if (c->size > 0) {
            items.append(c);
            weights.append(c->size);
        }
    }
    if (items.isEmpty())
        return;
    // Sort by decreasing size (squarify requirement).
    QList<int> order(items.size());
    for (int i = 0; i < order.size(); ++i)
        order[i] = i;
    std::sort(order.begin(), order.end(), [&weights](int a, int b) {
        return weights.at(a) > weights.at(b);
    });
    QList<const TreeNode *> sorted;
    QList<quint64> sortedW;
    quint64 total = 0;
    for (int idx : order) {
        sorted.append(items.at(idx));
        sortedW.append(weights.at(idx));
        total += weights.at(idx);
    }

    QList<QRectF> rects;
    squarify(sorted, sortedW, total, rect, &rects);
    for (int i = 0; i < rects.size(); ++i) {
        const TreeNode *n = sorted.at(i);
        const QRectF &r = rects.at(i);
        out->append({ n, r });
        if (n->isDir)
            buildTreemap(n, r.adjusted(1, 1, -1, -1), out);
    }
}

TreemapWidget::TreemapWidget(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setMinimumSize(200, 150);
}

void TreemapWidget::setRoot(const TreeNode *root)
{
    root_ = root;
    selected_ = nullptr;
    rebuild();
    update();
}

void TreemapWidget::setFilterExtension(const QString &extension)
{
    filterExtension_ = extension;
    filterActive_ = true;
    update();
}

void TreemapWidget::clearFilterExtension()
{
    filterExtension_.clear();
    filterActive_ = false;
    update();
}

void TreemapWidget::rebuild()
{
    rects_.clear();
    dirRects_.clear();
    if (root_ && root_->isDir)
        buildTreemap(root_, QRectF(rect()), &rects_);
}

const TreeNode *TreemapWidget::nodeAt(const QPointF &pos) const
{
    // Deepest matching rect wins.
    const TreeNode *found = nullptr;
    qint64 bestArea = -1;
    for (const auto &pair : rects_) {
        if (pair.second.contains(pos)) {
            const qint64 area = static_cast<qint64>(pair.second.width() * pair.second.height());
            if (area < bestArea || bestArea < 0) {
                bestArea = area;
                found = pair.first;
            }
        }
    }
    return found;
}

void TreemapWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    const QPalette pal = palette();
    painter.fillRect(rect(), pal.alternateBase().color());

    if (!root_) {
        painter.setPen(pal.color(QPalette::Mid));
        painter.drawText(rect(), Qt::AlignCenter,
                         tr("No scan yet.\n\nChoose a folder and press Scan."));
        return;
    }
    if (rects_.isEmpty()) {
        painter.setPen(pal.color(QPalette::Mid));
        painter.drawText(rect(), Qt::AlignCenter, tr("Empty folder."));
        return;
    }

    // Draw directory fills first, then leaves on top: rects_ is ordered
    // parent-before-child because buildTreemap appends pre-order.
    for (const auto &pair : rects_) {
        const TreeNode *n = pair.first;
        QColor fill;
        if (n->isDir)
            fill = pal.color(QPalette::Window).lightness() < 128
                       ? QColor(60, 60, 60) : QColor(210, 210, 210);
        else {
            fill = colorForExtension(n->extension);
            if (filterActive_ && n->extension != filterExtension_)
                fill = QColor(fill.red(), fill.green(), fill.blue(), 60);
        }
        painter.fillRect(pair.second, fill);
        painter.setPen(QPen(pal.color(QPalette::Base), 1));
        painter.drawRect(pair.second);
    }

    // Draw labels on leaves with enough room (iterate reverse: deepest first
    // so top-level dirs get labelled last, on top).
    painter.setPen(pal.color(QPalette::BrightText));
    QFont f = font();
    f.setPointSizeF(8);
    painter.setFont(f);
    for (int i = rects_.size() - 1; i >= 0; --i) {
        const TreeNode *n = rects_.at(i).first;
        const QRectF r = rects_.at(i).second;
        if (r.width() < 40 || r.height() < 16)
            continue;
        QRect textRect = r.toRect().adjusted(3, 2, -3, -2);
        painter.setPen(pal.color(QPalette::BrightText));
        painter.drawText(textRect, Qt::TextSingleLine | Qt::AlignLeft | Qt::AlignTop,
                         n->name);
        painter.drawText(textRect.adjusted(0, 12, 0, 0), Qt::TextSingleLine | Qt::AlignLeft | Qt::AlignTop,
                         formatSize(n->size));
    }

    // Selection outline.
    if (selected_) {
        for (const auto &pair : rects_) {
            if (pair.first == selected_) {
                painter.setPen(QPen(palette().color(QPalette::Highlight), 3));
                painter.drawRect(pair.second.adjusted(1, 1, -1, -1));
                break;
            }
        }
    }
}

void TreemapWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    rebuild();
    update();
}

void TreemapWidget::mousePressEvent(QMouseEvent *event)
{
    const TreeNode *n = nodeAt(event->position());
    if (n) {
        selected_ = n;
        emit nodeSelected(n);
        update();
    }
}

void TreemapWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    const TreeNode *n = nodeAt(event->position());
    if (n)
        emit nodeActivated(n);
}

void TreemapWidget::mouseMoveEvent(QMouseEvent *event)
{
    const TreeNode *n = nodeAt(event->position());
    if (n) {
        setToolTip(QStringLiteral("%1\n%2 \u2022 %3 files\n%4")
                       .arg(n->fullPath, formatSize(n->size),
                            QString::number(n->fileCount),
                            n->isDir ? tr("directory") : categoryForExtension(n->extension)));
    } else {
        setToolTip(QString());
    }
}

void TreemapWidget::leaveEvent(QEvent *event)
{
    setToolTip(QString());
    QWidget::leaveEvent(event);
}

} // namespace ow
