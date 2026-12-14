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

/** \file LayerList.cpp */
#include "LayerList.h"

#include <QContextMenuEvent>
#include <QFont>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QVariant>
#include <QStandardItemModel>
#include <QDataStream>
#include <QHeaderView>
#include <QMimeData>
#include <QSet>
#include <QSettings>

#include <algorithm>
#include <cmath>
namespace {

/// 20x15 swatch with a 1px dark border, like callbacks.c:2925.
QIcon swatchIcon(const gerbv_fileinfo_t *file)
{
    QPixmap pixmap(20, 15);
    pixmap.fill(QColor(100, 100, 100, 150));
    QPainter painter(&pixmap);
    // 16-bit components down to 8-bit.
    const QColor color(file->color.red >> 8, file->color.green >> 8,
                       file->color.blue >> 8, file->alpha >> 8);
    painter.fillRect(1, 1, 18, 13, color);
    return QIcon(pixmap);
}

} // namespace

QStringList LayerListModel::mimeTypes() const
{
    return {QStringLiteral("application/x-gerbv-layer")};
}

QMimeData *LayerListModel::mimeData(const QModelIndexList &indexes) const
{
    QList<int> rows;
    for (const QModelIndex &index : indexes) {
        if (index.column() == 0) {
            rows.append(index.data(Qt::UserRole).toInt());
        }
    }
    if (rows.isEmpty()) {
        return nullptr;
    }
    auto *data = new QMimeData;
    QByteArray raw;
    QDataStream stream{&raw, QIODevice::WriteOnly};
    stream << rows;
    data->setData(QStringLiteral("application/x-gerbv-layer"), raw);
    return data;
}

Qt::DropActions LayerListModel::supportedDragActions() const
{
    return Qt::MoveAction;
}

Qt::DropActions LayerListModel::supportedDropActions() const
{
    return Qt::MoveAction;
}

bool LayerListModel::dropMimeData(const QMimeData *data, Qt::DropAction /*action*/,
                                 int row, int /*column*/,
                                 const QModelIndex &parent)
{
    if (parent.isValid() && parent.parent().isValid()) {
        return false; // flat model: only top-level rows
    }
    if (!data->hasFormat(QStringLiteral("application/x-gerbv-layer"))) {
        return false;
    }
    QList<int> rows;
    QDataStream stream{data->data(QStringLiteral("application/x-gerbv-layer"))};
    stream >> rows;
    if (rows.isEmpty()) {
        return false;
    }
    // The view does not remove the dragged rows before the drop, so indices
    // map 1:1 onto project slots: `row` is the insertion point (Above/Below),
    // a valid `parent` means "on item" and `row` < 0 means "append".
    const int target = row >= 0 ? row : parent.isValid() ? parent.row()
                                                         : rowCount();
    // Hand the whole dragged group to the handler and accept the drop only
    // when it realized a reorder: a rejected/no-op drop must never reach the
    // view's post-accept clearOrRemove() (startDrag), which would remove the
    // dragged rows from the model.  Returning true accepts the drop event;
    // returning false (the KDAB example's choice) leaves the native drag
    // session rejected, and macOS then animates the drag shadow back to the
    // start — the right outcome for a drop that changes nothing.
    m_dropAccepted = false;
    emit dropRequested(rows, target);
    return m_dropAccepted;
}

LayerList::LayerList(gerbv_project_t &project, QWidget *parent)
    : QTreeView(parent)
    , m_project(project)
{
    m_listModel = new LayerListModel(this);
    m_model = m_listModel;
    setModel(m_model);

    header()->setSectionResizeMode(2, QHeaderView::Stretch);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::InternalMove);
    setUniformRowHeights(true);
    setRootIsDecorated(false);

    connect(m_model, &QStandardItemModel::itemChanged, this,
            [this](QStandardItem *item) { itemCheckChanged(item->index()); });
    connect(selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex &current, const QModelIndex & /*previous*/) {
                emit activeLayerChanged(current.isValid() ? current.row() : -1);
            });
    connect(m_listModel, &LayerListModel::dropRequested, this,
            [this](const QList<int> &rows, int target) {
                m_listModel->setDropAccepted(layerDropRequested(rows, target));
            });
    connect(m_listModel, &QStandardItemModel::rowsRemoved, this,
            [this](const QModelIndex &, int, int) {
                if (!m_dragCleanupPending) {
                    return;
                }
                m_dragCleanupPending = false;
                QMetaObject::invokeMethod(
                    this,
                    [this] {
                        reload();
                        if (!m_pendingGroup.isEmpty()) {
                            // Group drag: clearOrRemove() removed the dragged
                            // rows and deselected them, so rebuild the group
                            // selection from the fileinfo identities.
                            reselectPendingGroup();
                        } else if (m_pendingSelect >= 0) {
                            const int select = std::min(
                                m_pendingSelect, m_model->rowCount() - 1);
                            if (select >= 0) {
                                selectionModel()->setCurrentIndex(
                                    m_model->index(select, 0),
                                    QItemSelectionModel::ClearAndSelect
                                        | QItemSelectionModel::Rows);
                            }
                            m_pendingSelect = -1;
                        }
                    },
                    Qt::QueuedConnection);
            });
    connect(header(), &QHeaderView::sectionResized, this,
            [this](int, int, int) {
                m_columnWidths.resize(header()->count());
                for (int column = 0; column < header()->count(); ++column) {
                    m_columnWidths[column] = header()->sectionSize(column);
                }
            });
}

