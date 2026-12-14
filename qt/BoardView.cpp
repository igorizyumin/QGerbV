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

/** \file BoardView.cpp
    \brief Implementation of the cairo-backed board viewport with selection
    and measure interaction. */

#include "BoardView.h"

#include <cairo.h>
#include <cstdint>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QShowEvent>
#include <QWheelEvent>

#include "draw.h"
#include "selection.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <print>
using enum draw_mode;
using enum gerbv_render_types_t;
using enum gerbv_selection_t;


namespace {
/// Zoom step per wheel notch / Zoom In-Out action, matching the old
/// render_zoom_display() factors (1 + 1/3 and 1 - 1/3).
constexpr double kZoomStep = 4.0 / 3.0;

/// Old zoom_outline_color / dist_measure_color (16-bit) as RGB.
const QColor kOutlineColor(195, 195, 195);
const QColor kMeasureColor(234, 117, 253);

/// Repeated point clicks continue the selection cycle while they stay
/// within this many device pixels of the previous click's anchor.
constexpr double kCycleAnchorThresholdPx = 3.0;

bool sameSelectionItem(const gerbv_selection_item_t &a,
                       const gerbv_selection_item_t &b)
{
    return a.layerIndex == b.layerIndex && a.netIndex == b.netIndex
        && a.blockIndex == b.blockIndex;
}

/// True when two candidate stacks are identical (same triples, same
/// draw order) — the cycle may continue across them.
bool sameSelectionCandidates(
    const std::vector<gerbv_selection_item_t> &a,
    const std::vector<gerbv_selection_item_t> &b)
{
    return a.size() == b.size()
        && std::equal(a.begin(), a.end(), b.begin(), sameSelectionItem);
}
} // namespace

BoardView::BoardView(gerbv_project_t &project, QWidget *parent)
    : QWidget(parent)
    , m_project(project)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(100, 100);

    m_renderInfo.renderType = GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY;
    m_renderInfo.scaleFactorX = 1.0;
    m_renderInfo.scaleFactorY = 1.0;

    renderToImage();
}

void BoardView::setActiveLayer(int index)
{
    m_activeLayer = index;
}

void BoardView::setDisplayUnit(DisplayUnit unit)
{
    m_unit = unit;
}

void BoardView::setRenderType(int renderType)
{
    m_renderInfo.renderType = static_cast<gerbv_render_types_t>(renderType);
    renderToImage();
}

void BoardView::setTool(Tool tool)
{
    m_tool = tool;
    m_state = ViewState::Normal;
    updateCursor();
}

void BoardView::updateCursor()
{
    if (m_panning) {
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    switch (m_tool) {
    case Tool::Pointer:
        unsetCursor();
        break;
    case Tool::Pan:
        setCursor(Qt::OpenHandCursor);
        break;
    case Tool::Zoom:
        setCursor(Qt::SizeFDiagCursor);
        break;
    case Tool::Measure:
        setCursor(Qt::CrossCursor);
        break;
    }
}

void BoardView::renderToImage()
{

    const double dpr = devicePixelRatioF();
    const int pixelWidth = qRound(width() * dpr);
    const int pixelHeight = qRound(height() * dpr);
    if (pixelWidth <= 0 || pixelHeight <= 0) {
        return;
    }

    m_renderInfo.displayWidth = pixelWidth;
    m_renderInfo.displayHeight = pixelHeight;

    // Like the old GTK app: keep the scene fitted to the window until the
    // user zooms or pans themselves.
    if (m_autoFit && m_project.last_loaded >= 0) {
        m_project.zoom_to_fit_display(m_renderInfo);
    }

    if (m_image.size() != QSize(pixelWidth, pixelHeight)
        || m_image.format() != QImage::Format_ARGB32_Premultiplied) {
        m_image = QImage(pixelWidth, pixelHeight,
                         QImage::Format_ARGB32_Premultiplied);
    }

    cairo_surface_t *surface = cairo_image_surface_create_for_data(
        m_image.bits(), CAIRO_FORMAT_ARGB32, pixelWidth, pixelHeight,
        m_image.bytesPerLine());
    cairo_t *cr = cairo_create(surface);
    m_project.render_all_layers_to_cairo_target(cr, m_renderInfo);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);

    rebuildSelectionOverlay();
    update();
    emit viewChanged();
}

