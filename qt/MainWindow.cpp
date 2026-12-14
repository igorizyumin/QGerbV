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

/** \file MainWindow.cpp
    \brief Implementation of the main window. */

#include "MainWindow.h"
#include <cstdint>

#include "AnalyzeDialog.h"
#include "BoardView.h"
#include "ExportDialog.h"
#include "FormatDialog.h"
#include "common.h"
#include "ObjectReport.h"
#include "ProjectFile.h"
#include "selection.h"
#include "LayerList.h"
#include "LogHub.h"
#include "MessagesPane.h"
#include "ObjectInspector.h"
#include "RulerWidget.h"

#include "icons.h"

#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <ctime>
#include <functional>
using enum gerbv_layertype_t;
using enum gerbv_render_types_t;

namespace {

QIcon iconToQIcon(const icon &raw)
{
    const QImage image(raw.data, raw.width, raw.height, raw.rowstride,
                       QImage::Format_RGBA8888);
    return QIcon(QPixmap::fromImage(image.copy()));
}

/// Small drawn glyphs for the zoom toolbar buttons (GTK used stock images).
QIcon zoomGlyphIcon(const QString &kind)
{
    QPixmap pixmap(22, 22);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    QPen pen(QColor(70, 70, 70));
    pen.setWidthF(2.0);
    painter.setPen(pen);
    if (kind == QStringLiteral("fit")) {
        painter.drawRoundedRect(3, 4, 16, 14, 2, 2);
    } else {
        painter.drawEllipse(3, 3, 12, 12);
        painter.drawLine(14, 14, 20, 20);
        if (kind == QStringLiteral("in")) {
            painter.drawLine(9, 6, 9, 12);
            painter.drawLine(6, 9, 12, 9);
        } else {
            painter.drawLine(6, 9, 12, 9);
        }
    }
    return QIcon(pixmap);
}

/// Small drawn glyphs for the file toolbar buttons, same style as the zoom glyphs.
QIcon fileGlyphIcon(const QString &kind)
{
    QPixmap pixmap(22, 22);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    QPen pen(QColor(70, 70, 70));
    pen.setWidthF(2.0);
    painter.setPen(pen);
    if (kind == QStringLiteral("new")) {
        // Page with a folded corner and a plus sign.
        painter.drawLine(5, 3, 13, 3);
        painter.drawLine(13, 3, 17, 7);
        painter.drawLine(17, 7, 17, 19);
        painter.drawLine(17, 19, 5, 19);
        painter.drawLine(5, 19, 5, 3);
        painter.drawLine(13, 3, 13, 7);
        painter.drawLine(13, 7, 17, 7);
        painter.drawLine(11, 10, 11, 16);
        painter.drawLine(8, 13, 14, 13);
    } else if (kind == QStringLiteral("open")) {
        // Open folder: back with tab plus the tilted front flap.
        painter.drawLine(3, 16, 3, 5);
        painter.drawLine(3, 5, 8, 5);
        painter.drawLine(8, 5, 10, 7);
        painter.drawLine(10, 7, 17, 7);
        painter.drawLine(17, 7, 17, 10);
        painter.drawLine(3, 16, 5, 10);
        painter.drawLine(5, 10, 20, 10);
        painter.drawLine(20, 10, 19, 16);
        painter.drawLine(3, 16, 19, 16);
    } else {
        // Revert: circular reload arrow.
        painter.drawArc(4, 4, 14, 14, 90 * 16, 270 * 16);
        painter.drawLine(18, 9, 15, 12);
        painter.drawLine(18, 9, 21, 12);
    }
    return QIcon(pixmap);
}

QColor layerColorToQColor(const gerbv_color_t &color, uint16_t alpha)
{
    return QColor(qBound(0, color.red * 255 / UINT16_MAX, 255),
                  qBound(0, color.green * 255 / UINT16_MAX, 255),
                  qBound(0, color.blue * 255 / UINT16_MAX, 255),
                  qBound(0, alpha * 255 / UINT16_MAX, 255));
}

gerbv_color_t qColorToLayerColor(const QColor &color)
{
    return gerbv_color_t {static_cast<uint16_t>(color.red() * 257),
                          static_cast<uint16_t>(color.green() * 257),
                          static_cast<uint16_t>(color.blue() * 257)};
}

/// Suggested export name like visible_file_name(): first visible layer name,
/// or "untitled" when several (or none) are visible.
QString suggestedExportName(const gerbv_project_t &project,
                            const QString &extension)
{
    int count = 0;
    QString name;
    for (int i = 0; i <= project.last_loaded; ++i) {
        gerbv_fileinfo_t *file = project.file[i].get();
        if (file && file->isVisible) {
            if (count == 0) {
                name = QString::fromUtf8(file->name.c_str());
            }
            ++count;
        }
    }
    if (count != 1) {
        return QStringLiteral("untitled") + extension;
    }
    return name + extension;
}

} // namespace

MainWindow::MainWindow(gerbv_project_t &project,
                       QWidget *parent, const QSize &initialSize,
                       bool projectLoadedFromFile)
    : QMainWindow(parent)
    , m_project(project)
    , m_initialSize(initialSize)
    , m_projectLoadedFromFile(projectLoadedFromFile)
{
    setAcceptDrops(true);

    createViewArea();
    createDocks();

    auto *right = new QWidget(this);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(4, 4, 4, 4);
    auto *grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->addWidget(m_hRuler, 0, 1);
    grid->addWidget(m_vRuler, 1, 0);
    grid->addWidget(m_view, 1, 1);
    grid->addWidget(m_vScroll, 1, 2);
    grid->addWidget(m_hScroll, 2, 1);
    rightLayout->addLayout(grid);

    setCentralWidget(right);

    createStatusBar();
    createMenus();
    createToolBar();

    connect(m_view, &BoardView::boardPositionChanged, this,
            &MainWindow::showBoardPosition);
    connect(m_view, &BoardView::viewChanged, this, &MainWindow::viewChanged);
    connect(m_hScroll, &QScrollBar::valueChanged, this,
            &MainWindow::horizontalScrolled);
    connect(m_vScroll, &QScrollBar::valueChanged, this,
            &MainWindow::verticalScrolled);
    connect(&LogHub::instance(), &LogHub::messageLogged, this,
            &MainWindow::logMessage);
    connect(m_layerList, &LayerList::colorRequested, this,
            &MainWindow::layerColorRequested);
    connect(m_layerList, &LayerList::contextMenuRequested, this,
            &MainWindow::layerContextMenu);
    connect(m_layerList, &LayerList::activeLayerChanged, this,
            &MainWindow::activeLayerChanged);
    connect(m_view, &BoardView::statusMessage, this, [this](const QString &text) {
        m_statusRight->setText(text);
    });
    connect(m_view, &BoardView::selectionChanged, this,
            &MainWindow::updateAlignPossibility);
    connect(m_view, &BoardView::selectionChanged, this,
            &MainWindow::updateInspector);
    connect(m_view, &BoardView::contextMenuRequested, this,
            [this](const QPoint &pos) {
                if (m_editMenu) {
                    m_editMenu->exec(pos);
                }
            });
    connect(m_layerList, &LayerList::visibilityToggled, this,
            [this](int) {
                // Deferred: refreshLayers() resets the model; doing that
                // inside the itemChanged/dataChanged emission chain frees the
                // item Qt is still emitting (segfault in indexFromItem()).
                QMetaObject::invokeMethod(this, [this] { refreshLayers(); },
                                          Qt::QueuedConnection);
            });
    connect(m_layerList, &LayerList::layerReorderRequested, this,
            [this](const QList<gerbv_fileinfo_t *> &files) {
                applyLayerOrder(files);
            });
    connect(m_layerList, &LayerList::layersReordered, this,
            [this](int, int) {
                // The realization (applyLayerOrder) already remapped the
                // BoardView selection per step; only the re-render in the
                // new z-order is left.
                m_view->refresh();
            });
    // The layer menu's grayout follows the layer-list selection size.
    connect(m_layerList->selectionModel(),
            &QItemSelectionModel::selectionChanged, this,
            [this] { updateLayerDependentState(); });

    restoreSettings();
    applyProjectRenderType();
    if (m_initialSize.isValid()) {
        resize(m_initialSize);
    }
    refreshLayers();
    updateTitle();
    setStatusRight(statusHintForTool(BoardView::Tool::Pointer));
}

void MainWindow::applyProjectRenderType()
{
    m_view->setRenderType(m_project.renderType);
    const int index =
        static_cast<gerbv_render_types_t>(m_project.renderType) == GERBV_RENDER_TYPE_CAIRO_NORMAL ? 0 : 1;
    // Block the combo signal: renderComboChanged() persists the settings
    // key, and a project's own renderType must not become the app-level
    // default. The menu check state is synced directly (setChecked does
    // not emit triggered).
    const QSignalBlocker blocker(m_renderCombo);
    m_renderCombo->setCurrentIndex(index);
    if (m_renderGroup && m_renderGroup->actions().value(index)) {
        m_renderGroup->actions()[index]->setChecked(true);
    }
}

MainWindow::~MainWindow() = default;

void MainWindow::createViewArea()
{
    m_view = new BoardView(m_project, this);
    m_hRuler = new RulerWidget(Qt::Horizontal, this);
    m_vRuler = new RulerWidget(Qt::Vertical, this);
    m_hScroll = new QScrollBar(Qt::Horizontal, this);
    m_vScroll = new QScrollBar(Qt::Vertical, this);
    m_hScroll->setSingleStep(10);
    m_vScroll->setSingleStep(10);

    // The view fills the grid cell; rulers and scrollbars keep fixed
    // thickness on their cross axis.
    m_view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_hRuler->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_vRuler->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    m_hScroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_vScroll->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
}