void LayerList::reload()
{
    const int previous = activeRow();
    // Remember the selection by fileinfo pointer (stable across erases and
    // rotates) so the group survives the model rebuild below.  Map through
    // m_rowFiles, not m_project: callers like moveLayerUp() reorder the
    // project *before* reloading, so the old rows no longer index the
    // project slots.
    QList<gerbv_fileinfo_t *> selectedFiles;
    gerbv_fileinfo_t *previousFile = nullptr;
    const QModelIndex current = selectionModel()->currentIndex();
    if (current.isValid() && current.row() >= 0
        && current.row() < m_rowFiles.size()) {
        previousFile = m_rowFiles.at(current.row());
    }
    for (const QModelIndex &index : selectionModel()->selectedRows()) {
        if (index.row() >= 0 && index.row() < m_rowFiles.size()) {
            selectedFiles.append(m_rowFiles.at(index.row()));
        }
    }
    m_updating = true;
    // Resetting the model wipes the header sections; block the resulting
    // sectionResized noise and re-apply the remembered widths afterwards so
    // reloads (drag-reorder, visibility toggles) keep the columns.
    header()->blockSignals(true);
    m_model->clear();
    m_model->setColumnCount(3);
    m_model->setHorizontalHeaderLabels({QString(), QString(), tr("Layer")});
    if (!m_columnsRestored) {
        m_columnsRestored = true;
        if (!restoreColumnWidths()) {
            m_columnWidths = {24, 26, 100};
        }
    }
    const int columns = qMin(m_columnWidths.size(), header()->count());
    for (int column = 0; column < columns; ++column) {
        header()->resizeSection(column, m_columnWidths.at(column));
    }
    header()->blockSignals(false);

    m_rowFiles.clear();
    for (int i = 0; i <= m_project.last_loaded; ++i) {
        gerbv_fileinfo_t *file = m_project.file[i].get();
        if (!file) {
            continue;
        }

        auto *visible = new QStandardItem();
        visible->setData(i, Qt::UserRole);
        visible->setCheckable(true);
        visible->setCheckState(file->isVisible ? Qt::Checked : Qt::Unchecked);
        visible->setEditable(false);

        auto *swatch = new QStandardItem();
        swatch->setData(QVariant::fromValue(swatchIcon(file)),
                        Qt::DecorationRole);

        auto *name = new QStandardItem(
            QString::fromUtf8(file->name.c_str()));
        name->setEditable(false);
        if (file->layer_dirty) {
            QFont font = name->font();
            font.setItalic(true);
            name->setFont(font);
            name->setText(QLatin1Char('*') + name->text());
        }

        m_model->appendRow({visible, swatch, name});
        m_rowFiles.append(file);
    }

    m_updating = false;

    // Restore the selection by fileinfo identity: the fileinfo objects
    // survive erases and rotates, so selected layers follow their rows
    // across the rebuild and deleted ones drop out naturally.
    QList<int> rows;
    for (int i = 0; i <= m_project.last_loaded; ++i) {
        gerbv_fileinfo_t *file = m_project.file[i].get();
        if (file && selectedFiles.contains(file)) {
            rows.append(i);
        }
    }
    if (!rows.isEmpty()) {
        int anchor = 0;
        if (previousFile != nullptr) {
            for (int j = 0; j < rows.size(); ++j) {
                if (m_project.file[rows.at(j)].get() == previousFile) {
                    anchor = j;
                    break;
                }
            }
        }
        selectionModel()->setCurrentIndex(
            m_model->index(rows.at(anchor), 0),
            QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        for (int j = 0; j < rows.size(); ++j) {
            if (j != anchor) {
                selectionModel()->select(
                    m_model->index(rows.at(j), 0),
                    QItemSelectionModel::Select | QItemSelectionModel::Rows);
            }
        }
        return;
    }

    const int row = previous >= 0
                          ? std::min(previous, m_model->rowCount() - 1)
                          : (m_model->rowCount() > 0 ? 0 : -1);
    if (row >= 0) {
        selectionModel()->setCurrentIndex(
            m_model->index(row, 0),
            QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
}

QList<int> LayerList::selectedRows() const
{
    QList<int> rows;
    const QModelIndexList indexes = selectionModel()->selectedRows();
    rows.reserve(indexes.size());
    for (const QModelIndex &index : indexes) {
        rows.append(index.row());
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

int LayerList::activeRow() const
{
    const QModelIndex current = selectionModel()->currentIndex();
    return current.isValid() ? current.row() : -1;
}

void LayerList::itemCheckChanged(const QModelIndex &index)
{
    if (m_updating || index.column() != 0) {
        return;
    }
    gerbv_fileinfo_t *file = m_project.file[index.row()].get();
    if (!file) {
        return;
    }
    file->isVisible = m_model->item(index.row(), 0)->checkState()
                      == Qt::Checked;
    emit visibilityToggled(index.row());
}

void LayerList::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        const QModelIndex index = indexAt(event->pos());
        if (index.isValid() && index.column() == 1) {
            // Color swatches open the picker directly; consuming the press
            // blocks the row drag like the GTK app.
            selectionModel()->setCurrentIndex(
                index,
                QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            emit colorRequested(index.row());
            return;
        }
    }
    // Everything else — current-index tracking plus the ExtendedSelection
    // gestures (plain click = single, ctrl/cmd-click toggles, shift-click
    // ranges) — is the base view's job.
    QTreeView::mousePressEvent(event);
}

void LayerList::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space) {
        const QModelIndex current = selectionModel()->currentIndex();
        if (current.isValid() && current.column() == 1) {
            emit colorRequested(current.row());
            return;
        }
    }
    // QTreeView has no built-in check toggle: Space/Enter on the checkbox
    // column flips the check state so itemCheckChanged() runs (a11y parity
    // with the GTK tree).
    if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return
        || event->key() == Qt::Key_Enter) {
        const QModelIndex current = selectionModel()->currentIndex();
        if (current.isValid() && current.column() == 0) {
            if (QStandardItem *item = m_model->item(current.row(), 0)) {
                item->setCheckState(item->checkState() == Qt::Checked
                                        ? Qt::Unchecked
                                        : Qt::Checked);
                event->accept();
                return;
            }
        }
    }
    QTreeView::keyPressEvent(event);
}

void LayerList::contextMenuEvent(QContextMenuEvent *event)
{
    const QModelIndex index = indexAt(event->pos());
    if (index.isValid() && m_project.last_loaded >= 0) {
        if (!selectionModel()->isSelected(index)) {
            // Right-click on an unselected row: it becomes the only
            // selection, so the menu is the single-layer menu.
            selectionModel()->setCurrentIndex(
                index,
                QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        } else if (selectionModel()->currentIndex() != index) {
            // Keep the group; the right-clicked row becomes the active layer.
            selectionModel()->setCurrentIndex(
                index, QItemSelectionModel::NoUpdate);
        }
        emit contextMenuRequested(index.row(), event->globalPos());
        return;
    }
    QTreeView::contextMenuEvent(event);
}

bool LayerList::layerDropRequested(const QList<int> &rows, int target)
{
    // The view removes the dragged rows from the model right after an
    // accepted drop (clearOrRemove() in startDrag()); the rowsRemoved hook
    // schedules a rebuild from the project, which stays the source of truth
    // for order.
    if (m_updating) {
        return false;
    }
    const int last = m_project.last_loaded;
    // The dragged group as project slots: valid rows only, deduped,
    // ascending.
    QList<int> moved;
    QSet<int> seen;
    for (int row : rows) {
        if (row >= 0 && row <= last && !seen.contains(row)) {
            seen.insert(row);
            moved.append(row);
        }
    }
    if (moved.isEmpty()) {
        return false;
    }
    std::sort(moved.begin(), moved.end());

    // Block splice into the drop gap: U = the rows not dragged, in original
    // order; k = how many of them sit above the gap; the dragged rows keep
    // their relative order and land in slots k..k+|moved|-1.  The gap may
    // sit past the last row (an append), so the clamp keeps it within
    // [0, last + 1].  No boundary guards: a drop is an explicit placement.
    const int gap = std::clamp(target, 0, last + 1);
    QList<gerbv_fileinfo_t *> rest;
    rest.reserve(last + 1);
    int k = 0;
    for (int i = 0; i <= last; ++i) {
        if (seen.contains(i)) {
            continue;
        }
        if (i < gap) {
            ++k;
        }
        rest.append(m_project.file[i].get());
    }
    QList<gerbv_fileinfo_t *> order;
    order.reserve(last + 1);
    for (int i = 0; i <= rest.size(); ++i) {
        if (i == k) {
            for (int row : moved) {
                order.append(m_project.file[row].get());
            }
        }
        if (i < rest.size()) {
            order.append(rest.at(i));
        }
    }

    // No-op: the block already sits at the drop gap.  Leave order,
    // selection and view untouched, and reject the drop so the view never
    // removes the rows.
    bool unchanged = true;
    for (int i = 0; i <= last && unchanged; ++i) {
        unchanged = order.at(i) == m_project.file[i].get();
    }
    if (unchanged) {
        return false;
    }

    // The view's post-accept clearOrRemove() will remove the dragged rows
    // from the fresh model; the rowsRemoved hook defers a rebuild that
    // repairs the model and re-selects.
    m_dragCleanupPending = true;
    if (moved.size() == 1) {
        // Single-row drag: the landing slot is re-selected (ClearAndSelect)
        // after the deferred rebuild, as before the group splice.
        m_pendingSelect = k;
        m_pendingGroup.clear();
        m_pendingActive = nullptr;
    } else {
        // Group drag: remember the dragged layers and the active layer by
        // fileinfo identity; the deferred rebuild re-selects the whole
        // group (clearOrRemove() deselected it) and keeps the active row on
        // its layer without collapsing the selection.
        m_pendingSelect = -1;
        m_pendingGroup.clear();
        for (int row : moved) {
            m_pendingGroup.append(m_project.file[row].get());
        }
        const int active = activeRow();
        m_pendingActive = active >= 0 && active < m_rowFiles.size()
                              ? m_rowFiles.at(active)
                              : nullptr;
    }
    // Realize the permutation (MainWindow::applyLayerOrder mirrors each
    // step into the BoardView selection), then rebuild the list from the
    // reordered project: reload() re-selects the dragged layers by
    // fileinfo pointer and keeps the active row on its layer.
    emit layerReorderRequested(order);
    reload();
    if (moved.size() == 1) {
        const int select = std::min(k, m_model->rowCount() - 1);
        if (select >= 0) {
            selectionModel()->setCurrentIndex(
                m_model->index(select, 0),
                QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        }
    }
    emit layersReordered(moved.first(), k);
    return true;
}

void LayerList::reselectPendingGroup()
{
    QList<int> rows;
    int activeSlot = -1;
    for (int i = 0; i < m_rowFiles.size(); ++i) {
        if (m_pendingGroup.contains(m_rowFiles.at(i))) {
            rows.append(i);
        }
        if (m_pendingActive == m_rowFiles.at(i)) {
            activeSlot = i;
        }
    }
    m_pendingGroup.clear();
    m_pendingActive = nullptr;
    if (rows.isEmpty()) {
        return;
    }
    selectionModel()->setCurrentIndex(
        m_model->index(rows.first(), 0),
        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    for (int row : rows) {
        if (row != rows.first()) {
            selectionModel()->select(
                m_model->index(row, 0),
                QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
    }
    if (activeSlot >= 0) {
        // The active row follows its layer; NoUpdate keeps the group.
        selectionModel()->setCurrentIndex(
            m_model->index(activeSlot, 0),
            QItemSelectionModel::NoUpdate);
    }
}

void LayerList::saveColumnWidths()
{
    QList<int> widths;
    for (int column = 0; column < header()->count(); ++column) {
        widths.append(header()->sectionSize(column));
    }
    QByteArray raw;
    QDataStream stream{&raw, QIODevice::WriteOnly};
    stream << widths;
    // Pre-rename identity: settings must survive the QGerbV rename.
    QSettings(QStringLiteral("gerbv"), QStringLiteral("gerbv"))
        .setValue(QStringLiteral("layer/columns"), raw);
}

bool LayerList::restoreColumnWidths()
{
    const QByteArray raw =
        // Pre-rename identity: settings must survive the QGerbV rename.
        QSettings(QStringLiteral("gerbv"), QStringLiteral("gerbv"))
            .value(QStringLiteral("layer/columns"))
            .toByteArray();
    if (raw.isEmpty()) {
        return false;
    }
    QDataStream stream{raw};
    stream >> m_columnWidths;
    return !m_columnWidths.isEmpty();
}