void BoardView::rebuildSelectionOverlay()
{
    if (m_image.isNull()
        || selection_length(&m_selection) == 0) {
        m_selectionOverlayValid = false;
        return;
    }

    const int width = m_image.width();
    const int height = m_image.height();
    if (m_selectionOverlay.size() != m_image.size()) {
        m_selectionOverlay = QImage(width, height,
                                    QImage::Format_ARGB32_Premultiplied);
    }
    m_selectionOverlay.fill(Qt::transparent);

    const double pixelWidth = 1.0
        / std::max(m_renderInfo.scaleFactorX, m_renderInfo.scaleFactorY);

    cairo_surface_t *surface = cairo_image_surface_create_for_data(
        m_selectionOverlay.bits(), CAIRO_FORMAT_ARGB32, width, height,
        m_selectionOverlay.bytesPerLine());
    for (int i = m_project.last_loaded; i >= 0; --i) {
        gerbv_fileinfo_t *file = m_project.file[i].get();
        if (!file
            || (!m_project.show_invisible_selection && !file->isVisible)) {
            continue;
        }
        for (unsigned int j = 0; j < selection_length(&m_selection); ++j) {
            const gerbv_selection_item_t item =
                selection_get_item_by_index(&m_selection, j);
            if (item.layerIndex != i) {
                continue;
            }
            // Fresh context per layer, exactly like the legacy GTK
            // render_selection(). gerbv_render_cairo_set_scale_and_translation()
            // composes onto the existing CTM and draw_image_to_cairo_target()
            // leaves its image transform and operator state on the context
            // (its early-return paths even leave the save stack unbalanced),
            // so reusing one context across this loop corrupts every layer's
            // highlight except the first processed one.
            cairo_t *layerCr = cairo_create(surface);
            gerbv_render_cairo_set_scale_and_translation(layerCr,
                                                         m_renderInfo);
            cairo_set_source_rgba(layerCr, 1.0, 1.0, 1.0, 0.85);
            draw_image_to_cairo_target(layerCr, file->image.get(), pixelWidth,
                                       DRAW_SELECTIONS, i, &m_selection,
                                       m_renderInfo, true, file->transform,
                                       true);
            cairo_destroy(layerCr);
            break;
        }
    }

    cairo_surface_destroy(surface);
    m_selectionOverlayValid = true;
}

void BoardView::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    if (m_image.isNull()) {
        const QColor background = QColor::fromRgbF(
            m_project.background.red / double(UINT16_MAX),
            m_project.background.green / double(UINT16_MAX),
            m_project.background.blue / double(UINT16_MAX));
        painter.fillRect(rect(), background);
        return;
    }

    painter.drawImage(QRectF(0, 0, width(), height()), m_image);
    if (m_selectionOverlayValid) {
        painter.drawImage(QRectF(0, 0, width(), height()), m_selectionOverlay);
    }

    if (m_state == ViewState::ZoomOutline) {
        painter.setPen(kOutlineColor);
        painter.setBrush(Qt::NoBrush);
        const QRectF box(m_dragStart, m_dragCurrent);
        painter.drawRect(box.normalized());
    }

    if (m_hasMeasure) {
        painter.setPen(kMeasureColor);
        const QPointF start = boardToViewport(m_measureStart.x(),
                                              m_measureStart.y());
        const QPointF end =
            boardToViewport(m_measureEnd.x(), m_measureEnd.y());
        painter.drawLine(start, end);
        painter.drawLine(start + QPointF(-4, 0), start + QPointF(4, 0));
        painter.drawLine(start + QPointF(0, -4), start + QPointF(0, 4));
        painter.drawLine(end + QPointF(-4, 0), end + QPointF(4, 0));
        painter.drawLine(end + QPointF(0, -4), end + QPointF(0, 4));
    }
}

void BoardView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // First moment we have a real size and are visible: do the initial
    // zoom-to-fit here (the GTK app fitted on its first configure event).
    renderToImage();
}

void BoardView::resizeEvent(QResizeEvent * /*event*/)
{
    renderToImage();
}