void MainWindow::createDocks()
{
    auto *layersPage = new QWidget(this);
    auto *layersLayout = new QVBoxLayout(layersPage);
    layersLayout->setContentsMargins(2, 2, 2, 2);

    m_layerList = new LayerList(m_project, layersPage);
    layersLayout->addWidget(m_layerList, 1);

    m_layersDock = new QDockWidget(tr("Layers"), this);
    m_layersDock->setObjectName(QStringLiteral("layersDock"));
    m_layersDock->setWidget(layersPage);
    addDockWidget(Qt::LeftDockWidgetArea, m_layersDock);

    auto *messagesPage = new QWidget(this);
    auto *messagesLayout = new QVBoxLayout(messagesPage);
    messagesLayout->setContentsMargins(2, 2, 2, 2);
    m_messages = new MessagesPane(messagesPage);
    messagesLayout->addWidget(m_messages, 1);
    auto *clearButton = new QPushButton(tr("Clear"), messagesPage);
    clearButton->setToolTip(tr("Clear all messages and accumulated sum"));
    connect(clearButton, &QPushButton::clicked, this,
            &MainWindow::clearMessages);
    messagesLayout->addWidget(clearButton);

    m_messagesDock = new QDockWidget(tr("Messages"), this);
    m_messagesDock->setObjectName(QStringLiteral("messagesDock"));
    m_messagesDock->setWidget(messagesPage);
    addDockWidget(Qt::LeftDockWidgetArea, m_messagesDock);

    m_inspector = new ObjectInspector(m_project, this);
    m_inspectorDock = new QDockWidget(tr("Inspector"), this);
    m_inspectorDock->setObjectName(QStringLiteral("inspectorDock"));
    m_inspectorDock->setWidget(m_inspector);
    addDockWidget(Qt::RightDockWidgetArea, m_inspectorDock);

    resizeDocks({m_layersDock}, {225}, Qt::Horizontal);
    resizeDocks({m_layersDock, m_messagesDock}, {240, 200}, Qt::Vertical);
    resizeDocks({m_inspectorDock}, {240}, Qt::Horizontal);
}

void MainWindow::createStatusBar()
{
    m_statusCoords = new QLabel(this);
    // Monospaced digits: with a proportional font the Y coordinate jumps
    // around whenever the X coordinate changes digit width.
    m_statusCoords->setFont(
        QFontDatabase::systemFont(QFontDatabase::FixedFont));
    // Pin the width to the widest possible mils string, like the GTK app.
    QFontMetrics metrics(m_statusCoords->font());
    m_statusCoords->setMinimumWidth(
        metrics.horizontalAdvance(QStringLiteral("    -999999.99     -999999.99")));

    m_unitCombo = new QComboBox(this);
    m_unitCombo->addItem(tr("mil"));
    m_unitCombo->addItem(tr("mm"));
    m_unitCombo->addItem(tr("in"));
    connect(m_unitCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::unitComboChanged);

    m_statusRight = new QLabel(this);
    m_statusRight->setTextFormat(Qt::RichText);

    statusBar()->addWidget(m_statusCoords);
    statusBar()->addWidget(m_unitCombo);
    statusBar()->addWidget(m_statusRight, 1);
}

QString MainWindow::statusHintForTool(BoardView::Tool tool)
{
    switch (tool) {
    case BoardView::Tool::Pointer:
        return QObject::tr("Click to select objects in the active layer. "
                           "Shift or Option adds, Ctrl (Cmd on macOS) "
                           "toggles. Middle click and drag to pan.");
    case BoardView::Tool::Pan:
        return QObject::tr("Click and drag to pan. Right click and drag to "
                           "zoom.");
    case BoardView::Tool::Zoom:
        return QObject::tr("Click and drag to zoom in. Shift+click to zoom "
                           "out.");
    case BoardView::Tool::Measure:
        return QObject::tr("Click and drag to measure the distance between "
                           "two points. Press Escape to clear the "
                           "measurement.");
    }
    return QString();
}

