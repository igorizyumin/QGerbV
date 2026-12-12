// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program; if not, see
// <https://www.gnu.org/licenses/>.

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

    /// Records whether the dropRequested handler realized a reorder;
    /// dropMimeData() returns it, so a no-op or invalid drop is rejected
    /// and never reaches the view's post-accept row removal.
    void setDropAccepted(bool accepted) { m_dropAccepted = accepted; }

signals:
    /// Reorder requested: the dragged rows @a rows (project slots, as
    /// encoded by mimeData()) move to the insertion gap @a target.
    void dropRequested(const QList<int> &rows, int target);

private:
    bool m_dropAccepted = false;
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
    /// The layer order changed by a drag: the dragged layer that sat at
    /// index @a from now occupies final index @a to (the first dragged row
    /// and its new slot).  The canvas must re-render in the new z-order;
    /// the BoardView selection is already remapped by the realization.
    void layersReordered(int from, int to);
    /// A drop wants the project order replaced by @a files; realized by
    /// MainWindow::applyLayerOrder() (one change_layer_order step per
    /// layer, mirroring each step into the BoardView selection).
    void layerReorderRequested(const QList<gerbv_fileinfo_t *> &files);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private slots:
    void itemCheckChanged(const QModelIndex &index);

private:
    bool restoreColumnWidths();
    /// Handles a dropRequested: realizes the block splice of the dragged
    /// rows into the drop gap.  Returns whether the drop was applied —
    /// dropMimeData() rejects the drop when it was not (no-op or invalid).
    bool layerDropRequested(const QList<int> &rows, int target);
    /// Re-selects the dragged group after the view's post-drop row removal
    /// deselected it, keeping the active row on its layer.
    void reselectPendingGroup();

    QStandardItemModel *m_model = nullptr;
    gerbv_project_t &m_project;
    bool m_updating = false;
    bool m_columnsRestored = false;
    /// Current header widths, re-applied after every model reset.
    QList<int> m_columnWidths;
    /// A drop was accepted; the view will remove the dragged rows from the
    /// model right after (clearOrRemove in startDrag) - repair it when it does.
    bool m_dragCleanupPending = false;
    /// Single-row drag: row index to re-select after the view's post-drop
    /// row removal.
    int m_pendingSelect = -1;
    /// Group drag: the dragged layers and the active layer, by fileinfo
    /// identity — re-selected after the view's post-drop row removal
    /// deselected the group (clearOrRemove removes every selected row).
    QList<gerbv_fileinfo_t *> m_pendingGroup;
    gerbv_fileinfo_t *m_pendingActive = nullptr;
    LayerListModel *m_listModel = nullptr;
    /// Fileinfo behind each model row, rebuilt with the model — the row →
    /// layer mapping used to capture the selection before a rebuild (the
    /// project order may already have changed when reload() runs).
    QList<gerbv_fileinfo_t *> m_rowFiles;
};

#endif // LAYERLIST_H