QPointF BoardView::viewportToBoard(const QPointF &viewportPos) const
{
    // Same mapping as the old callbacks_screen2board(): viewport pixels
    // (y down from top) to board inches.
    const double dpr = devicePixelRatioF();
    const double x = viewportPos.x() * dpr;
    const double y = viewportPos.y() * dpr;
    return {m_renderInfo.lowerLeftX + x / m_renderInfo.scaleFactorX,
            m_renderInfo.lowerLeftY
                + (m_renderInfo.displayHeight - y) / m_renderInfo.scaleFactorY};
}

QPointF BoardView::boardToViewport(double boardX, double boardY) const
{
    const double dpr = devicePixelRatioF();
    const double x = (boardX - m_renderInfo.lowerLeftX) * m_renderInfo.scaleFactorX;
    const double y = m_renderInfo.displayHeight
                     - (boardY - m_renderInfo.lowerLeftY) * m_renderInfo.scaleFactorY;
    return {x / dpr, y / dpr};
}

void BoardView::zoomAtViewport(const QPointF &viewportPos, double factor)
{
    m_autoFit = false;
    const QPointF anchor = viewportToBoard(viewportPos);

    const double newScale = std::clamp(
        m_renderInfo.scaleFactorX * factor,
        static_cast<double>(GERBV_SCALE_MIN),
        static_cast<double>(GERBV_SCALE_MAX));
    if (newScale == m_renderInfo.scaleFactorX) {
        return;
    }
    m_renderInfo.scaleFactorX = newScale;
    m_renderInfo.scaleFactorY = newScale;

    // Keep the board point under the anchor fixed (old ZOOM_*_CMOUSE math).
    const double dpr = devicePixelRatioF();
    const double x = viewportPos.x() * dpr;
    const double y = viewportPos.y() * dpr;
    m_renderInfo.lowerLeftX = anchor.x() - x / m_renderInfo.scaleFactorX;
    m_renderInfo.lowerLeftY
        = anchor.y() - (m_renderInfo.displayHeight - y) / m_renderInfo.scaleFactorY;

    renderToImage();
}

void BoardView::zoomIn()
{
    zoomAtViewport(QPointF(width() / 2.0, height() / 2.0), kZoomStep);
}

void BoardView::zoomOut()
{
    zoomAtViewport(QPointF(width() / 2.0, height() / 2.0), 1.0 / kZoomStep);
}

void BoardView::zoomToFit()
{
    m_autoFit = true;
    const double dpr = devicePixelRatioF();
    m_renderInfo.displayWidth = qRound(width() * dpr);
    m_renderInfo.displayHeight = qRound(height() * dpr);
    m_project.zoom_to_fit_display(m_renderInfo);
    renderToImage();
}

void BoardView::applyZoomOutline(const QPointF &endPos)
{
    // Port of render_calculate_zoom_from_outline(): zoom so the dragged
    // rectangle fills the viewport, keeping its center fixed.
    double x1 = std::min(m_dragStart.x(), endPos.x());
    double y1 = std::min(m_dragStart.y(), endPos.y());
    const double x2 = std::max(m_dragStart.x(), endPos.x());
    const double y2 = std::max(m_dragStart.y(), endPos.y());
    double dx = x2 - x1;
    double dy = y2 - y1;

    if (dx < 4 || dy < 4) {
        return;
    }

    if (m_centeredZoom) {
        x1 -= dx;
        y1 -= dy;
        dx *= 2;
        dy *= 2;
    }

    const QPointF center = viewportToBoard(QPointF(x1 + dx / 2.0, y1 + dy / 2.0));
    const double dpr = devicePixelRatioF();
    const double scale = std::min(
        (m_renderInfo.displayWidth) / (dx * dpr),
        (m_renderInfo.displayHeight) / (dy * dpr));

    // Same bounds as zoomAtViewport(): clamp the minimum as well.
    m_renderInfo.scaleFactorX = std::clamp(
        m_renderInfo.scaleFactorX * scale,
        static_cast<double>(GERBV_SCALE_MIN),
        static_cast<double>(GERBV_SCALE_MAX));
    m_renderInfo.scaleFactorY = m_renderInfo.scaleFactorX;
    m_renderInfo.lowerLeftX =
        center.x() - m_renderInfo.displayWidth / 2.0 / m_renderInfo.scaleFactorX;
    m_renderInfo.lowerLeftY =
        center.y() - m_renderInfo.displayHeight / 2.0 / m_renderInfo.scaleFactorY;
    m_autoFit = false;
    renderToImage();
}

