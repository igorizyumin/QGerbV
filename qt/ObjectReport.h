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

/** \file ObjectReport.h
    \brief Text report about a selected object, ported from the report
    helpers of callbacks.c (aperture_state_report & friends). */

#ifndef OBJECTREPORT_H
#define OBJECTREPORT_H

#include "selection.h"
#include "Units.h"

#include <QStringList>

#include <gerbv.h>

namespace objectReport {

/// Builds the text report for one selected object. The report accumulates
/// the line length across build() calls (old screen.length_sum); call
/// reset() when the message pane is cleared.
class Builder
{
public:
    /// Build the report lines for one selected object, resolved from a
    /// selection item against @a project.
    QStringList build(const gerbv_selection_item_location &loc,
                      const gerbv_project_t &project, DisplayUnit unit);

    /// Forget the accumulated line length.
    void reset();

private:
    double m_lengthSum = 0.0;
};

} // namespace objectReport

#endif // OBJECTREPORT_H