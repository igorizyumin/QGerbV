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

/** \file BoardView.h
    \brief Widget that renders the gerbv project with cairo and handles
    zoom/pan/selection/measure interaction, replacing the old GtkDrawingArea
    and the interaction half of callbacks.c. */

#ifndef BOARDVIEW_H
#define BOARDVIEW_H

#include <QImage>
#include <QWidget>

#include "Units.h"

#include <gerbv.h>

/** Viewport widget: owns the on-screen render of \c gerbv_project_t.
 *
 *  Rendering goes through the core's cairo path
 *  (gerbv_render_all_layers_to_cairo_target), exactly like PNG export,
 *  into a QImage that is blitted in paintEvent(). Zoom/pan state lives in
 *  gerbv_render_info_t, mirroring the old screenRenderInfo global; object
 *  selection lives in a gerbv_selection_info_t, mirroring screen.selectionInfo.
 */
class BoardView : public QWidget
{
    Q_OBJECT
public:
    /// Interaction tools, mirroring the old gerbv_tool_t.
    enum class Tool { Pointer, Pan, Zoom, Measure };
    /// Drag state machine, mirroring the old gerbv_state_t.
    enum class ViewState { Normal, Panning, ZoomOutline, Measuring, SelectionDrag };

    explicit BoardView(gerbv_project_t &project, QWidget *parent = nullptr);
    [[nodiscard]] const gerbv_render_info_t &renderInfo() const
    {
        return m_renderInfo;
    }

    /// Layer index the pointer tools act on (the "active layer").
    void setActiveLayer(int index);
    /// Unit used for the measured-distance status text.
    void setDisplayUnit(DisplayUnit unit);

    /// Drop the selection entries on the layer at @a index and shift the
    /// entries on later layers down — call right before
    /// gerbv_project::unload_layer(index).  Emits selectionChanged().
    void removeSelectionOfLayer(int index);

    /// Remap every selection entry through the slot rotation that moves the
    /// layer at @a from to @a to — the selection-side mirror of
    /// gerbv_project::change_layer_order().  Emits selectionChanged().
    void remapSelectionLayers(int from, int to);

    /// Selection state (read by menus; mutated by the view's interactions).
    [[nodiscard]] gerbv_selection_info_t &selection() { return m_selection; }

    /// Delete the selected (visible-layer) objects; returns the count.
    int deleteSelectedObjects();

    /// Viewport (logical px) position of a board point; used by overlays.
    [[nodiscard]] QPointF boardToViewport(double boardX, double boardY) const;
    /// Board coordinates under a viewport position.
    [[nodiscard]] QPointF viewportToBoard(const QPointF &viewportPos) const;

public slots:
    void zoomIn();
    void zoomOut();
    void zoomToFit();
    /// Zoom anchored at a viewport position (wheel / tool clicks).
    void zoomAtViewport(const QPointF &viewportPos, double factor);
    /// Render type: GERBV_RENDER_TYPE_CAIRO_NORMAL or _CAIRO_HIGH_QUALITY
    void setRenderType(int renderType);
    void setTool(Tool tool);
    [[nodiscard]] Tool tool() const { return m_tool; }
    /// Toggle the cross drawn on drill holes (old View menu check).
    void setCrossOnDrillHoles(bool on)
    {
        m_renderInfo.show_cross_on_drill_holes = on;
        renderToImage();
    }
    /// Move the view origin (scrollbar pan), board inches.
    void setLowerLeft(double x, double y);
    /// Re-render without changing the view state.
    void refresh();

signals:
    /// Board coordinates (inches) under the cursor; (NAN, NAN) when none.
    void boardPositionChanged(double x, double y);
    /// Emitted after every view change (zoom/pan/render) so rulers and
    /// scrollbars can resync.
    void viewChanged();
    /// Status-bar message (selection counts, measured distances).
    void statusMessage(const QString &text);
    /// Right click with a non-empty selection: show the edit popup menu.
    void contextMenuRequested(const QPoint &globalPos);
    /// Emitted whenever the selection set changes.
    void selectionChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void renderToImage();
    void updateCursor();
    void rebuildSelectionOverlay();
    void findSelection(int action, bool box, const QPointF &corner1,
                       const QPointF &corner2);
    /// Run one hit-test render pass over all visible layers, recording
    /// hits into @a selInfo — shared by findSelection() and the
    /// point-click cycle collector.
    void runHitTestPass(gerbv_selection_info_t &selInfo, draw_mode mode) const;
    /// All hit-test candidates at a viewport point, in draw order
    /// (topmost object last); empty when nothing visible is there.
    [[nodiscard]] std::vector<gerbv_selection_item_t>
    collectSelectionItems(const QPointF &pos) const;
    /// Bare point click: select exactly one object — the topmost hit, or
    /// on a repeated click at the same spot the next one down the stack,
    /// wrapping back to the top once the last is selected.
    void cyclePointSelection(const QPointF &pos);
    /// Drop the point-click cycle state; called whenever the selection is
    /// replaced by something other than a cycling click, or when layer
    /// indices shift (removal/reorder) or the selected objects die.
    void resetSelectionCycle();
    void clearSelection(bool silent = false);
    void applyZoomOutline(const QPointF &endPos);
    QString measuredDistanceText() const;

    gerbv_project_t &m_project;
    gerbv_render_info_t m_renderInfo {};
    QImage m_image;
    /// White 85% overlay of the selected objects, rebuilt with the view.
    QImage m_selectionOverlay;
    bool m_selectionOverlayValid = false;
    bool m_autoFit = true;
    Tool m_tool = Tool::Pointer;
    ViewState m_state = ViewState::Normal;
    QPoint m_lastMousePos;
    bool m_panning = false;
    QPointF m_dragStart;
    QPointF m_dragCurrent;
    bool m_centeredZoom = false;
    QPointF m_measureStart;
    QPointF m_measureEnd;
    bool m_hasMeasure = false;
    gerbv_selection_info_t m_selection {};
    /// Point-click cycling state: the device-px anchor of the active
    /// cycle, the hit stack at it (draw order, topmost last) and the index
    /// of the selected candidate (-1 when no cycle is active).
    QPointF m_cycleAnchor;
    std::vector<gerbv_selection_item_t> m_cycleCandidates;
    int m_cycleIndex = -1;
    int m_activeLayer = -1;
    DisplayUnit m_unit = DisplayUnit::Mils;
};

#endif // BOARDVIEW_H