void MainWindow::createMenus()
{
    auto *fileMenu = menuBar()->addMenu(tr("&File"));

    auto *openAction = fileMenu->addAction(tr("&Open"), this,
                                           &MainWindow::openFilesDialog);
    openAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+O")));
    openAction->setToolTip(tr("Open QGerbV project, Gerber, drill, or "
                              "pick&place files"));

    auto *saveLayerAction = fileMenu->addAction(
        tr("&Save active layer"), this, &MainWindow::saveLayer);
    saveLayerAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+S")));
    saveLayerAction->setToolTip(tr("Save the active layer"));

    auto *saveLayerAsAction = fileMenu->addAction(
        tr("Save active layer &as..."), this, &MainWindow::saveLayerAs);
    saveLayerAsAction->setShortcut(
        QKeySequence(QStringLiteral("Ctrl+Shift+A")));
    saveLayerAsAction->setToolTip(tr("Save the active layer to a new file"));

    auto *revertAction = fileMenu->addAction(tr("Revert all"), this,
                                             &MainWindow::revertAll);
    revertAction->setShortcut(QKeySequence(Qt::Key_F5));
    revertAction->setToolTip(tr("Reload all layers"));

    fileMenu->addSeparator();

    auto *exportMenu = fileMenu->addMenu(tr("&Export"));
    exportMenu->setToolTip(tr("Export to a new format"));
    auto addExport = [&](const QString &label, const QString &tip,
                         std::function<void()> action) {
        QAction *item = exportMenu->addAction(label, this, action);
        item->setToolTip(tip);
        m_layerSensitiveActions.append(item);
        return item;
    };
    addExport(tr("P&NG..."), tr("Export visible layers to a PNG file"),
              [this] { exportRender(gerbvExport::Type::Png); });
    addExport(tr("P&DF..."), tr("Export visible layers to a PDF file"),
              [this] { exportRender(gerbvExport::Type::Pdf); });
    addExport(tr("&SVG..."), tr("Export visible layers to a SVG file"),
              [this] { exportRender(gerbvExport::Type::Svg); });
    addExport(tr("&PostScript..."),
              tr("Export visible layers to a PostScript file"),
              [this] { exportRender(gerbvExport::Type::Ps); });
    addExport(tr("D&XF..."), tr("Export active layer to a DXF file"),
              [this] { exportGeometry(gerbvExport::Type::Dxf, false); });
    exportMenu->addSeparator();
    addExport(tr("RS-274X (&Gerber)..."),
              tr("Export active layer to a RS-274X (Gerber) file"),
              [this] { exportGeometry(gerbvExport::Type::Rs274x, false); });
    addExport(tr("RS-274X merge (Gerber)..."),
              tr("Export merged visible Gerber layers to a RS-274X (Gerber) "
                 "file"),
              [this] { exportGeometry(gerbvExport::Type::Rs274x, true); });
    exportMenu->addSeparator();
    addExport(tr("&Excellon drill..."),
              tr("Export active layer to an Excellon drill file"),
              [this] { exportGeometry(gerbvExport::Type::Drill, false); });
    addExport(tr("Excellon drill merge..."),
              tr("Export merged visible drill layers to an Excellon drill "
                 "file"),
              [this] { exportGeometry(gerbvExport::Type::Drill, true); });
    addExport(tr("&ISEL NCP drill..."),
              tr("Export active layer to an ISEL Automation NCP drill file"),
              [this] { exportGeometry(gerbvExport::Type::IdRill, false); });

    fileMenu->addSeparator();

    auto *newAction = fileMenu->addAction(tr("&New project"), this,
                                          &MainWindow::newProject);
    newAction->setToolTip(tr("Close all layers and start a new project"));

    auto *saveProjectAction =
        fileMenu->addAction(tr("Save project"), this, &MainWindow::saveProject);
    saveProjectAction->setToolTip(tr("Save the current project"));
    auto *saveProjectAsAction = fileMenu->addAction(
        tr("Save project as..."), this, &MainWindow::saveProjectAs);
    saveProjectAsAction->setToolTip(
        tr("Save the current project to a new file"));
    m_layerSensitiveActions.append(saveProjectAction);
    m_layerSensitiveActions.append(saveProjectAsAction);

    fileMenu->addSeparator();
    auto *printAction = fileMenu->addAction(tr("Print..."), this,
                                            &MainWindow::printPage);
    printAction->setShortcut(QKeySequence::Print);
    printAction->setToolTip(tr("Print the visible layers"));

    fileMenu->addSeparator();
    auto *quitAction = fileMenu->addAction(tr("&Quit"), this,
                                           &QWidget::close);
    quitAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));
    quitAction->setToolTip(tr("Quit QGerbV"));

    m_layerSensitiveActions.append(saveLayerAction);
    m_layerSensitiveActions.append(saveLayerAsAction);
    m_layerSensitiveActions.append(revertAction);

    m_editMenu = menuBar()->addMenu(tr("&Edit"));
    auto *propertiesAction = m_editMenu->addAction(
        tr("Display &properties of selected object(s)"), this,
        &MainWindow::showObjectProperties);
    propertiesAction->setShortcut(QKeySequence(QStringLiteral("Alt+Return")));
    propertiesAction->setToolTip(
        tr("Examine the properties of the selected object"));
    auto *deleteAction = m_editMenu->addAction(
        tr("&Delete selected object(s)"), this,
        &MainWindow::deleteSelectedObjects);
    deleteAction->setShortcut(QKeySequence::Delete);
    deleteAction->setToolTip(tr("Delete selected objects"));

    m_alignMenu = m_editMenu->addMenu(tr("&Align layers"));
    m_alignMenu->setToolTip(
        tr("Align two layers by two selected objects"));
    m_alignAction1 = new QAction(this);
    connect(m_alignAction1, &QAction::triggered, this,
            [this] { alignLayers(0); });
    m_alignMenu->addAction(m_alignAction1);
    m_alignAction2 = new QAction(this);
    connect(m_alignAction2, &QAction::triggered, this,
            [this] { alignLayers(1); });
    m_alignMenu->addAction(m_alignAction2);
    m_alignAction1->setEnabled(false);
    m_alignAction2->setEnabled(false);

    auto *viewMenu = menuBar()->addMenu(tr("&View"));
    m_fullscreenAction = viewMenu->addAction(tr("Fullscr&een"), this, [this] {
        if (isFullScreen()) {
            showNormal();
        } else {
            showFullScreen();
        }
    });
    m_fullscreenAction->setShortcut(QKeySequence(Qt::Key_F11));
    m_fullscreenAction->setCheckable(true);
    m_fullscreenAction->setToolTip(
        tr("Toggle between fullscreen and normal view"));

    m_showToolbarAction = viewMenu->addAction(tr("Show &Toolbar"), this, [this] {
        m_toolBar->setVisible(m_showToolbarAction->isChecked());
    });
    m_showToolbarAction->setShortcut(QKeySequence(Qt::Key_F7));
    m_showToolbarAction->setCheckable(true);
    m_showToolbarAction->setChecked(true);
    m_showToolbarAction->setToolTip(tr("Toggle visibility of the toolbar"));

    QAction *layersPanelAction = m_layersDock->toggleViewAction();
    layersPanelAction->setText(tr("Show &Layers"));
    layersPanelAction->setShortcut(QKeySequence(Qt::Key_F9));
    layersPanelAction->setToolTip(tr("Toggle visibility of the layers panel"));
    viewMenu->addAction(layersPanelAction);

    QAction *messagesPanelAction = m_messagesDock->toggleViewAction();
    messagesPanelAction->setText(tr("Show &Messages"));
    messagesPanelAction->setToolTip(
        tr("Toggle visibility of the messages panel"));
    viewMenu->addAction(messagesPanelAction);

    QAction *inspectorPanelAction = m_inspectorDock->toggleViewAction();
    inspectorPanelAction->setText(tr("Show &Inspector"));
    inspectorPanelAction->setToolTip(
        tr("Toggle visibility of the object inspector"));
    viewMenu->addAction(inspectorPanelAction);

    viewMenu->addSeparator();

    auto *visibilityMenu = viewMenu->addMenu(tr("Toggle layer &visibility"));
    for (int i = 0; i < 10; ++i) {
        QAction *item = visibilityMenu->addAction(
            tr("Toggle visibility of layer %1").arg(i + 1), this,
            [this, i] { toggleLayerVisibility(i); });
        item->setShortcut(QKeySequence(QStringLiteral("Ctrl+")
                                       + QString::number((i + 1) % 10)));
        m_layerVisibilityActions.append(item);
    }

    m_showSelectionAction =
        viewMenu->addAction(tr("Show all se&lection"), this, [this] {
            m_project.show_invisible_selection =
                m_showSelectionAction->isChecked();
            m_view->refresh();
        });
    m_showSelectionAction->setShortcut(QKeySequence(Qt::Key_L));
    m_showSelectionAction->setCheckable(true);
    m_showSelectionAction->setToolTip(
        tr("Show selected objects on invisible layers"));

    m_crossAction = viewMenu->addAction(tr("Show &cross on drill holes"), this,
                                        [this] {
                                            m_view->setCrossOnDrillHoles(
                                                m_crossAction->isChecked());
                                        });
    m_crossAction->setShortcut(QKeySequence(Qt::Key_X));
    m_crossAction->setCheckable(true);
    m_crossAction->setToolTip(tr("Show cross on drill holes"));

    viewMenu->addSeparator();

    m_zoomInAction = viewMenu->addAction(tr("Zoom in"), m_view,
                                         &BoardView::zoomIn);
    m_zoomInAction->setShortcut(QKeySequence(Qt::Key_Z));
    m_zoomInAction->setToolTip(tr("Zoom in"));
    m_zoomInAction->setIcon(zoomGlyphIcon(QStringLiteral("in")));
    m_zoomOutAction = viewMenu->addAction(tr("Zoom out"), m_view,
                                          &BoardView::zoomOut);
    m_zoomOutAction->setShortcut(QKeySequence(QStringLiteral("Shift+Z")));
    m_zoomOutAction->setToolTip(tr("Zoom out"));
    m_zoomOutAction->setIcon(zoomGlyphIcon(QStringLiteral("out")));
    m_fitAction = viewMenu->addAction(tr("Best fit"), m_view,
                                      &BoardView::zoomToFit);
    m_fitAction->setShortcut(QKeySequence(Qt::Key_F));
    m_fitAction->setToolTip(tr("Zoom to fit all visible layers in the window"));
    m_fitAction->setIcon(zoomGlyphIcon(QStringLiteral("fit")));

    viewMenu->addSeparator();

    auto *backgroundAction =
        viewMenu->addAction(tr("Background color"), this,
                            &MainWindow::changeBackgroundColor);
    backgroundAction->setToolTip(tr("Change the background color"));

    auto *renderMenu = viewMenu->addMenu(tr("&Rendering"));
    m_renderGroup = new QActionGroup(this);
    const QString renderLabels[2] = {tr("&Normal"), tr("High &Quality")};
    for (int i = 0; i < 2; ++i) {
        QAction *item = renderMenu->addAction(renderLabels[i]);
        item->setCheckable(true);
        item->setChecked(i == 1);
        m_renderGroup->addAction(item);
        connect(item, &QAction::triggered, this, [this, i] {
            // Block the combo signal: setCurrentIndex() fires
            // currentIndexChanged -> renderComboChanged() as well, and the
            // explicit call would then run the handler twice (double
            // QSettings write). One trigger, one handler run.
            const QSignalBlocker blocker(m_renderCombo);
            m_renderCombo->setCurrentIndex(i);
            renderComboChanged(i);
        });
    }

    auto *unitMenu = viewMenu->addMenu(tr("U&nits"));
    m_unitGroup = new QActionGroup(this);
    const QString unitLabels[3] = {tr("mi&l"), tr("&mm"), tr("&in")};
    for (int i = 0; i < 3; ++i) {
        QAction *item = unitMenu->addAction(unitLabels[i]);
        item->setCheckable(true);
        item->setChecked(i == 0);
        m_unitGroup->addAction(item);
        connect(item, &QAction::triggered, this, [this, i] {
            // Block the combo signal so the handler runs exactly once per
            // trigger (see the rendering menu above).
            const QSignalBlocker blocker(m_unitCombo);
            m_unitCombo->setCurrentIndex(i);
            unitComboChanged(i);
        });
    }

    m_layerMenu = menuBar()->addMenu(tr("&Layer"));
    auto addLayerAction = [&](const QString &label, const QString &tip,
                              std::function<void()> slot,
                              const QKeySequence &shortcut = QKeySequence()) {
        QAction *item = m_layerMenu->addAction(label, this, slot);
        item->setToolTip(tip);
        if (!shortcut.isEmpty()) {
            item->setShortcut(shortcut);
        }
        m_layerSensitiveActions.append(item);
        return item;
    };
    addLayerAction(tr("Toggle &visibility"),
                   tr("Toggles the visibility of the selected layer(s)"),
                   [this] { toggleLayerVisibility(-1); });
    addLayerAction(tr("All o&n"), tr("Turn on visibility of all layers"),
                   [this] { toggleLayerVisibility(-2); },
                   QKeySequence(Qt::Key_Asterisk));
    addLayerAction(tr("All &off"), tr("Turn off visibility of all layers"),
                   [this] { toggleLayerVisibility(-3); },
                   QKeySequence(Qt::Key_Slash));
    addLayerAction(tr("&Invert color"),
                   tr("Invert the display polarity of the selected layer(s)"),
                   [this] { invertLayerColor(); });
    m_changeColorAction = addLayerAction(tr("&Change color"),
                   tr("Change the display color of the active layer"),
                   [this] { changeLayerColor(); },
                   QKeySequence(Qt::Key_F6));
    m_showSelectedAction = addLayerAction(tr("Show sel&ected"),
                   tr("Turn on visibility of all selected layers"),
                   [this] { setSelectedLayersVisible(true); });
    m_hideSelectedAction = addLayerAction(tr("&Hide selected"),
                   tr("Turn off visibility of all selected layers"),
                   [this] { setSelectedLayersVisible(false); });
    // Group-only items: visible only while more than one layer is selected.
    m_showSelectedAction->setVisible(false);
    m_hideSelectedAction->setVisible(false);
    m_layerMenu->addSeparator();
    addLayerAction(tr("&Reload layer"),
                   tr("Reload the selected layer(s) from disk"),
                   [this] { reloadLayer(); });
    m_editFormatAction = addLayerAction(tr("Edit file &format"),
                   tr("View and edit the numerical format used to parse the "
                      "active layer"),
                   [this] { editFileFormat(); });
    m_layerMenu->addSeparator();
    addLayerAction(tr("Move u&p"),
                   tr("Move the selected layer(s) one step up"),
                   [this] { moveLayerUp(); },
                   QKeySequence(QStringLiteral("Ctrl+Up")));
    addLayerAction(tr("Move dow&n"),
                   tr("Move the selected layer(s) one step down"),
                   [this] { moveLayerDown(); },
                   QKeySequence(QStringLiteral("Ctrl+Down")));
    addLayerAction(tr("&Delete"), tr("Remove the selected layer(s)"),
                   [this] { removeLayer(); },
                   QKeySequence(QStringLiteral("Ctrl+Delete")));

    auto *analyzeMenu = menuBar()->addMenu(tr("Analyze"));
    m_analyzeGerbersAction =
        analyzeMenu->addAction(tr("Analyze visible &Gerber layers"), this,
                               &MainWindow::analyzeGerbers);
    m_analyzeGerbersAction->setToolTip(
        tr("Examine a detailed analysis of the contents of all visible "
           "Gerber layers"));
    m_analyzeDrillsAction =
        analyzeMenu->addAction(tr("Analyze visible &drill layers"), this,
                               &MainWindow::analyzeDrills);
    m_analyzeDrillsAction->setToolTip(
        tr("Examine a detailed analysis of the contents of all visible drill "
           "layers"));
    auto *benchmarkAction = analyzeMenu->addAction(tr("&Benchmark"), this,
                                                   &MainWindow::runBenchmark);
    benchmarkAction->setToolTip(
        tr("Benchmark different rendering methods. Will make the application "
           "unresponsive for 1 minute!"));

    auto *toolsMenu = menuBar()->addMenu(tr("&Tools"));
    m_toolGroup = new QActionGroup(this);
    struct ToolEntry {
        QString label;
        QString tip;
        const icon *glyph;
        BoardView::Tool tool;
        QString shortcut;
    };
    const ToolEntry toolEntries[] = {
        {tr("&Pointer Tool"), tr("Select objects on the screen"), &::pointer,
         BoardView::Tool::Pointer, QStringLiteral("1")},
        {tr("Pa&n Tool"), tr("Pan by left clicking and dragging"), &::move,
         BoardView::Tool::Pan, QStringLiteral("2")},
        {tr("&Zoom Tool"), tr("Zoom by left clicking or dragging"), &::lzoom,
         BoardView::Tool::Zoom, QStringLiteral("3")},
        {tr("&Measure Tool"), tr("Measure distances on the screen"), &::ruler,
         BoardView::Tool::Measure, QStringLiteral("4")},
    };
    for (const ToolEntry &entry : toolEntries) {
        QAction *item = toolsMenu->addAction(entry.label);
        item->setIcon(iconToQIcon(*entry.glyph));
        item->setToolTip(entry.tip);
        item->setShortcut(QKeySequence(entry.shortcut));
        item->setCheckable(true);
        item->setChecked(entry.tool == BoardView::Tool::Pointer);
        m_toolGroup->addAction(item);
        connect(item, &QAction::triggered, this, [this, entry] {
            m_view->setTool(entry.tool);
            setStatusRight(statusHintForTool(entry.tool));
        });
        m_toolActions.append(item);
    }

    auto *helpMenu = menuBar()->addMenu(tr("&Help"));
    auto *aboutAction = helpMenu->addAction(tr("&About QGerbV..."), this,
                                            &MainWindow::about);
    aboutAction->setToolTip(tr("View information about QGerbV"));
}