void BoardView::clearSelection(bool silent)
{
    // Any explicit clear also ends the point-click cycle.
    resetSelectionCycle();
    selection_clear(&m_selection);
    m_selectionOverlayValid = false;
    update();
    emit selectionChanged();
    if (!silent) {
        emit statusMessage(tr("No object selected."));
    }
}

int BoardView::deleteSelectedObjects()
{
    int deleted = 0;
    for (unsigned int i = 0; i < selection_length(&m_selection);) {
        const gerbv_selection_item_t item =
            selection_get_item_by_index(&m_selection, i);
        const std::optional<gerbv_selection_item_location> loc =
            gerbv_selection_locate(m_project, item);
        // Preserve currently invisible selection from deletion.
        if (!loc || !loc->file->isVisible) {
            ++i;
            continue;
        }
        loc->file->layer_dirty = true;
        selection_clear_item_by_index(&m_selection, i);
        gerbv_net_mark_deleted(*loc->netlist, loc->index);
        ++deleted;
    }
    if (deleted > 0) {
        // The selected objects (and with them any active cycle) are gone.
        resetSelectionCycle();
        m_selectionOverlayValid = false;
        renderToImage();
    }
    emit selectionChanged();
    return deleted;
}

void BoardView::removeSelectionOfLayer(int index)
{
    // Layer indices shift at @a index: the cached cycle is stale.
    resetSelectionCycle();
    selection_remove_layer(m_selection, index);
    m_selectionOverlayValid = false;
    update();
    emit selectionChanged();
}

void BoardView::remapSelectionLayers(int from, int to)
{
    // Layer indices shift: the cached cycle is stale.
    resetSelectionCycle();
    selection_rotate_layers(m_selection, from, to);
    m_selectionOverlayValid = false;
    update();
    emit selectionChanged();
}

void BoardView::findSelection(int action, bool box, const QPointF &corner1,
                              const QPointF &corner2)
{
    if (m_project.last_loaded < 0) {
        clearSelection();
        return;
    }

    // Box / add / toggle selections replace the selection wholesale: the
    // point-click cycle does not apply to them and is dropped.
    resetSelectionCycle();

    if (action == SELECTION_REPLACE) {
        selection_clear(&m_selection);
    }

    const double dpr = devicePixelRatioF();
    m_selection.type = box ? GERBV_SELECTION_DRAG_BOX
                           : GERBV_SELECTION_POINT_CLICK;
    m_selection.lowerLeftX = corner1.x() * dpr;
    m_selection.lowerLeftY = corner1.y() * dpr;
    m_selection.upperRightX = corner2.x() * dpr;
    m_selection.upperRightY = corner2.y() * dpr;

    // Hit-test every rendered layer: objects on any visible layer are
    // selectable, not just the active one.  Hidden layers are not drawn,
    // so they stay unselectable (turn them on to select from them); their
    // existing selection entries survive and the overlay keeps showing
    // them per the show_invisible_selection setting.
    runHitTestPass(
        m_selection,
        action == SELECTION_TOGGLE ? FIND_SELECTIONS_TOGGLE : FIND_SELECTIONS);

    rebuildSelectionOverlay();
    update();
    emit selectionChanged();

    const unsigned int count = selection_length(&m_selection);
    if (qEnvironmentVariableIsSet("GERBV_SELECTION_TRACE")) {
        std::print(std::cerr, "  find: action={} post={} active={}",
                   int(action), int(count), m_activeLayer);
        for (int i = 0; i <= m_project.last_loaded; ++i) {
            int n = 0;
            for (unsigned int k = 0; k < count; ++k) {
                n += selection_get_item_by_index(&m_selection, k).layerIndex
                     == i;
            }
            std::print(std::cerr, " L{}:{}", i, n);
        }
        std::println(std::cerr);
    }
    emit statusMessage(count == 0 ? tr("No object selected.")
                                  : tr("%1 object(s) selected").arg(count));
}

void BoardView::resetSelectionCycle()
{
    m_cycleAnchor = QPointF();
    m_cycleCandidates.clear();
    m_cycleIndex = -1;
}

