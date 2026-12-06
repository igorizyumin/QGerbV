// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file LayerList.h
    \brief The layer list widget: visibility toggle, color swatch, name and
    modification columns; drag-reorderable; single selection = active layer.
    Replaces the GtkTreeView built in interface.c:1615-1680. */

#ifndef LAYERLIST_H
#define LAYERLIST_H

#include <QTreeView>

#include <gerbv.h>

class QStandardItemModel;

class LayerList : public QTreeView
{
    Q_OBJECT
public:
    explicit LayerList(QWidget *parent = nullptr);

    /// Rebuild the model from the project (safe to call any time).
    void reload(gerbv_project_t *project);

    [[nodiscard]] int activeRow() const;

    /// Persist the current column widths; called from MainWindow::storeSettings.
    void saveColumnWidths();

signals:
    void activeLayerChanged(int index);
    void colorRequested(int index);
    void contextMenuRequested(int index, const QPoint &globalPos);
    void visibilityToggled(int index);
    void moveUpRequested();
    void moveDownRequested();
    void removeRequested();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void itemCheckChanged(const QModelIndex &index);

private:
    void positionActionBar();
    bool restoreColumnWidths();

    QStandardItemModel *m_model = nullptr;
    gerbv_project_t *m_project = nullptr;
    bool m_updating = false;
    QWidget *m_actionBar = nullptr;
    bool m_columnsRestored = false;
};

#endif // LAYERLIST_H