void MainWindow::createToolBar()
{
    m_toolBar = addToolBar(tr("Main Toolbar"));
    // Stable, untranslated key: QMainWindow::saveState() uses objectName as
    // the state key and warns for every unnamed persisted widget.
    m_toolBar->setObjectName(QStringLiteral("mainToolBar"));
    m_toolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);

    auto *newAction = m_toolBar->addAction(tr("New"), this,
                                           &MainWindow::newProject);
    newAction->setIcon(fileGlyphIcon(QStringLiteral("new")));
    newAction->setToolTip(tr("Close all layers and start a new project"));
    auto *openAction = m_toolBar->addAction(tr("Open"), this,
                                            &MainWindow::openFilesDialog);
    openAction->setIcon(fileGlyphIcon(QStringLiteral("open")));
    openAction->setToolTip(tr("Open QGerbV project, Gerber, drill, or "
                              "pick&place files"));
    auto *revertAction = m_toolBar->addAction(tr("Revert"), this,
                                              &MainWindow::revertAll);
    revertAction->setIcon(fileGlyphIcon(QStringLiteral("revert")));
    revertAction->setToolTip(tr("Reload all layers in project"));

    m_toolBar->addSeparator();
    // Share the menu actions so tool/zoom check states stay in sync.
    m_toolBar->addAction(m_zoomInAction);
    m_toolBar->addAction(m_zoomOutAction);
    m_toolBar->addAction(m_fitAction);

    m_toolBar->addSeparator();
    for (QAction *action : m_toolActions) {
        m_toolBar->addAction(action);
    }

    // Render quality moved here from the Layers dock.
    m_toolBar->addSeparator();
    m_renderCombo = new QComboBox(this);
    m_renderCombo->addItem(tr("Normal"));
    m_renderCombo->addItem(tr("High quality"));
    // Initial selection matches the core project default (High quality).
    m_renderCombo->setCurrentIndex(1);
    m_renderCombo->setToolTip(tr("Rendering type"));
    connect(m_renderCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::renderComboChanged);
    m_toolBar->addWidget(m_renderCombo);
}

void MainWindow::updateTitle()
{
    if (!m_project.project.empty()) {
        setWindowTitle(QFileInfo(QString::fromUtf8(m_project.project.c_str())).fileName()
                       + QStringLiteral(" — QGerbV"));
    } else {
        setWindowTitle(tr("QGerbV"));
    }
}

void MainWindow::updateLayerDependentState()
{
    const bool hasLayers = m_project.last_loaded >= 0;
    for (QAction *action : m_layerSensitiveActions) {
        action->setEnabled(hasLayers);
    }
    for (int i = 0; i < m_layerVisibilityActions.size(); ++i) {
        m_layerVisibilityActions[i]->setEnabled(i <= m_project.last_loaded);
    }
    // Single-layer-only operations are grayed out (not hidden) in a group
    // menu; the group items appear only for a multi-selection.
    const bool group = hasLayers && m_layerList->selectedRows().size() > 1;
    m_changeColorAction->setEnabled(hasLayers && !group);
    m_editFormatAction->setEnabled(hasLayers && !group);
    m_showSelectedAction->setVisible(group);
    m_hideSelectedAction->setVisible(group);
}

void MainWindow::updateAnalyzeEnablement()
{
    bool anyGerber = false;
    bool anyDrill = false;
    for (int i = 0; i <= m_project.last_loaded; ++i) {
        gerbv_fileinfo_t *file = m_project.file[i].get();
        if (!file || !file->isVisible || !file->image) {
            continue;
        }
        if (file->image->layertype == GERBV_LAYERTYPE_DRILL) {
            anyDrill = true;
        } else {
            anyGerber = true;
        }
    }
    m_analyzeGerbersAction->setEnabled(anyGerber);
    m_analyzeDrillsAction->setEnabled(anyDrill);
}

void MainWindow::refreshLayers()
{
    m_layerList->reload();
    updateLayerDependentState();
    updateAnalyzeEnablement();
    updateInspector();
    m_view->refresh();
    syncRulers();
    syncScrollbars();
}

int MainWindow::activeLayer() const
{
    return m_layerList->activeRow();
}

QList<int> MainWindow::selectedLayerRows() const
{
    QList<int> rows = m_layerList->selectedRows();
    if (rows.isEmpty()) {
        const int active = activeLayer();
        if (active >= 0) {
            rows.append(active);
        }
    }
    QList<int> valid;
    for (int row : rows) {
        if (row >= 0 && row <= m_project.last_loaded) {
            valid.append(row);
        }
    }
    return valid;
}

void MainWindow::setStatusRight(const QString &text)
{
    m_statusRight->setText(text);
}

void MainWindow::openFilesDialog()
{
    const QString directory = QString::fromUtf8(m_project.path.c_str());
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Open QGerbV project, Gerber, drill, or pick&place files"),
        directory);
    if (!files.isEmpty()) {
        openFiles(files);
    }
}

namespace {

/// User decision for files that are already loaded.
struct ReloadChoice {
    bool cancelled = true;
    bool reload = false; ///< true: revert checked; false: add checked as new
    QSet<int> indices;   ///< chosen existing layer indices
};

/// Ask what to do with already-loaded files, mirroring
/// interface_reopen_question(): warning icon, per-file checkboxes,
/// "Select all" and Reload / Add as new / Cancel buttons.
ReloadChoice askReloadQuestion(QMainWindow *parent,
                               const QVector<int> &existingIndices,
                               const QStringList &names,
                               const QString &directory)
{
    ReloadChoice choice;
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("QGerbV — Reload Files"));
    auto *layout = new QVBoxLayout(&dialog);

    auto *header = new QLabel(&dialog);
    header->setTextFormat(Qt::RichText);
    header->setText(QObject::tr(
        "<b>%1</b> files are already loaded from directory<br>\"%2\"")
                        .arg(existingIndices.size())
                        .arg(directory.toHtmlEscaped()));
    layout->addWidget(header);

    QVector<QCheckBox *> boxes;
    for (int i = 0; i < existingIndices.size(); ++i) {
        auto *box = new QCheckBox(&dialog);
        box->setText(QStringLiteral("%1. %2")
                         .arg(i + 1)
                         .arg(names.value(i)));
        box->setChecked(true);
        boxes.append(box);
        layout->addWidget(box);
    }

    if (boxes.size() > 1) {
        auto *selectAll = new QCheckBox(QObject::tr("Select &all"), &dialog);
        selectAll->setChecked(true);
        QObject::connect(selectAll, &QCheckBox::toggled, &dialog,
                [&boxes](bool on) {
                    for (QCheckBox *box : boxes) {
                        box->setChecked(on);
                    }
                });
        layout->addWidget(selectAll);
    }

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Yes | QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
        &dialog);
    buttons->button(QDialogButtonBox::Yes)->setText(QObject::tr("&Reload"));
    buttons->button(QDialogButtonBox::Yes)->setToolTip(
        QObject::tr("Reload layers with selected files"));
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("Add as &new"));
    buttons->button(QDialogButtonBox::Ok)->setToolTip(
        QObject::tr("Add selected files as new layers"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QObject::tr("Cancel"));
    layout->addWidget(buttons);

    QAbstractButton *clickedButton = nullptr;
    QObject::connect(buttons, &QDialogButtonBox::clicked, &dialog,
            [&dialog, &clickedButton, buttons](QAbstractButton *button) {
                clickedButton = button;
                dialog.done(button ==
                                    buttons->button(QDialogButtonBox::Cancel)
                                ? QDialog::Rejected
                                : QDialog::Accepted);
            });

    if (dialog.exec() != QDialog::Accepted || !clickedButton) {
        return choice;
    }
    choice.cancelled = false;
    choice.reload = clickedButton == buttons->button(QDialogButtonBox::Yes);
    for (int i = 0; i < boxes.size(); ++i) {
        if (boxes[i]->isChecked()) {
            choice.indices.insert(existingIndices[i]);
        }
    }
    return choice;
}

} // namespace