void BoardView::runHitTestPass(gerbv_selection_info_t &selInfo,
                               draw_mode mode) const
{
    // FIND modes only hit-test; the cairo target is never painted, so a
    // throwaway 1x1 surface is enough (the CTM still has to be set).  The
    // drawing leaves transform and operator state on the context, so every
    // layer gets a fresh context — exactly like the overlay loop above.
    const double pixelWidth = 1.0
        / std::max(m_renderInfo.scaleFactorX, m_renderInfo.scaleFactorY);
    cairo_surface_t *surface =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    for (int i = 0; i <= m_project.last_loaded; ++i) {
        gerbv_fileinfo_t *file = m_project.file[i].get();
        if (!file || !file->image || !file->isVisible) {
            continue;
        }
        cairo_t *cr = cairo_create(surface);
        gerbv_render_cairo_set_scale_and_translation(cr, m_renderInfo);
        draw_image_to_cairo_target(
            cr, file->image.get(), pixelWidth, mode, i, &selInfo,
            m_renderInfo, true, file->transform, true);
        cairo_destroy(cr);
    }
    cairo_surface_destroy(surface);
}

std::vector<gerbv_selection_item_t>
BoardView::collectSelectionItems(const QPointF &pos) const
{
    std::vector<gerbv_selection_item_t> candidates;
    if (m_project.last_loaded < 0) {
        return candidates;
    }
    // Scratch selection info: only the hit geometry (the point and its
    // type) matters here; the collector takes the hits instead of the
    // selection buffer.
    gerbv_selection_info_t probe {};
    probe.type = GERBV_SELECTION_POINT_CLICK;
    const double dpr = devicePixelRatioF();
    probe.lowerLeftX = pos.x() * dpr;
    probe.lowerLeftY = pos.y() * dpr;
    probe.upperRightX = pos.x() * dpr;
    probe.upperRightY = pos.y() * dpr;
    probe.hitCollector = &candidates;
    runHitTestPass(probe, FIND_SELECTIONS_COLLECT);
    return candidates;
}

void BoardView::cyclePointSelection(const QPointF &pos)
{
    // Bare point click: hit-test the whole stack at this spot, then select
    // exactly one object from it.
    const std::vector<gerbv_selection_item_t> candidates =
        collectSelectionItems(pos);
    if (candidates.empty()) {
        // Empty spot: clear the selection (clearSelection() also ends the
        // cycle) — the pre-existing empty-click behaviour.
        clearSelection();
        return;
    }

    const double dpr = devicePixelRatioF();
    const QPointF anchor(pos.x() * dpr, pos.y() * dpr);
    const bool sameSpot = m_cycleIndex >= 0
        && std::abs(anchor.x() - m_cycleAnchor.x())
               <= kCycleAnchorThresholdPx
        && std::abs(anchor.y() - m_cycleAnchor.y())
               <= kCycleAnchorThresholdPx
        && sameSelectionCandidates(candidates, m_cycleCandidates);

    // Candidates come back in draw order, so the topmost object is the
    // LAST entry: a fresh cycle starts there, a repeated click at the same
    // spot steps one down and wraps around once the bottom is reached.
    if (sameSpot) {
        // Step DOWN the stack (candidates ascend in draw order) and wrap
        // from the bottom object back to the topmost one.
        m_cycleIndex = (m_cycleIndex + static_cast<int>(candidates.size()) - 1)
                       % static_cast<int>(candidates.size());
    } else {
        m_cycleAnchor = anchor;
        m_cycleCandidates = candidates;
        m_cycleIndex = static_cast<int>(candidates.size()) - 1;
    }

    // Select exactly the cycled candidate, replacing whatever was
    // selected before (the click "deselects" the previous object).
    selection_clear(&m_selection);
    m_selection.type = GERBV_SELECTION_POINT_CLICK;
    m_selection.lowerLeftX = anchor.x();
    m_selection.lowerLeftY = anchor.y();
    m_selection.upperRightX = anchor.x();
    m_selection.upperRightY = anchor.y();
    selection_add_item(
        &m_selection,
        m_cycleCandidates[static_cast<size_t>(m_cycleIndex)]);

    rebuildSelectionOverlay();
    update();
    emit selectionChanged();

    if (qEnvironmentVariableIsSet("GERBV_SELECTION_TRACE")) {
        const gerbv_selection_item_t &item =
            m_cycleCandidates[static_cast<size_t>(m_cycleIndex)];
        std::print(std::cerr,
                   "  cycle: candidates={} index={} selected={},{},{}",
                   candidates.size(), m_cycleIndex, item.layerIndex,
                   item.netIndex, item.blockIndex);
        std::println(std::cerr);
    }
    emit statusMessage(tr("%1 object(s) selected")
                           .arg(selection_length(&m_selection)));
}

