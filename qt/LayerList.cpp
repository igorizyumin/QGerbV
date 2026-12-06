// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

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
#include <QSettings>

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

/// Modification marker column: I/M/T/S/R, '*' when several apply.
QString modificationChar(const gerbv_user_transformation_t &transform)
{
    QString chars;
    if (transform.inverted) {
        chars += QLatin1Char('I');
    }
    if (transform.mirrorAroundX || transform.mirrorAroundY) {
        chars += QLatin1Char('M');
    }
    if (std::fabs(transform.translateX) > GERBV_PRECISION_LINEAR_INCH
        || std::fabs(transform.translateY) > GERBV_PRECISION_LINEAR_INCH) {
        chars += QLatin1Char('T');
    }
    if (std::fabs(transform.scaleX - 1.0) > GERBV_PRECISION_LINEAR_INCH
        || std::fabs(transform.scaleY - 1.0) > GERBV_PRECISION_LINEAR_INCH) {
        chars += QLatin1Char('S');
    }
    if (std::fabs(transform.rotation) > GERBV_PRECISION_ANGLE_RAD) {
        chars += QLatin1Char('R');
    }
    if (chars.size() > 1) {
        return QStringLiteral("*");
    }
    return chars;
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

bool LayerListModel::dropMimeData(const QMimeData *data, Qt::DropAction action,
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
    // The view does not remove the dragged row before the drop, so indices
    // map 1:1 onto project slots: `row` is the insertion point (Above/Below),
    // a valid `parent` means "on item" and `row` < 0 means "append".
    const int target = row >= 0 ? row : parent.isValid() ? parent.row()
                                                         : rowCount();
    emit dropRequested(rows.first(), target);
    // True accepts the drop event: returning false (the KDAB example's
    // choice) leaves the native drag session rejected, and macOS then
    // animates the drag shadow back to the start. The view's post-accept
    // clearOrRemove() is neutralized by the deferred rebuild in
    // layerDropRequested().
    return true;
}

LayerList::LayerList(QWidget *parent)
    : QTreeView(parent)
{
    m_listModel = new LayerListModel(this);
    m_model = m_listModel;
    setModel(m_model);

    header()->setSectionResizeMode(2, QHeaderView::Stretch);
    setSelectionMode(QAbstractItemView::SingleSelection);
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
            &LayerList::layerDropRequested);
    connect(m_listModel, &QStandardItemModel::rowsRemoved, this,
            [this](const QModelIndex &, int, int) {
                if (!m_dragCleanupPending) {
                    return;
                }
                m_dragCleanupPending = false;
                QMetaObject::invokeMethod(
                    this,
                    [this] {
                        reload(m_project);
                        if (m_pendingSelect >= 0) {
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

void LayerList::reload(gerbv_project_t *project)
{
    m_project = project;
    const int previous = activeRow();
    m_updating = true;
    // Resetting the model wipes the header sections; block the resulting
    // sectionResized noise and re-apply the remembered widths afterwards so
    // reloads (drag-reorder, visibility toggles) keep the columns.
    header()->blockSignals(true);
    m_model->clear();
    m_model->setColumnCount(4);
    m_model->setHorizontalHeaderLabels(
        {QString(), QString(), tr("Layer"), tr("Mod")});
    if (!m_columnsRestored) {
        m_columnsRestored = true;
        if (!restoreColumnWidths()) {
            m_columnWidths = {24, 26, 100, 26};
        }
    }
    for (int column = 0; column < m_columnWidths.size(); ++column) {
        header()->resizeSection(column, m_columnWidths.at(column));
    }
    header()->blockSignals(false);

    if (project) {
        for (int i = 0; i <= project->last_loaded; ++i) {
            gerbv_fileinfo_t *file = project->file[i];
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
                file->name ? QString::fromUtf8(file->name) : QString());
            name->setEditable(false);
            if (file->layer_dirty) {
                QFont font = name->font();
                font.setItalic(true);
                name->setFont(font);
                name->setText(QLatin1Char('*') + name->text());
            }

            auto *modified = new QStandardItem(
                modificationChar(file->transform));
            modified->setEditable(false);
            modified->setForeground(QBrush(QColor(Qt::red)));
            QFont serif = modified->font();
            serif.setStyleHint(QFont::Serif);
            serif.setPointSize(12);
            modified->setFont(serif);

            m_model->appendRow({visible, swatch, name, modified});
        }
    }

    m_updating = false;
    const int row = previous >= 0
                          ? std::min(previous, m_model->rowCount() - 1)
                          : (m_model->rowCount() > 0 ? 0 : -1);
    if (row >= 0) {
        selectionModel()->setCurrentIndex(
            m_model->index(row, 0),
            QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
}

int LayerList::activeRow() const
{
    const QModelIndex current = selectionModel()->currentIndex();
    return current.isValid() ? current.row() : -1;
}

void LayerList::itemCheckChanged(const QModelIndex &index)
{
    if (m_updating || !m_project || index.column() != 0) {
        return;
    }
    gerbv_fileinfo_t *file = m_project->file[index.row()];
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
            setCurrentIndex(index);
            emit colorRequested(index.row());
            return; // consumed: blocks row drag like the GTK app
        }
        if (index.isValid()) {
            setCurrentIndex(index);
        }
    }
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
    QTreeView::keyPressEvent(event);
}

void LayerList::contextMenuEvent(QContextMenuEvent *event)
{
    const QModelIndex index = indexAt(event->pos());
    if (index.isValid() && m_project && m_project->last_loaded >= 0) {
        setCurrentIndex(index);
        emit contextMenuRequested(index.row(), event->globalPos());
        return;
    }
    QTreeView::contextMenuEvent(event);
}

void LayerList::layerDropRequested(int from, int target)
{
    // Deferred: right after the drop is accepted, the view removes the
    // dragged row from the model (clearOrRemove() in startDrag()). Rebuilding
    // from the project afterwards restores it at the new position; doing it
    // synchronously would let the view delete the row we just rebuilt.
    if (m_updating || !m_project || from < 0
        || from > m_project->last_loaded) {
        return;
    }
    const int final = std::min(target, m_project->last_loaded);
    m_dragCleanupPending = true;
    m_pendingSelect = final;
    gerbv_change_layer_order(m_project, from, final);
    reload(m_project);
    const int select = std::min(final, m_model->rowCount() - 1);
    if (select >= 0) {
        selectionModel()->setCurrentIndex(
            m_model->index(select, 0),
            QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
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
    QSettings().setValue(QStringLiteral("layer/columns"), raw);
}

bool LayerList::restoreColumnWidths()
{
    const QByteArray raw =
        QSettings().value(QStringLiteral("layer/columns")).toByteArray();
    if (raw.isEmpty()) {
        return false;
    }
    QDataStream stream{raw};
    stream >> m_columnWidths;
    return !m_columnWidths.isEmpty();
}