void MainWindow::openFiles(const QStringList &filenames)
{
    // Files that are already loaded trigger the reload question.
    QVector<int> existing;
    QStringList existingNames;
    for (const QString &filename : filenames) {
        const QByteArray path = filename.toUtf8();
        for (int i = 0; i <= m_project.last_loaded; ++i) {
            gerbv_fileinfo_t *file = m_project.file[i].get();
            if (file && !file->fullPathname.empty()
                && file->fullPathname == path.constData()) {
                existing.append(i);
                existingNames.append(
                    QString::fromUtf8(file->name.c_str()));
            }
        }
    }

    ReloadChoice choice;
    if (!existing.isEmpty()) {
        gerbv_fileinfo_t *firstFile = m_project.file[existing.first()].get();
        const QString directory = firstFile->fullPathname.empty()
                ? QString()
                : QFileInfo(QString::fromUtf8(firstFile->fullPathname.c_str())).path();
        choice = askReloadQuestion(this, existing, existingNames, directory);
        if (choice.cancelled) {
            return;
        }
        if (choice.reload) {
            for (int index : choice.indices) {
                m_project.revert_file(index);
            }
        }
    }

    for (const QString &filename : filenames) {
        if (projectfile::isGerbvProject(filename)) {
            if (m_project.last_loaded >= 0) {
                // Opening a project over loaded layers would merge the two
                // sets, and the next Save project would then overwrite the
                // freshly opened file; the GTK original asked and unloaded
                // all layers first.
                const auto answer = QMessageBox::question(
                    this, tr("QGerbV Alert"),
                    tr("Close any open layers and load an existing project? "
                       "Unsaved changes will be lost."));
                if (answer != QMessageBox::Yes) {
                    return;
                }
                m_project.unload_all_layers();
            }
            QString error;
            if (projectfile::open(m_project, filename, &error)) {
                m_project.path = QFileInfo(filename).path().toStdString();
                applyProjectRenderType();
                updateTitle();
            } else {
                QMessageBox::warning(this, tr("QGerbV Alert"), error);
            }
            continue;
        }
        QByteArray path = filename.toUtf8();

        int existingIndex = -1;
        for (int i = 0; i < existing.size(); ++i) {
            if (m_project.file[existing[i]]->fullPathname
                == path.constData()) {
                existingIndex = existing[i];
                break;
            }
        }
        if (existingIndex >= 0) {
            // Already loaded: reload reverted it, "add as new" adds a copy,
            // unchecked entries are skipped entirely.
            if (!choice.reload && !choice.indices.contains(existingIndex)) {
                continue;
            }
            if (choice.reload) {
                continue;
            }
        }
        m_project.open_layer_from_filename(path.constData());
        m_project.path = QFileInfo(QString::fromUtf8(path.constData())).path().toStdString();
    }
    if (m_project.last_loaded >= 0) {
        m_view->zoomToFit();
    }
    refreshLayers();
}

void MainWindow::newProject()
{
    if (m_project.last_loaded >= 0) {
        const auto answer = QMessageBox::question(
            this, tr("QGerbV Alert"),
            tr("Close all layers and start a new project?"));
        if (answer != QMessageBox::Yes) {
            return;
        }
    }
    m_project.unload_all_layers();
    // A new project must not keep the previous file's name: Save project
    // would otherwise silently overwrite it (the GTK original cleared it).
    m_project.project.clear();
    refreshLayers();
    updateTitle();
}

void MainWindow::saveLayer()
{
    const int index = activeLayer();
    if (index < 0 || index > m_project.last_loaded) {
        return;
    }
    gerbv_fileinfo_t *file = m_project.file[index].get();
    if (file->fullPathname.empty()) {
        return;
    }
    if (!m_project.save_layer_from_index(index, file->fullPathname.c_str())) {
        QMessageBox::warning(this, tr("QGerbV Alert"),
                             tr("QGerbV cannot export this file type"));
    }
    refreshLayers();
}

void MainWindow::saveLayerAs()
{
    const int index = activeLayer();
    if (index < 0 || index > m_project.last_loaded) {
        return;
    }
    gerbv_fileinfo_t *file = m_project.file[index].get();
    // Suggest an extension matching the layer kind: drill layers export as
    // Excellon (.drill), everything else as Gerber (.gbr).
    const bool drill =
        file->image && file->image->layertype == GERBV_LAYERTYPE_DRILL;
    const QString suggested =
        QString::fromUtf8(file->name.c_str())
        + (drill ? QStringLiteral(".drill") : QStringLiteral(".gbr"));
    const QString filename = QFileDialog::getSaveFileName(
        this, tr("Save layer as..."), suggested);
    if (filename.isEmpty()) {
        return;
    }
    const QString suffix = QFileInfo(filename).suffix().toLower();
    gerbvExport::Type type;
    bool geometry = false;
    if (suffix == QStringLiteral("png")) {
        type = gerbvExport::Type::Png;
    } else if (suffix == QStringLiteral("pdf")) {
        type = gerbvExport::Type::Pdf;
    } else if (suffix == QStringLiteral("svg")) {
        type = gerbvExport::Type::Svg;
    } else if (suffix == QStringLiteral("ps")) {
        type = gerbvExport::Type::Ps;
    } else if (suffix == QStringLiteral("dxf")) {
        type = gerbvExport::Type::Dxf;
        geometry = true;
    } else if (suffix == QStringLiteral("cnc")
               || suffix == QStringLiteral("exc")
               || suffix == QStringLiteral("drl")
               || suffix == QStringLiteral("drill")
               || suffix == QStringLiteral("xln")) {
        type = gerbvExport::Type::Drill;
        geometry = true;
    } else if (suffix == QStringLiteral("ncp")) {
        type = gerbvExport::Type::IdRill;
        geometry = true;
    } else if (suffix == QStringLiteral("gbr")
               || suffix == QStringLiteral("gbx")
               || suffix == QStringLiteral("ger")) {
        type = gerbvExport::Type::Rs274x;
        geometry = true;
    } else {
        // Unknown or missing suffix: reject instead of silently writing PNG.
        QMessageBox::warning(this, tr("QGerbV Alert"),
                             tr("QGerbV cannot export this file type"));
        return;
    }

    if (geometry) {
        exportGeometryForLayer(type, index, filename);
    } else {
        gerbvExport::Options options;
        if (gerbvExport::exportProject(&m_project, type, filename, options)
            != 0) {
            QMessageBox::warning(this, tr("QGerbV Alert"), tr("Export failed."));
        }
    }
}

void MainWindow::saveProject()
{
    if (m_project.project.empty()) {
        saveProjectAs();
        return;
    }
    QString error;
    if (!projectfile::save(m_project, &error)) {
        QMessageBox::warning(this, tr("QGerbV Alert"), error);
    }
}

void MainWindow::saveProjectAs()
{
    const QString suggested =
        m_project.project.empty()
            ? QStringLiteral("untitled.gvp")
            : QString::fromUtf8(m_project.project.c_str());
    const QString filename = QFileDialog::getSaveFileName(
        this, tr("Save project as..."), suggested,
        tr("QGerbV Project (*.gvp);;All files (*)"));
    if (filename.isEmpty()) {
        return;
    }
    QString error;
    if (!projectfile::saveAs(m_project, filename, &error)) {
        QMessageBox::warning(this, tr("QGerbV Alert"), error);
        return;
    }
    updateTitle();
}

void MainWindow::revertAll()
{
    for (int i = 0; i <= m_project.last_loaded; ++i) {
        m_project.revert_file(i);
    }
    refreshLayers();
}