QString BoardView::measuredDistanceText() const
{
    const double dx = m_measureEnd.x() - m_measureStart.x();
    const double dy = m_measureEnd.y() - m_measureStart.y();
    const double distance = std::hypot(dx, dy);
    switch (m_unit) {
    case DisplayUnit::Mils:
        return QStringLiteral("Measured distance: %1 mils (%2 x, %3 y)")
            .arg(toDisplay(distance, m_unit), 8, 'f', 2)
            .arg(toDisplay(dx, m_unit), 8, 'f', 2)
            .arg(toDisplay(dy, m_unit), 8, 'f', 2);
    case DisplayUnit::Mm:
        return QStringLiteral("Measured distance: %1 mm (%2 x, %3 y)")
            .arg(toDisplay(distance, m_unit), 8, 'f', 3)
            .arg(toDisplay(dx, m_unit), 8, 'f', 3)
            .arg(toDisplay(dy, m_unit), 8, 'f', 3);
    case DisplayUnit::Inches:
        return QStringLiteral("Measured distance: %1 in (%2 x, %3 y)")
            .arg(distance, 4, 'f', 5)
            .arg(dx, 4, 'f', 5)
            .arg(dy, 4, 'f', 5);
    }
    return QString();
}

void BoardView::wheelEvent(QWheelEvent *event)
{
    const double steps = event->angleDelta().y() / 120.0;
    if (steps == 0.0) {
        return;
    }
    zoomAtViewport(event->position(), std::pow(kZoomStep, steps));
    event->accept();
}

void BoardView::mousePressEvent(QMouseEvent *event)
{
    setFocus();
    if (event->button() == Qt::MiddleButton) {
        m_panning = true;
        m_state = ViewState::Panning;
        m_lastMousePos = event->position().toPoint();
        updateCursor();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        switch (m_tool) {
        case Tool::Pan:
            m_panning = true;
            m_state = ViewState::Panning;
            m_lastMousePos = event->position().toPoint();
            updateCursor();
            event->accept();
            return;
        case Tool::Zoom:
            m_state = ViewState::ZoomOutline;
            m_centeredZoom =
                event->modifiers() != Qt::NoModifier;
            m_dragStart = m_dragCurrent = event->position();
            update();
            event->accept();
            return;
        case Tool::Measure:
            m_state = ViewState::Measuring;
            m_measureStart = m_measureEnd = viewportToBoard(event->position());
            m_hasMeasure = true;
            update();
            event->accept();
            return;
        case Tool::Pointer:
            m_state = ViewState::SelectionDrag;
            m_dragStart = m_dragCurrent = event->position();
            event->accept();
            return;
        }
    }

    if (event->button() == Qt::RightButton) {
        if (m_tool == Tool::Pointer) {
            if (selection_length(&m_selection) == 0) {
                // Select the topmost object under the cursor (the
                // selection is empty, so this always starts a fresh
                // cycle); the next right click then acts on it via the
                // context menu.
                cyclePointSelection(event->position());
            } else {
                emit statusMessage(
                    tr("%1 object(s) selected")
                        .arg(selection_length(&m_selection)));
                emit contextMenuRequested(event->globalPos());
            }
        } else {
            m_state = ViewState::ZoomOutline;
            m_centeredZoom = event->modifiers() == Qt::ShiftModifier;
            m_dragStart = m_dragCurrent = event->position();
            update();
        }
        event->accept();
        return;
    }

    QWidget::mousePressEvent(event);
}

