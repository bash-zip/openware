// OpenWare DirectStats — filesystem tree model and shared helpers.
// SPDX-License-Identifier: MIT
#pragma once

#include <QColor>
#include <QHash>
#include <QList>
#include <QMetaType>
#include <QString>

#include <ctime>
#include <cstdint>

namespace ow {

// A node in the scanned filesystem tree. Sizes are accumulated on disk usage
// (st_blocks * 512), falling back to apparent size when st_blocks is 0/unknown.
struct TreeNode {
    QString name;
    QString fullPath;
    TreeNode *parent = nullptr;
    QList<TreeNode *> children;
    quint64 size = 0;        // bytes on disk (or apparent size)
    quint64 fileCount = 0;
    quint64 dirCount = 0;    // subdirectories (not counting self)
    quint64 errorCount = 0;  // unreadable entries inside
    time_t mtime = 0;
    bool isDir = false;
    bool isMountPoint = false;
    QString extension;       // lowercase suffix, "" for none (files only)

    ~TreeNode() { qDeleteAll(children); }

    bool isRoot() const { return parent == nullptr; }
    void addSize(quint64 bytes)
    {
        size += bytes;
        for (TreeNode *p = parent; p; p = p->parent)
            p->size += bytes;
    }
    void addFiles(quint64 n)
    {
        fileCount += n;
        for (TreeNode *p = parent; p; p = p->parent)
            p->fileCount += n;
    }
    void addDirs(quint64 n)
    {
        dirCount += n;
        for (TreeNode *p = parent; p; p = p->parent)
            p->dirCount += n;
    }
    void addErrors(quint64 n)
    {
        errorCount += n;
        for (TreeNode *p = parent; p; p = p->parent)
            p->errorCount += n;
    }

    // Depth-first traversal (pre-order). The node itself is visited first.
    template <typename F>
    void walk(F &&f) const
    {
        f(this);
        for (const TreeNode *c : children)
            c->walk(f);
    }
};

// Human readable size, e.g. "1.4 GB".
QString formatSize(quint64 bytes);

// Human readable date.
QString formatTime(time_t t);

// Lowercase extension of a file name ("tar.gz" style: last suffix only),
// or an empty string when the file has none. Dotfiles like ".gitignore"
// have no extension.
QString fileExtension(const QString &fileName);

// Deterministic, colour-blind-reasonable colour for an extension.
QColor colorForExtension(const QString &extension);

// Colour for a category (used for directory blocks and the legend).
QColor colorForCategory(const QString &category);

// Extended attribute / category classification used for colouring.
QString categoryForExtension(const QString &extension);

} // namespace ow

Q_DECLARE_METATYPE(ow::TreeNode *);
