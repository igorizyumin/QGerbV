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

/** \file ObjectInspector.h
    \brief Dock panel listing the properties of every selected object,
    updated live from the board view's selection. */

#ifndef OBJECTINSPECTOR_H
#define OBJECTINSPECTOR_H

#include "ObjectReport.h"
#include "Units.h"

#include <QWidget>

#include "selection.h"

class QTextEdit;

/** Read-only property view for the current selection: one section per
    selected object, built with objectReport::Builder — the same report
    text the "Object properties" action prints to the messages pane.
    Selection entries on hidden layers are listed too (selection survives
    hiding); entries that no longer resolve against the project (e.g. the
    layer was reloaded with fewer nets) are skipped, and the placeholder
    shows when nothing resolves. */
class ObjectInspector : public QWidget
{
    Q_OBJECT
public:
    explicit ObjectInspector(gerbv_project_t &project,
                             QWidget *parent = nullptr);

    /// Rebuild the view from @a selection in the given display unit.
    void update(gerbv_selection_info_t &selection, DisplayUnit unit);

private:
    void showPlaceholder();

    gerbv_project_t &m_project;
    /// Own Builder: the length-sum accumulates across the items of one
    /// rebuild, independent of the messages pane's Builder.
    objectReport::Builder m_report;
    QTextEdit *m_text = nullptr;
};

#endif // OBJECTINSPECTOR_H