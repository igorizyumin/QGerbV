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
#include <QDropEvent>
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

LayerList::LayerList(QWidget *parent)
    : QTreeView(parent)
{
    m_model = new QStandardItemModel(this);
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
}

void LayerList::reload(gerbv_project_t *project)
{
    m_project = project;
    const int previous = activeRow();
    m_updating = true;
    m_model->clear();
    m_model->setColumnCount(4);
    m_model->setHorizontalHeaderLabels(
        {QString(), QString(), tr("Layer"), tr("Mod")});
    if (!m_columnsRestored) {
        m_columnsRestored = true;
        if (!restoreColumnWidths()) {
            header()->resizeSection(0, 32);
            header()->resizeSection(1, 32);
            header()->resizeSection(3, 40);
        }
    }

    if (project) {
        for (int i = 0; i <= project->last_loaded; ++i) {
            gerbv_fileinfo_t *file = project->file[i];
            if (!file) {
                continue;
            }

            auto *visible = new QStandardItem();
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

void LayerList::dropEvent(QDropEvent *event)
{
    // QStandardItemModel does not implement moveRows, so the view's
    // InternalMove drop does nothing by itself (and leaves the view in an
    // inconsistent state). Apply the reorder to the project directly, using
    // the row under the cursor as the final position of the dragged (and
    // hence selected) row.
    if (m_updating || !m_project) {
        event->ignore();
        return;
    }
    // Drops below the last row (indexAt invalid) mean "end of list"; clamp
    // so the project array is never written past last_loaded.
    const QModelIndex index = indexAt(event->position().toPoint());
    const int target = std::min(index.isValid() ? index.row()
                                                : m_model->rowCount(),
                                m_model->rowCount() - 1);
    const int from = activeRow();
    if (from < 0 || target == from) {
        event->ignore();
        return;
    }
    gerbv_change_layer_order(m_project, from, target);
    reload(m_project);
    const int select = std::min(target, m_model->rowCount() - 1);
    if (select >= 0) {
        selectionModel()->setCurrentIndex(
            m_model->index(select, 0),
            QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
    event->accept();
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
    QList<int> widths;
    QDataStream stream{raw};
    stream >> widths;
    for (int column = 0; column < widths.size()
                          && column < header()->count(); ++column) {
        header()->resizeSection(column, widths.at(column));
    }
    return true;
}