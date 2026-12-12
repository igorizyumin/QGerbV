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

/** \file AnalyzeDialog.h
    \brief The two "Analyze" report dialogs (Gerber codes / drill codes),
    ported from callbacks_analyze_active_gerbers_activate() and
    callbacks_analyze_active_drill_activate(). */

#ifndef ANALYZEDIALOG_H
#define ANALYZEDIALOG_H

#include <QDialog>

#include "Units.h"

#include <gerbv.h>

class AnalyzeDialog : public QDialog
{
    Q_OBJECT
public:
    enum class Kind { Gerber, Drill };

    AnalyzeDialog(Kind kind, gerbv_project_t *project, DisplayUnit unit,
                  QWidget *parent = nullptr);
    ~AnalyzeDialog() override;
};

#endif // ANALYZEDIALOG_H