/*
 * Qt6 frontend for gerbv
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see
 * <https://www.gnu.org/licenses/>.
 */

/** \file ProjectFile.h
    \brief Loading and saving of gerbv project files (JSON).

    Project files are JSON documents parsed with QJsonDocument; they store
    the background color, the render type and, per layer, the file name
    (relative to the project file when possible), color, alpha, visibility,
    inversion, transform and the file attributes handed to the parser. */

#ifndef GERBV_PROJECTFILE_H
#define GERBV_PROJECTFILE_H

#include <QString>

#include "gerbv.h"

namespace projectfile {

//! True when \a path holds a gerbv project document (JSON object with
//! "format": "gerbv-project").
bool isGerbvProject(const QString &path);

//! Loads layers, colors, transforms, attributes and render type from
//! \a filename into \a project. Relative layer paths resolve against the
//! project file's directory. Returns false with \a error set on failure.
bool open(gerbv_project_t &project, const QString &filename,
          QString *error);

//! Writes the project to its current file (project.project). Returns false
//! with \a error set when there is no current file or writing fails.
bool save(gerbv_project_t &project, QString *error);

//! Writes the project to \a filename and makes it the current file.
bool saveAs(gerbv_project_t &project, const QString &filename,
            QString *error);

} // namespace projectfile

#endif // GERBV_PROJECTFILE_H