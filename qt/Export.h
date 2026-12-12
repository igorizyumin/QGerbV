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

/** \file Export.h
    \brief Headless project export, shared by the CLI and the GUI export
    dialog. Mirrors the -x handling of the old main.c. */

#ifndef EXPORT_H
#define EXPORT_H

#include <QString>

#include <gerbv.h>

namespace gerbvExport {

enum class Type { Png, Pdf, Svg, Ps, Rs274x, Drill, IdRill, Dxf };

struct Options {
    bool antialias = false;
    bool svgLayers = false;
    /// 0 = autoscale at 72 dpi (CLI default); otherwise the requested DPI.
    double dpi = 0;
    /// Explicit output size in pixels; 0 = autoscale from the bounding box
    /// (with the default border coefficient).
    int renderWidth = 0;
    int renderHeight = 0;
    /// Lower-left origin in board inches (used with an explicit size).
    double originX = 0;
    double originY = 0;
};

/// Number of export types (indices into typeName()).
constexpr int kTypeCount = 8;

const char *typeName(Type type);
QString defaultFileName(Type type);

/// Export the project; returns 0 on success, 1 on error.
int exportProject(gerbv_project_t *project, Type type,
                  const QString &filename, const Options &options);

} // namespace gerbvExport

#endif // EXPORT_H