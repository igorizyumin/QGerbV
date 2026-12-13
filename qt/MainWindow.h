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

/** \file MainWindow.h
    \brief Main application window: menus, toolbar, dock panels, view area
    with rulers/scrollbars and status bar. Replaces the GTK window tree built
    in interface.c. */

#ifndef MAINWINDOW_H
#define MAINWINDOW_H
#include "BoardView.h"
#include "Export.h"
#include "ObjectReport.h"

#include <QMainWindow>
#include <QSize>
#include <QStringList>

#include <memory>

#include "Export.h"
#include "Units.h"

#include <gerbv.h>

class QAction;
class QActionGroup;
class BoardView;
class QComboBox;
class QLabel;
class QMenu;
class QScrollBar;
class QDockWidget;
class QToolBar;
class QWidget;
class LayerList;
class MessagesPane;
class ObjectInspector;
class RulerWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    /// The window borrows the project; the caller keeps it alive for at
    /// least as long as the window (main() declares it before the window,
    /// so the window is destroyed first).
    /// initialSize (if valid) wins over the stored window geometry.
    /// projectLoadedFromFile: a project file was loaded before the window
    /// was created (e.g. a CLI .gvp); its renderType then wins over the
    /// persisted render-quality setting at startup.
    explicit MainWindow(gerbv_project_t &project,
                        QWidget *parent = nullptr,
                        const QSize &initialSize = QSize(),
                        bool projectLoadedFromFile = false);
    ~MainWindow() override;

    void openFiles(const QStringList &filenames);

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void openFilesDialog();
    void newProject();
    void saveProject();
    void saveProjectAs();
    void saveLayer();
    void saveLayerAs();
    void revertAll();
    void exportRender(gerbvExport::Type type);
    void exportGeometry(gerbvExport::Type type, bool merge);
    void about();
    void printPage();
    void analyzeGerbers();
    void alignLayers(int secondToFirst);
    void updateAlignPossibility();
    void analyzeDrills();
    void runBenchmark();
    void showObjectProperties();
    void deleteSelectedObjects();
    void showBoardPosition(double x, double y);
    void toggleLayerVisibility(int index);
    void moveLayerUp();
    void moveLayerDown();
    void removeLayer();
    void invertLayerColor();
    void changeLayerColor();
    void changeBackgroundColor();
    void reloadLayer();
    void editFileFormat();
    void layerColorRequested(int index);
    void layerContextMenu(int index, const QPoint &globalPos);
    void setSelectedLayersVisible(bool visible);
    void activeLayerChanged(int index);
    void unitComboChanged(int index);
    void renderComboChanged(int index);
    void viewChanged();
    void horizontalScrolled(int value);
    void verticalScrolled(int value);
    void logMessage(int level, const QString &text);
    void clearMessages();
    void updateInspector();

private:
    void createMenus();
    void createToolBar();
    void createDocks();
    void showMessagesPanel();
    void createViewArea();
    void createStatusBar();
    void restoreSettings();
    void storeSettings();
    void updateTitle();
    void updateLayerDependentState();
    void refreshLayers();
    void updateAnalyzeEnablement();
    void syncRulers();
    void syncRulersPointer(double x, double y);
    void syncScrollbars();
    void exportGeometryForLayer(gerbvExport::Type type, int index,
                                const QString &filename);
    void exportMergedGeometry(gerbvExport::Type type,
                              const QString &filename);
    int activeLayer() const;
    /// The selected (or, failing that, the active) layer rows, valid ones
    /// ascending — the group the layer operations act on.
    QList<int> selectedLayerRows() const;
    void moveSelectedLayers(int direction);
    /// Realizes @a target as the new project order, one change_layer_order
    /// step per layer, mirroring each step into the BoardView selection.
    /// Returns whether anything moved.
    bool applyLayerOrder(const QList<gerbv_fileinfo_t *> &target);
    void setStatusRight(const QString &text);
    bool confirmDeleteObjects();
    void updateStatusCoords();
    static QString statusHintForTool(BoardView::Tool tool);
    /// Applies the project's render type to the view and the render-type
    /// combo.
    void applyProjectRenderType();

    gerbv_project_t &m_project;
    objectReport::Builder m_objectReport;
    BoardView *m_view = nullptr;
    LayerList *m_layerList = nullptr;
    MessagesPane *m_messages = nullptr;
    ObjectInspector *m_inspector = nullptr;
    QDockWidget *m_layersDock = nullptr;
    QDockWidget *m_messagesDock = nullptr;
    QDockWidget *m_inspectorDock = nullptr;
    QComboBox *m_renderCombo = nullptr;
    QComboBox *m_unitCombo = nullptr;
    QToolBar *m_toolBar = nullptr;
    RulerWidget *m_hRuler = nullptr;
    RulerWidget *m_vRuler = nullptr;
    QScrollBar *m_hScroll = nullptr;
    QScrollBar *m_vScroll = nullptr;
    QLabel *m_statusCoords = nullptr;
    QLabel *m_statusRight = nullptr;

    QAction *m_showToolbarAction = nullptr;
    QAction *m_fullscreenAction = nullptr;
    QAction *m_showSelectionAction = nullptr;
    QAction *m_crossAction = nullptr;
    QAction *m_zoomInAction = nullptr;
    QAction *m_zoomOutAction = nullptr;
    QAction *m_fitAction = nullptr;
    QList<QAction *> m_layerVisibilityActions;
    QList<QAction *> m_layerSensitiveActions;
    QList<QAction *> m_toolActions;
    QActionGroup *m_unitGroup = nullptr;
    QActionGroup *m_renderGroup = nullptr;
    QActionGroup *m_toolGroup = nullptr;
    QMenu *m_layerMenu = nullptr;
    QMenu *m_editMenu = nullptr;
    QMenu *m_alignMenu = nullptr;
    QAction *m_alignAction1 = nullptr;
    QAction *m_alignAction2 = nullptr;
    QAction *m_changeColorAction = nullptr;
    QAction *m_editFormatAction = nullptr;
    QAction *m_showSelectedAction = nullptr;
    QAction *m_hideSelectedAction = nullptr;
    QAction *m_analyzeGerbersAction = nullptr;
    QAction *m_analyzeDrillsAction = nullptr;

    QSize m_initialSize;
    bool m_projectLoadedFromFile = false;
    DisplayUnit m_unit = DisplayUnit::Mils;
    DisplayUnit m_rulerUnit = DisplayUnit::Mils;
    bool m_syncingScrollbars = false;
    double m_lastBoardX = std::nan("");
    double m_lastBoardY = std::nan("");
    double m_fitMinX = 0.0;
    double m_fitMinY = 0.0;
    double m_fitMaxY = 0.0;
};

#endif // MAINWINDOW_H