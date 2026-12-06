// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file ObjectReport.h
    \brief Text report about a selected object, ported from the report
    helpers of callbacks.c (aperture_state_report & friends). */

#ifndef OBJECTREPORT_H
#define OBJECTREPORT_H

#include "Units.h"

#include <QStringList>

#include <gerbv.h>

namespace objectReport {

//! Accumulated line length across reports (old screen.length_sum); reset
    // when the message pane is cleared.
void resetLengthSum();

/// Build the report lines for one selected object.
QStringList build(gerbv_net_t *net, gerbv_image_t *img,
                  gerbv_project_t *project, DisplayUnit unit);

} // namespace objectReport

#endif // OBJECTREPORT_H