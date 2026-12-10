// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file LayerList.h
    \brief The layer list widget: visibility toggle, color swatch and name
   columns; drag-reorderable; extended selection groups the layer
   operations (the current index remains the active layer).
    Replaces the GtkTreeView built in interface.c:1615-1680. */

#ifndef LAYERLIST_H
#define LAYERLIST_H

#include <QTreeView>

#include <gerbv.h>

#include <QStandardItemModel>

class LayerListModel;

/// Flat item model with drag-reorder support for QTreeView: the view never
/// calls moveRows() for tree views, so (per the KDAB Model/View drag-and-drop
/// recipe) mimeData()/dropMimeData() encode the moved rows instead.
class LayerListModel : public QStandardItemModel
{
    Q_OBJECT
public:
    using QStandardItemModel::QStandardItemModel;

    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;
    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row,
                      int column, const QModelIndex &parent) override;
    Qt::DropActions supportedDragActions() const override;
    Qt::DropActions supportedDropActions() const override;

signals:
    /// Reorder requested: project index `from` moves to final index `target`.
    void dropRequested(int from, int target);
};

class LayerList : public QTreeView
{
    Q_OBJECT
public:
    explicit LayerList(gerbv_project_t &project, QWidget *parent = nullptr);

    /// Rebuild the model from the project (safe to call any time).
    void reload();

    /// The selected rows, ascending — the group the layer operations act on.
    [[nodiscard]] QList<int> selectedRows() const;

    [[nodiscard]] int activeRow() const;

    /// Persist the current column widths; called from MainWindow::storeSettings.
    void saveColumnWidths();

signals:
    void activeLayerChanged(int index);
    void colorRequested(int index);
    void contextMenuRequested(int index, const QPoint &globalPos);
    void visibilityToggled(int index);
    /// The layer order changed: the layer at index @a from moved to final
    /// index @a to.  The canvas must re-render in the new z-order, and the
    /// selection must remap its layer indices.
    void layersReordered(int from, int to);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private slots:
    void itemCheckChanged(const QModelIndex &index);
    void layerDropRequested(int from, int target);

private:
    bool restoreColumnWidths();

    QStandardItemModel *m_model = nullptr;
    gerbv_project_t &m_project;
    bool m_updating = false;
    bool m_columnsRestored = false;
    /// Current header widths, re-applied after every model reset.
    QList<int> m_columnWidths;
    /// A drop was accepted; the view will remove the dragged row from the
    /// model right after (clearOrRemove in startDrag) - repair it when it does.
    bool m_dragCleanupPending = false;
    /// Row index to re-select after the view's post-drop row removal.
    int m_pendingSelect = -1;
    LayerListModel *m_listModel = nullptr;
    /// Fileinfo behind each model row, rebuilt with the model — the row →
    /// layer mapping used to capture the selection before a rebuild (the
    /// project order may already have changed when reload() runs).
    QList<gerbv_fileinfo_t *> m_rowFiles;
};

#endif // LAYERLIST_H