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
#include <QHBoxLayout>
#include <QHeaderView>
#include <QScrollBar>
#include <QSettings>
#include <QToolButton>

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

/// Small drawn glyphs for the per-row action buttons.
QIcon actionIcon(const QString &kind)
{
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    QPen pen(QColor(70, 70, 70));
    pen.setWidthF(1.8);
    painter.setPen(pen);
    const bool down = kind == QLatin1String("down");
    if (kind == QLatin1String("remove")) {
        painter.drawLine(3, 8, 13, 8);
    } else {
        painter.drawLine(8, down ? 3 : 13, 8, down ? 13 : 3);
        painter.drawLine(8, down ? 13 : 3, 4, down ? 9 : 7);
        painter.drawLine(8, down ? 13 : 3, 12, down ? 9 : 7);
    }
    return QIcon(pixmap);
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
    connect(header(), &QHeaderView::sectionResized, this,
            &LayerList::positionActionBar);

    connect(m_model, &QStandardItemModel::itemChanged, this,
            [this](QStandardItem *item) { itemCheckChanged(item->index()); });
    connect(m_model, &QStandardItemModel::rowsMoved, this,
            [this](const QModelIndex & /*parent*/, int start, int /*end*/,
                   const QModelIndex & /*dest*/, int row) {
                if (m_updating || !m_project) {
                    return;
                }
                gerbv_change_layer_order(m_project, start, row);
                reload(m_project);
                if (row >= 0 && row < m_model->rowCount()) {
                    selectionModel()->select(
                        m_model->index(row, 0),
                        QItemSelectionModel::ClearAndSelect
                            | QItemSelectionModel::Rows);
                }
            });
    connect(selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex &current, const QModelIndex & /*previous*/) {
                emit activeLayerChanged(current.isValid() ? current.row() : -1);
                positionActionBar();
            });

    // Icon buttons floating at the right edge of the selected row.
    m_actionBar = new QWidget(viewport());
    auto *barLayout = new QHBoxLayout(m_actionBar);
    barLayout->setContentsMargins(0, 0, 2, 0);
    barLayout->setSpacing(0);
    struct RowAction {
        const char *kind;
        QString tip;
        void (LayerList::*signal)();
    };
    const RowAction rowActions[] = {
        {"up", tr("Move the active layer one step up"),
         &LayerList::moveUpRequested},
        {"down", tr("Move the active layer one step down"),
         &LayerList::moveDownRequested},
        {"remove", tr("Remove the active layer"), &LayerList::removeRequested},
    };
    for (const RowAction &action : rowActions) {
        auto *button = new QToolButton(m_actionBar);
        button->setAutoRaise(true);
        button->setIconSize(QSize(16, 16));
        button->setIcon(actionIcon(action.kind));
        button->setToolTip(action.tip);
        connect(button, &QToolButton::clicked, this, action.signal);
        barLayout->addWidget(button);
    }
    m_actionBar->hide();
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this,
            &LayerList::positionActionBar);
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
    positionActionBar();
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
        emit contextMenuRequested(index.row(), event->globalPos());
        return;
    }
    QTreeView::contextMenuEvent(event);
}

void LayerList::resizeEvent(QResizeEvent *event)
{
    QTreeView::resizeEvent(event);
    positionActionBar();
}

void LayerList::positionActionBar()
{
    const QModelIndex current = selectionModel()->currentIndex();
    if (!current.isValid()) {
        m_actionBar->hide();
        return;
    }
    QRect row = visualRect(current);
    for (int column = 1; column < m_model->columnCount(); ++column) {
        row |= visualRect(current.siblingAtColumn(column));
    }
    m_actionBar->adjustSize();
    // The row can be wider (and scrolled) than the viewport: keep the bar
    // pinned inside the visible area.
    const int maxX = viewport()->width() - m_actionBar->width() - 2;
    const int x = std::min(row.right() + 1 - m_actionBar->width() - 2, maxX);
    if (row.isEmpty() || row.bottom() < 0
        || row.top() > viewport()->height() || x < row.left() + 4) {
        m_actionBar->hide();
        return;
    }
    const int y = std::clamp(
        row.top() + (row.height() - m_actionBar->height()) / 2, 0,
        viewport()->height() - m_actionBar->height());
    m_actionBar->move(x, y);
    m_actionBar->show();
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