void BoardView::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF board = viewportToBoard(event->position());
    emit boardPositionChanged(board.x(), board.y());

    if (m_panning) {
        const QPoint delta = event->position().toPoint() - m_lastMousePos;
        m_lastMousePos = event->position().toPoint();
        const double dpr = devicePixelRatioF();
        // Same as the old IN_MOVE pan: drag moves the view with the cursor.
        m_renderInfo.lowerLeftX -= delta.x() * dpr / m_renderInfo.scaleFactorX;
        m_renderInfo.lowerLeftY += delta.y() * dpr / m_renderInfo.scaleFactorY;
        renderToImage();
        event->accept();
        return;
    }

    switch (m_state) {
    case ViewState::ZoomOutline:
        m_dragCurrent = event->position();
        update();
        event->accept();
        return;
    case ViewState::Measuring:
        m_measureEnd = board;
        emit statusMessage(measuredDistanceText());
        update();
        event->accept();
        return;
    case ViewState::SelectionDrag:
        m_dragCurrent = event->position();
        event->accept();
        return;
    default:
        break;
    }
    QWidget::mouseMoveEvent(event);
}

void BoardView::mouseReleaseEvent(QMouseEvent *event)
{
    if ((event->button() == Qt::MiddleButton
         || event->button() == Qt::LeftButton)
        && m_panning) {
        m_panning = false;
        m_state = ViewState::Normal;
        updateCursor();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton) {
        switch (m_state) {
        case ViewState::ZoomOutline: {
            if (event->modifiers() == Qt::ShiftModifier) {
                zoomAtViewport(event->position(), 1.0 / kZoomStep);
            } else {
                const double dx = std::abs(event->position().x() - m_dragStart.x());
                const double dy = std::abs(event->position().y() - m_dragStart.y());
                if (dx < 4 || dy < 4) {
                    zoomAtViewport(event->position(), kZoomStep);
                } else {
                    applyZoomOutline(event->position());
                }
            }
            m_state = ViewState::Normal;
            update();
            event->accept();
            return;
        }
        case ViewState::SelectionDrag: {
            const double dx = std::abs(event->position().x() - m_dragStart.x());
            const double dy = std::abs(event->position().y() - m_dragStart.y());
            int action = SELECTION_REPLACE;
            if (event->modifiers() & (Qt::ShiftModifier | Qt::AltModifier)) {
                action = SELECTION_ADD;
            } else if (event->modifiers() & (Qt::ControlModifier
                                             | Qt::MetaModifier)) {
                // macOS delivers control-click as a secondary (right)
                // click, so the toggle gesture needs Meta/Cmd there.
                action = SELECTION_TOGGLE;
            }
            if (qEnvironmentVariableIsSet("GERBV_SELECTION_TRACE")) {
                std::println(std::cerr,
                             "input: pos={} mods={} active={} pre={}",
                             qUtf8Printable(QString::number(event->position().x())
                                            + ","
                                            + QString::number(event->position().y())),
                             int(event->modifiers()), m_activeLayer,
                             int(selection_length(&m_selection)));
            }
            if (dx < 5 && dy < 5) {
                if (action == SELECTION_REPLACE) {
                    // Bare point click: exactly one object, cycling
                    // through the stack on repeated clicks at the same
                    // spot.
                    cyclePointSelection(event->position());
                } else {
                    findSelection(action, false, event->position(),
                                  event->position());
                }
            } else {
                findSelection(action, true, m_dragStart, event->position());
            }
            m_state = ViewState::Normal;
            event->accept();
            return;
        }
        case ViewState::Measuring:
            m_state = ViewState::Normal;
            event->accept();
            return;
        default:
            break;
        }
    }

    QWidget::mouseReleaseEvent(event);
}

void BoardView::leaveEvent(QEvent *event)
{
    emit boardPositionChanged(std::nan(""), std::nan(""));
    QWidget::leaveEvent(event);
}

void BoardView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        // Old window key press: clear selection with the pointer tool and
        // always abort whatever drag state we are in.
        if (m_tool == Tool::Pointer && selection_length(&m_selection) != 0) {
            clearSelection();
        }
        m_state = ViewState::Normal;
        m_hasMeasure = false;
        update();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void BoardView::setLowerLeft(double x, double y)
{
    m_autoFit = false;
    m_renderInfo.lowerLeftX = x;
    m_renderInfo.lowerLeftY = y;
    renderToImage();
}

void BoardView::refresh()
{
    renderToImage();
}