void MainWindow::exportRender(gerbvExport::Type type)
{
    const QString extension =
        QStringLiteral(".") + QString::fromLatin1(gerbvExport::typeName(type));
    ExportDialog dialog(type, suggestedExportName(m_project, extension), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    gerbvExport::Options options = dialog.options();
    if (type == gerbvExport::Type::Svg) {
        m_project.use_cairo_svg = dialog.useCairoSvg();
    }
    if (gerbvExport::exportProject(&m_project, type, dialog.fileName(), options)
        != 0) {
        QMessageBox::warning(this, tr("QGerbV Alert"), tr("Export failed."));
    }
}

void MainWindow::exportGeometry(gerbvExport::Type type, bool merge)
{
    int index = -1;
    QString suggested;
    if (merge) {
        // The merged export uses all visible layers of the type, so no
        // active layer is required; suggest the shared export name.
        suggested = suggestedExportName(
            m_project,
            QStringLiteral(".")
                + QString::fromLatin1(gerbvExport::typeName(type)));
    } else {
        index = activeLayer();
        if (index < 0 || index > m_project.last_loaded) {
            return;
        }
        suggested =
            QString::fromUtf8(m_project.file[index]->name.c_str())
            + QStringLiteral(".")
            + QString::fromLatin1(gerbvExport::typeName(type));
    }
    const QString filename = QFileDialog::getSaveFileName(
        this,
        merge ? tr("Export merged as...") : tr("Export layer as..."),
        suggested);
    if (filename.isEmpty()) {
        return;
    }
    if (merge) {
        exportMergedGeometry(type, filename);
    } else {
        exportGeometryForLayer(type, index, filename);
    }
}

void MainWindow::exportGeometryForLayer(gerbvExport::Type type, int index,
                                        const QString &filename)
{
    gerbv_fileinfo_t *file = m_project.file[index].get();
    if (!file || !file->image) {
        return;
    }
    const QByteArray name = filename.toUtf8();
    auto image = file->image->duplicate_image(file->transform);
    bool ok = false;
    switch (type) {
    case gerbvExport::Type::Rs274x:
        ok = gerbv_export_rs274x_file_from_image(name.constData(), *image,
                                                 file->transform);
        break;
    case gerbvExport::Type::Drill:
        ok = gerbv_export_drill_file_from_image(name.constData(), *image,
                                                file->transform);
        break;
    case gerbvExport::Type::IdRill:
        ok = gerbv_export_isel_drill_file_from_image(name.constData(), *image,
                                                     file->transform);
        break;
    case gerbvExport::Type::Dxf:
        ok = gerbv_export_dxf_file_from_image(name.constData(), *image,
                                              file->transform);
        break;
    default:
        break;
    }
    if (!ok) {
        QMessageBox::warning(this, tr("QGerbV Alert"), tr("Export failed."));
    }
}

void MainWindow::exportMergedGeometry(gerbvExport::Type type,
                                      const QString &filename)
{
    const gerbv_layertype_t wanted = type == gerbvExport::Type::Drill
                                         ? GERBV_LAYERTYPE_DRILL
                                         : GERBV_LAYERTYPE_RS274X;
    std::unique_ptr<gerbv_image_t> merged;
    for (int i = 0; i <= m_project.last_loaded; ++i) {
        gerbv_fileinfo_t *file = m_project.file[i].get();
        if (!file || !file->isVisible || !file->image
            || file->image->layertype != wanted) {
            continue;
        }
        if (!merged) {
            merged = file->image->duplicate_image(file->transform);
        } else {
            file->image->copy_image(file->transform, *merged);
        }
    }
    if (!merged) {
        QMessageBox::warning(this, tr("QGerbV Alert"),
                             tr("No visible layers of this type."));
        return;
    }
    const gerbv_user_transformation_t identity = {0, 0, 1, 1, 0, false, false,
                                                  false};
    const QByteArray name = filename.toUtf8();
    bool ok = false;
    switch (type) {
    case gerbvExport::Type::Rs274x:
        ok = gerbv_export_rs274x_file_from_image(name.constData(), *merged,
                                                 identity);
        break;
    case gerbvExport::Type::Drill:
        ok = gerbv_export_drill_file_from_image(name.constData(), *merged,
                                                identity);
        break;
    default:
        break;
    }
    if (!ok) {
        QMessageBox::warning(this, tr("QGerbV Alert"), tr("Export failed."));
    }
}

void MainWindow::toggleLayerVisibility(int index)
{
    if (index == -2) {
        for (int i = 0; i <= m_project.last_loaded; ++i) {
            m_project.file[i]->isVisible = true;
        }
    } else if (index == -3) {
        for (int i = 0; i <= m_project.last_loaded; ++i) {
            m_project.file[i]->isVisible = false;
        }
    } else {
        const QList<int> rows = index == -1 ? selectedLayerRows()
                                            : QList<int>{index};
        QList<int> valid;
        for (int row : rows) {
            if (row >= 0 && row <= m_project.last_loaded) {
                valid.append(row);
            }
        }
        if (valid.isEmpty()) {
            return;
        }
        for (int row : valid) {
            m_project.file[row]->isVisible = !m_project.file[row]->isVisible;
        }
    }
    refreshLayers();
}

void MainWindow::setSelectedLayersVisible(bool visible)
{
    const QList<int> rows = selectedLayerRows();
    if (rows.isEmpty()) {
        return;
    }
    for (int row : rows) {
        m_project.file[row]->isVisible = visible;
    }
    refreshLayers();
}

void MainWindow::moveLayerUp()
{
    moveSelectedLayers(-1);
}

void MainWindow::moveLayerDown()
{
    moveSelectedLayers(1);
}

void MainWindow::moveSelectedLayers(int direction)
{
    // Move the selection as one block: the selected rows keep their
    // relative order and the block jumps over the unselected rows next to
    // its leading edge, so a non-contiguous selection packs up against
    // the nearest unselected row (ABCD with A and C selected moved down
    // past B yields BACD).  Boundary rows -- the top row and the
    // last_loaded row -- stay put, matching the old per-row stepping
    // guards; with nothing movable, or no unselected row on the leading
    // side, the move is a no-op.
    const QList<int> rows = selectedLayerRows();
    if (rows.isEmpty()) {
        return;
    }
    const QSet<int> selected(rows.begin(), rows.end());

    QList<int> block;
    for (int row : rows) {
        const bool stuck =
            row >= m_project.last_loaded || (direction < 0 && row <= 0);
        if (stuck) {
            continue;
        }
        block.append(row);
    }
    if (block.isEmpty()) {
        return;
    }

    // The rows the block is woven between, in original order: everything
    // unselected plus the stuck selected rows, which stay put.
    const QSet<int> blockSet(block.begin(), block.end());
    QList<int> rest;
    for (int i = 0; i <= m_project.last_loaded; ++i) {
        if (!blockSet.contains(i)) {
            rest.append(i);
        }
    }

    // Anchor: the first unselected row below the block when moving down,
    // the last one above it when moving up.  None means the block already
    // sits at the boundary and the move is a no-op.
    int anchor = -1;
    if (direction > 0) {
        for (int row : rest) {
            if (row > block.first() && !selected.contains(row)) {
                anchor = row;
                break;
            }
        }
    } else {
        for (int row : rest) {
            if (row < block.last() && !selected.contains(row)) {
                anchor = row;
            }
        }
    }
    if (anchor < 0) {
        return;
    }

    // Splice the block in behind (down) or in front of (up) the anchor's
    // position among the remaining rows.
    const int anchorPos = rest.indexOf(anchor) + (direction > 0 ? 1 : 0);
    QList<gerbv_fileinfo_t *> target;
    target.reserve(rows.size() + rest.size());
    for (int i = 0; i <= rest.size(); ++i) {
        if (i == anchorPos) {
            for (int row : block) {
                target.append(m_project.file[row].get());
            }
        }
        if (i < rest.size()) {
            target.append(m_project.file[rest.at(i)].get());
        }
    }

    // Realize the permutation one layer at a time (applyLayerOrder), then
    // rebuild: the reload that follows re-selects by fileinfo pointer, so
    // the list selection and active row follow the moved layers.
    if (applyLayerOrder(target)) {
        refreshLayers();
    }
}

bool MainWindow::applyLayerOrder(const QList<gerbv_fileinfo_t *> &target)
{
    // Realize the permutation one layer at a time: each step moves the
    // layer that belongs at position i into i (change_layer_order shifts
    // the layers in between) and mirrors the very same move in the
    // BoardView selection; the prefix below i never changes again, so the
    // loop always terminates in at most one move per layer.
    bool moved = false;
    for (int i = 0; i < target.size(); ++i) {
        int j = i;
        while (m_project.file[j].get() != target.at(i)) {
            ++j;
        }
        if (j != i) {
            m_project.change_layer_order(j, i);
            m_view->remapSelectionLayers(j, i);
            moved = true;
        }
    }
    return moved;
}

void MainWindow::removeLayer()
{
    const QList<int> rows = selectedLayerRows();
    if (rows.isEmpty()) {
        return;
    }
    if (rows.size() > 1) {
        const auto answer = QMessageBox::question(
            this, tr("Delete layers?"),
            tr("Delete the %1 selected layers?").arg(rows.size()),
            QMessageBox::Yes | QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            return;
        }
    }
    // Delete from the top down so the remaining slots keep their indices;
    // removeSelectionOfLayer() mirrors each erase in the object selection.
    for (int i = rows.size() - 1; i >= 0; --i) {
        const int row = rows.at(i);
        m_view->removeSelectionOfLayer(row);
        m_project.unload_layer(row);
    }
    refreshLayers();
    if (rows.size() == 1) {
        m_layerList->setCurrentIndex(
            m_layerList->model()->index(qMax(0, rows.at(0) - 1), 0));
    }
}

void MainWindow::editFileFormat()
{
    const int index = activeLayer();
    if (index < 0 || index > m_project.last_loaded) {
        return;
    }
    gerbv_fileinfo_t *file = m_project.file[index].get();
    if (!file || !file->image || file->image->info.attr_list.empty()) {
        QMessageBox::warning(
            this, tr("QGerbV Alert"),
            tr("Format editing is currently only supported for Excellon "
               "drill file formats."));
        return;
    }
    gerbv_image_info_t &info = file->image->info;
    const QString type = info.type.empty() ? tr("Unknown type")
                                           : QString::fromUtf8(info.type.c_str());
    if (file->layer_dirty) {
        const auto answer = QMessageBox::question(
            this, tr("This layer has changed!"),
            tr("Editing the file type will reload the layer, destroying your "
               "changes.  Click OK to edit the file type and destroy your "
               "changes, or Cancel to leave."));
        if (answer != QMessageBox::Yes) {
            return;
        }
    }
    FormatDialog dialog(info.attr_list, tr("Edit file format"), type, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    /* Apply the edits to the image, then reload the layer from disk so
     * the new format settings take effect (revert_file re-parses with
     * the image's own attribute list). */
    info.attr_list = dialog.editedAttributes();
    m_project.revert_file(index);
    m_view->refresh();
    refreshLayers();
}

void MainWindow::invertLayerColor()
{
    const QList<int> rows = selectedLayerRows();
    if (rows.isEmpty()) {
        return;
    }
    for (int row : rows) {
        gerbv_user_transformation_t *transform =
            &m_project.file[row]->transform;
        transform->inverted = !transform->inverted;
    }
    refreshLayers();
}

void MainWindow::changeLayerColor()
{
    layerColorRequested(activeLayer());
}

void MainWindow::layerColorRequested(int index)
{
    if (index < 0 || index > m_project.last_loaded) {
        return;
    }
    gerbv_fileinfo_t *file = m_project.file[index].get();
    QColorDialog dialog(this);
    dialog.setOption(QColorDialog::ShowAlphaChannel);
    // Native picker (like the background dialog): ShowAlphaChannel drives the
    // NSColorPanel opacity slider and Qt's cocoa helper round-trips alpha both
    // ways, so layer alpha survives; DontUseNativeDialog is no longer needed.
    dialog.setWindowTitle(tr("Select a color"));
    dialog.setCurrentColor(layerColorToQColor(file->color, file->alpha));
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QColor color = dialog.selectedColor();
    file->color = qColorToLayerColor(color);
    file->alpha = static_cast<uint16_t>(color.alpha() * 257);
    refreshLayers();
}

void MainWindow::changeBackgroundColor()
{
    QColorDialog dialog(this);
    dialog.setWindowTitle(tr("Select a color"));
    dialog.setCurrentColor(layerColorToQColor(m_project.background,
                                              UINT16_MAX));
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    m_project.background = qColorToLayerColor(dialog.selectedColor());
    m_view->refresh();
}

void MainWindow::reloadLayer()
{
    const QList<int> rows = selectedLayerRows();
    if (rows.isEmpty()) {
        return;
    }
    for (int row : rows) {
        m_project.revert_file(row);
    }
    refreshLayers();
}

void MainWindow::layerContextMenu(int index, const QPoint &globalPos)
{
    // The Layer menu doubles as the layer tree popup, like the GTK app.
    Q_UNUSED(index);
    if (m_layerMenu && m_project.last_loaded >= 0) {
        m_layerMenu->exec(globalPos);
    }
}

void MainWindow::activeLayerChanged(int index)
{
    // The pointer tools act on the selected ("active") layer.
    m_view->setActiveLayer(index);
}

void MainWindow::unitComboChanged(int index)
{
    m_unit = static_cast<DisplayUnit>(index);
    m_view->setDisplayUnit(m_unit);
    updateInspector();
    if (m_unitGroup && m_unitGroup->actions().value(index)) {
        m_unitGroup->actions()[index]->setChecked(true);
    }
    syncRulers();
    updateStatusCoords();
}

void MainWindow::renderComboChanged(int index)
{
    m_project.renderType = index == 0
        ? static_cast<int>(GERBV_RENDER_TYPE_CAIRO_NORMAL)
        : static_cast<int>(GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY);
    m_view->setRenderType(m_project.renderType);
    if (m_renderGroup && m_renderGroup->actions().value(index)) {
        m_renderGroup->actions()[index]->setChecked(true);
    }
    // A combo change is a deliberate user choice: persist it as the
    // app-level default. Project-file sync goes through
    // applyProjectRenderType(), which never writes the key.
    QSettings settings(QStringLiteral("gerbv"), QStringLiteral("gerbv"));
    settings.setValue(QStringLiteral("visual/rendering/type"), index);
}

void MainWindow::showBoardPosition(double x, double y)
{
    if (std::isnan(x) || std::isnan(y)) {
        m_statusCoords->clear();
        m_hRuler->setPointer(std::nan(""));
        m_vRuler->setPointer(std::nan(""));
        return;
    }
    m_statusCoords->setText(formatCoords(x, y, m_unit));
    syncRulersPointer(x, y);
}

void MainWindow::updateStatusCoords()
{
    showBoardPosition(m_lastBoardX, m_lastBoardY);
}

void MainWindow::viewChanged()
{
    syncRulers();
    syncScrollbars();
}

void MainWindow::syncRulers()
{
    if (m_project.last_loaded < 0) {
        m_hRuler->setRange(0, 1);
        m_vRuler->setRange(0, 1);
        return;
    }
    const gerbv_render_info_t &view = m_view->renderInfo();
    // Old ruler rule: mils below 80 px/inch would be unreadable, use inches.
    DisplayUnit rulerUnit = m_unit;
    if (m_unit == DisplayUnit::Mils && view.scaleFactorX < 80) {
        rulerUnit = DisplayUnit::Inches;
    }
    m_rulerUnit = rulerUnit;
    const double width = view.displayWidth / view.scaleFactorX;
    const double height = view.displayHeight / view.scaleFactorY;
    m_hRuler->setRange(toDisplay(view.lowerLeftX, rulerUnit),
                       toDisplay(view.lowerLeftX + width, rulerUnit));
    m_vRuler->setRange(toDisplay(view.lowerLeftY, rulerUnit),
                       toDisplay(view.lowerLeftY + height, rulerUnit));
}

void MainWindow::syncRulersPointer(double x, double y)
{
    m_lastBoardX = x;
    m_lastBoardY = y;
    m_hRuler->setPointer(toDisplay(x, m_rulerUnit));
    m_vRuler->setPointer(toDisplay(y, m_rulerUnit));
}

void MainWindow::syncScrollbars()
{
    if (m_syncingScrollbars || m_project.last_loaded < 0) {
        return;
    }
    const double dpr = m_view->devicePixelRatioF();
    gerbv_render_info_t fit {};
    fit.displayWidth = qRound(m_view->width() * dpr);
    fit.displayHeight = qRound(m_view->height() * dpr);
    if (fit.displayWidth <= 0 || fit.displayHeight <= 0) {
        return;
    }
    m_project.zoom_to_fit_display(fit);

    const gerbv_render_info_t &view = m_view->renderInfo();
    const double fitWidth = fit.displayWidth / fit.scaleFactorX;
    const double fitHeight = fit.displayHeight / fit.scaleFactorY;
    const double viewWidth = view.displayWidth / view.scaleFactorX;
    const double viewHeight = view.displayHeight / view.scaleFactorY;

    m_fitMinX = fit.lowerLeftX;
    m_fitMinY = fit.lowerLeftY;
    m_fitMaxY = fit.lowerLeftY + fitHeight;

    m_syncingScrollbars = true;
    if (viewWidth >= fitWidth) {
        m_hScroll->setRange(0, 0);
    } else {
        m_hScroll->setRange(0, static_cast<int>((fitWidth - viewWidth) * 100));
        m_hScroll->setPageStep(static_cast<int>(viewWidth * 100));
        m_hScroll->setValue(
            static_cast<int>((view.lowerLeftX - fit.lowerLeftX) * 100));
    }
    if (viewHeight >= fitHeight) {
        m_vScroll->setRange(0, 0);
    } else {
        m_vScroll->setRange(0, static_cast<int>((fitHeight - viewHeight) * 100));
        m_vScroll->setPageStep(static_cast<int>(viewHeight * 100));
        m_vScroll->setValue(
            static_cast<int>((m_fitMaxY - (view.lowerLeftY + viewHeight)) * 100));
    }
    m_syncingScrollbars = false;
}

void MainWindow::horizontalScrolled(int value)
{
    if (m_syncingScrollbars) {
        return;
    }
    m_view->setLowerLeft(m_fitMinX + value / 100.0,
                         m_view->renderInfo().lowerLeftY);
}

void MainWindow::verticalScrolled(int value)
{
    if (m_syncingScrollbars) {
        return;
    }
    const gerbv_render_info_t &view = m_view->renderInfo();
    const double viewHeight = view.displayHeight / view.scaleFactorY;
    m_view->setLowerLeft(view.lowerLeftX,
                         m_fitMaxY - value / 100.0 - viewHeight);
}

void MainWindow::logMessage(int level, const QString & /*text*/)
{
    if (level & (GERBV_LOG_ERROR | GERBV_LOG_CRITICAL | GERBV_LOG_WARNING
                 | GERBV_LOG_MESSAGE)) {
        showMessagesPanel();
    }
}

void MainWindow::showMessagesPanel()
{
    m_messagesDock->show();
    m_messagesDock->raise();
}

void MainWindow::clearMessages()
{
    m_objectReport.reset();
    m_messages->clearLog();
}

void MainWindow::updateInspector()
{
    m_inspector->update(m_view->selection(), m_unit);
}

namespace {

/// 30-second render loop, port of callbacks_support_benchmark() (the GDK
/// mode is gone with the GTK backend; both cairo modes are timed).
void benchmarkMode(gerbv_project_t &project, gerbv_render_info_t &renderInfo,
                   const QString &label,
                   const std::function<void(const QString &)> &log)
{
    int iterations = 0;
    const time_t start = std::time(nullptr);
    time_t now = start;
    while (now - 30 < start) {
        cairo_surface_t *surface = cairo_image_surface_create(
            CAIRO_FORMAT_ARGB32, renderInfo.displayWidth,
            renderInfo.displayHeight);
        cairo_t *cr = cairo_create(surface);
        project.render_all_layers_to_cairo_target(cr, renderInfo);
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        ++iterations;
        now = std::time(nullptr);
    }
    log(QString::fromLatin1("%1 mode benchmark: %2 redraws in %3 seconds "
                            "(%4 redraws/second)")
            .arg(label)
            .arg(iterations)
            .arg(static_cast<long>(now - start))
            .arg(static_cast<double>(iterations) /
                 std::max<long>(1, static_cast<long>(now - start))));
}

} // namespace

void MainWindow::updateAlignPossibility()
{
    gerbv_selection_info_t &sel = m_view->selection();
    const unsigned int count = selection_length(&sel);
    int ids[2] = {-1, -1};
    if (count == 2) {
        gerbv_selection_item_t si[2] = {
            selection_get_item_by_index(&sel, 0),
            selection_get_item_by_index(&sel, 1)};
        for (int i = 0; i < 2; ++i) {
            if (const auto loc = gerbv_selection_locate(m_project, si[i])) {
                ids[i] = loc->layerIndex;
            }
        }
    }
    const bool possible = ids[0] >= 0 && ids[1] >= 0 && ids[0] != ids[1];
    // GTK greyed the whole menu item out without a valid selection; opening
    // an empty submenu confused users, so gate the menu itself.
    m_alignMenu->setEnabled(possible);
    m_alignAction1->setEnabled(possible);
    m_alignAction2->setEnabled(possible);
    if (possible) {
        const QString n0 = QString::fromUtf8(m_project.file[ids[0]]->name);
        const QString n1 = QString::fromUtf8(m_project.file[ids[1]]->name);
        m_alignAction1->setText(tr("#%1 %2  >  #%3 %4")
                                    .arg(ids[0] + 1)
                                    .arg(n0)
                                    .arg(ids[1] + 1)
                                    .arg(n1));
        m_alignAction2->setText(tr("#%1 %2  >  #%3 %4")
                                    .arg(ids[1] + 1)
                                    .arg(n1)
                                    .arg(ids[0] + 1)
                                    .arg(n0));
    } else {
        m_alignAction1->setText(QString());
        m_alignAction2->setText(QString());
    }
}

void MainWindow::alignLayers(int secondToFirst)
{
    gerbv_selection_info_t &sel = m_view->selection();
    if (selection_length(&sel) != 2) {
        return;
    }
    const gerbv_selection_item_t item[2] = {
        selection_get_item_by_index(&sel, 0),
        selection_get_item_by_index(&sel, 1)};
    std::optional<gerbv_selection_item_location> loc[2] = {
        gerbv_selection_locate(m_project, item[0]),
        gerbv_selection_locate(m_project, item[1])};
    if (!loc[0] || !loc[1] || loc[0]->file == loc[1]->file) {
        return;
    }
    gerbv_fileinfo_t *fi[2] = {loc[0]->file, loc[1]->file};

    double x[2] = {0, 0};
    double y[2] = {0, 0};
    for (int i = 0; i < 2; ++i) {
        gerbv_net_t *net = loc[i]->net;
        switch (net->aperture_state) {
        case GERBV_APERTURE_STATE_FLASH:
            x[i] = net->stop_x;
            y[i] = net->stop_y;
            break;
        case GERBV_APERTURE_STATE_ON:
            switch (net->interpolation) {
            case GERBV_INTERPOLATION_LINEARx1:
            case GERBV_INTERPOLATION_LINEARx10:
            case GERBV_INTERPOLATION_LINEARx01:
            case GERBV_INTERPOLATION_LINEARx001:
                x[i] = (net->stop_x + net->start_x) / 2;
                y[i] = (net->stop_y + net->start_y) / 2;
                break;
            case GERBV_INTERPOLATION_CW_CIRCULAR:
            case GERBV_INTERPOLATION_CCW_CIRCULAR:
                x[i] = net->cirseg->cp_x;
                y[i] = net->cirseg->cp_y;
                break;
            default:
                GERB_COMPILE_ERROR("Can't align by this type of object");
                return;
            }
            break;
        default:
            GERB_COMPILE_ERROR("Can't align by this type of object");
            return;
        }
        gerbv_transform_coord(x + i, y + i, &loc[i]->file->transform);
    }

    if (secondToFirst) {
        fi[1]->transform.translateX += x[0] - x[1];
        fi[1]->transform.translateY += y[0] - y[1];
    } else {
        fi[0]->transform.translateX += x[1] - x[0];
        fi[0]->transform.translateY += y[1] - y[0];
    }
    m_view->refresh();
    refreshLayers();
}

void MainWindow::analyzeGerbers()
{
    AnalyzeDialog dialog(AnalyzeDialog::Kind::Gerber, &m_project, m_unit, this);
    dialog.exec();
}

void MainWindow::analyzeDrills()
{
    AnalyzeDialog dialog(AnalyzeDialog::Kind::Drill, &m_project, m_unit, this);
    dialog.exec();
}

void MainWindow::runBenchmark()
{
    const auto answer = QMessageBox::question(
        this, tr("Performance benchmark"),
        tr("Application will be unresponsive for 1 minute! Run performance "
           "benchmark?"));
    if (answer != QMessageBox::Yes) {
        return;
    }

    auto log = [this](const QString &text) {
        m_messages->appendMessage(GERBV_LOG_MESSAGE, text);
        showMessagesPanel();
    };

    gerbv_render_info_t renderInfo {};
    renderInfo.renderType = GERBV_RENDER_TYPE_CAIRO_NORMAL;
    renderInfo.displayWidth = 640;
    renderInfo.displayHeight = 480;
    m_project.zoom_to_fit_display(renderInfo);

    log(tr("Running full zoom benchmark..."));
    benchmarkMode(m_project, renderInfo, tr("NORMAL (=Cairo)"), log);

    log(tr("Running x5 zoom benchmark..."));
    renderInfo.lowerLeftX +=
        (renderInfo.displayWidth / renderInfo.scaleFactorX) / 3.0;
    renderInfo.lowerLeftY +=
        (renderInfo.displayHeight / renderInfo.scaleFactorY) / 3.0;
    renderInfo.scaleFactorX *= 5;
    renderInfo.scaleFactorY *= 5;
    renderInfo.renderType = GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY;
    benchmarkMode(m_project, renderInfo, tr("HIGH QUALITY (=Cairo)"), log);
}

void MainWindow::printPage()
{
    if (m_project.last_loaded < 0) {
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    QPrintDialog dialog(&printer, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    QPainter painter(&printer);
    const QRectF page = painter.viewport();
    if (page.width() <= 0 || page.height() <= 0) {
        return;
    }

    // Same construction as the GTK print handler: 100% scale at the
    // device resolution, then translate-to-fit; the vector render is
    // rasterized into the page rectangle.
    gerbv_render_info_t renderInfo {};
    const double dpi = printer.resolution() > 0 ? printer.resolution() : 72.0;
    renderInfo.scaleFactorX = dpi;
    renderInfo.scaleFactorY = dpi;
    renderInfo.renderType = GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY;
    renderInfo.displayWidth = static_cast<int>(page.width());
    renderInfo.displayHeight = static_cast<int>(page.height());
    m_project.translate_to_fit_display(renderInfo);

    QImage image(static_cast<int>(page.width()),
                 static_cast<int>(page.height()),
                 QImage::Format_ARGB32_Premultiplied);
    cairo_surface_t *surface = cairo_image_surface_create_for_data(
        image.bits(), CAIRO_FORMAT_ARGB32, image.width(), image.height(),
        image.bytesPerLine());
    cairo_t *cr = cairo_create(surface);
    m_project.render_all_layers_to_cairo_target_for_vector_output(cr,
                                                                  renderInfo);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);

    painter.drawImage(page, image);
}

void MainWindow::showObjectProperties()
{
    const int index = activeLayer();
    gerbv_selection_info_t &sel = m_view->selection();
    if (index < 0 || selection_length(&sel) == 0) {
        QMessageBox::warning(
            this, tr("QGerbV Alert"),
            tr("Objects must be selected using the pointer tool before you "
               "can view the object properties."));
        return;
    }

    showMessagesPanel();
    for (unsigned int i = 0; i < selection_length(&sel); ++i) {
        const gerbv_selection_item_t item =
            selection_get_item_by_index(&sel, i);
        const std::optional<gerbv_selection_item_location> loc =
            gerbv_selection_locate(m_project, item);
        if (!loc) {
            /* Stale item (e.g. the layer was reloaded with fewer nets):
               self-heals — just ignore it. */
            continue;
        }
        const bool spaced =
            loc->net->interpolation == GERBV_INTERPOLATION_PAREA_START
            || loc->net->aperture_state == GERBV_APERTURE_STATE_ON
            || loc->net->aperture_state == GERBV_APERTURE_STATE_FLASH;
        if (i != 0 && spaced) {
            m_messages->appendMessage(GERBV_LOG_MESSAGE, QString());
        }
        const QStringList lines = m_objectReport.build(*loc, m_project,
                                                       m_unit);
        for (const QString &line : lines) {
            m_messages->appendMessage(GERBV_LOG_MESSAGE, line);
        }
    }
    m_messages->appendMessage(
        GERBV_LOG_MESSAGE,
        QStringLiteral("---------------------------------------"));
}

bool MainWindow::confirmDeleteObjects()
{
    if (!m_project.check_before_delete) {
        return true;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("QGerbV Alert"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *label = new QLabel(&dialog);
    label->setTextFormat(Qt::RichText);
    label->setWordWrap(true);
    label->setText(
        tr("<b>Do you want to permanently delete the selected objects from "
           "<i>visible</i> layers?</b><br><br>QGerbV currently has no undo "
           "function, so this action cannot be undone. This action will not "
           "change the saved file unless you save the file afterwards."));
    layout->addWidget(label);
    auto *dontAsk =
        new QCheckBox(tr("Do not show this dialog again."), &dialog);
    layout->addWidget(dontAsk);
    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Yes | QDialogButtonBox::No, &dialog);
    buttons->button(QDialogButtonBox::No)->setDefault(true);
    buttons->button(QDialogButtonBox::No)->setFocus();
    connect(buttons, &QDialogButtonBox::clicked, &dialog,
            [&dialog, buttons](QAbstractButton *button) {
                dialog.done(button == buttons->button(QDialogButtonBox::Yes)
                                ? QDialog::Accepted
                                : QDialog::Rejected);
            });
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    if (dontAsk->isChecked()) {
        m_project.check_before_delete = false;
    }
    return true;
}

void MainWindow::deleteSelectedObjects()
{
    gerbv_selection_info_t &sel = m_view->selection();
    if (selection_length(&sel) == 0) {
        QMessageBox::warning(
            this, tr("QGerbV Alert"),
            tr("Objects must be selected using the pointer tool before they "
               "can be deleted."));
        return;
    }
    if (!confirmDeleteObjects()) {
        return;
    }
    m_view->deleteSelectedObjects();
    m_statusRight->setText(tr("No object selected. Objects can only be "
                              "selected in the active layer."));
    refreshLayers();
}

void MainWindow::about()
{
    QMessageBox::about(
        this, tr("About QGerbV"),
        tr("<h3>QGerbV %1</h3>"
           "<p>A Gerber file viewer (Qt port).</p>"
           "<p>See the GNU General Public License for details.</p>")
            .arg(QString::fromUtf8(GERBV_VERSION_STRING)));
}

void MainWindow::restoreSettings()
{
    // Pre-rename identity: settings must survive the QGerbV rename.
    QSettings settings(QStringLiteral("gerbv"), QStringLiteral("gerbv"));
    if (!m_initialSize.isValid()) {
        restoreGeometry(settings.value(QStringLiteral("window/geometry"))
                            .toByteArray());
    }
    // Dock layout (areas, sizes, visibility) persists via the state blob;
    // unknown docks in an older state are ignored by Qt.
    restoreState(settings.value(QStringLiteral("window/state")).toByteArray());
    if (settings.value(QStringLiteral("window/maximized"), false).toBool()) {
        showMaximized();
    }
    // Clamp: a corrupted settings value must not leave m_unit out of range
    // (the combo would show nothing and coordinates would fall through).
    const int savedUnit = std::clamp(
        settings.value(QStringLiteral("visual/unit"), 0).toInt(),
        static_cast<int>(DisplayUnit::Mils),
        static_cast<int>(DisplayUnit::Inches));
    m_unit = static_cast<DisplayUnit>(savedUnit);
    m_unitCombo->setCurrentIndex(savedUnit);
    // Render quality: the saved setting seeds the project unless a project
    // file was loaded at startup (its renderType wins; applied by
    // applyProjectRenderType() right after this call). The key itself is
    // written only by renderComboChanged(), never here.
    if (!m_projectLoadedFromFile) {
        const int renderIndex =
            settings.value(QStringLiteral("visual/rendering/type"), 1).toInt();
        m_project.renderType = renderIndex == 0
            ? static_cast<int>(GERBV_RENDER_TYPE_CAIRO_NORMAL)
            : static_cast<int>(GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY);
    }
    m_crossAction->setChecked(
        settings.value(QStringLiteral("cross/on/drill/hole"), false).toBool());
    m_view->setCrossOnDrillHoles(m_crossAction->isChecked());
    if (settings.contains(QStringLiteral("background/color"))) {
        m_project.background = qColorToLayerColor(
            QColor(settings.value(QStringLiteral("background/color")).toUInt()));
    }
}

void MainWindow::storeSettings()
{
    m_layerList->saveColumnWidths();
    // Pre-rename identity: settings must survive the QGerbV rename.
    QSettings settings(QStringLiteral("gerbv"), QStringLiteral("gerbv"));
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/state"), saveState());
    settings.setValue(QStringLiteral("window/maximized"), isMaximized());
    settings.setValue(QStringLiteral("visual/unit"), static_cast<int>(m_unit));
    settings.setValue(QStringLiteral("cross/on/drill/hole"),
                      m_crossAction->isChecked());
    settings.setValue(
        QStringLiteral("background/color"),
        (m_project.background.red >> 8) << 16
            | ((m_project.background.green >> 8) << 8)
            | (m_project.background.blue >> 8));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    for (int i = 0; i <= m_project.last_loaded; ++i) {
        if (m_project.file[i] && m_project.file[i]->layer_dirty) {
            const auto answer = QMessageBox::question(
                this, tr("QGerbV Alert"),
                tr("There are unsaved changes. Quit anyway?"));
            if (answer != QMessageBox::Yes) {
                event->ignore();
                return;
            }
            break;
        }
    }
    storeSettings();
    event->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent *event)
{
    QStringList files;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            files.append(url.toLocalFile());
        }
    }
    if (!files.isEmpty()) {
        openFiles(files);
    }
    event->acceptProposedAction();
}