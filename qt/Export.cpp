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

/** \file Export.cpp */

#include "Export.h"

#include "config.h"

#include <QByteArray>

#include <iostream>
#include <print>
using enum gerbv_render_types_t;


namespace gerbvExport {
namespace {

const char *const kTypeNames[] = {"png",    "pdf",   "svg",  "ps",
                                  "rs274x", "drill", "idrill", "dxf"};
const char *const kDefaultFileNames[] = {"output.png", "output.pdf",
                                         "output.svg", "output.ps",
                                         "output.gbx", "output.cnc",
                                         "output.ncp", "output.dxf"};

} // namespace

/// The identity transform, for exports that don't need one.
constexpr gerbv_user_transformation_t kIdentityTransform = {0, 0, 1, 1, 0, false,
                                                            false, false};

const char *typeName(Type type)
{
    return kTypeNames[static_cast<int>(type)];
}

QString defaultFileName(Type type)
{
    return QString::fromLatin1(kDefaultFileNames[static_cast<int>(type)]);
}

int exportProject(gerbv_project_t *project, Type type,
                  const QString &filename, const Options &options)
{
    const QByteArray fileNameUtf8 = filename.toUtf8();

    if (type <= Type::Ps) {
        // Render export: renderInfo construction ported from the old main.c.
        const double dpi = options.dpi > 0 ? options.dpi : 72.0;
        double originX;
        double originY;
        double width;
        double height;
        if (options.renderWidth > 0 && options.renderHeight > 0) {
            originX = options.originX;
            originY = options.originY;
            width = options.renderWidth;
            height = options.renderHeight;
        } else {
            gerbv_render_size_t boundingBox;
            project->get_boundingbox(&boundingBox);
            originX = boundingBox.left;
            originY = boundingBox.top;
            width = boundingBox.right - originX + 0.001;
            height = boundingBox.bottom - originY + 0.001;
            const double border = GERBV_DEFAULT_BORDER_COEFF;
            originX -= (width * border) / 2.0;
            originY -= (height * border) / 2.0;
            width += width * border;
            height += height * border;
            width *= dpi;
            height *= dpi;
            if (width <= 0) {
                width = 1;
            }
            if (height <= 0) {
                height = 1;
            }
        }

        gerbv_render_info_t renderInfo {};
        renderInfo.scaleFactorX = dpi;
        renderInfo.scaleFactorY = dpi;
        renderInfo.lowerLeftX = originX;
        renderInfo.lowerLeftY = originY;
        renderInfo.renderType = options.antialias
                                    ? GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY
                                    : GERBV_RENDER_TYPE_CAIRO_NORMAL;
        renderInfo.displayWidth = static_cast<int>(width);
        renderInfo.displayHeight = static_cast<int>(height);

        switch (type) {
        case Type::Png:
            project->export_png(renderInfo,
                                                fileNameUtf8.constData());
            break;
        case Type::Pdf:
            project->export_pdf(renderInfo,
                                                fileNameUtf8.constData());
            break;
        case Type::Svg:
            project->export_svg_with_options(renderInfo, fileNameUtf8.constData(),
                options.svgLayers);
            break;
        case Type::Ps:
            project->export_postscript(renderInfo,
                                                      fileNameUtf8.constData());
            break;
        default:
            break;
        }
    } else {
        // Geometry export (rs274x/drill/idrill/dxf): merge all layers into
        // one image first, like the old main.c.
        if (project->last_loaded < 0 || !project->file[0]
            || !project->file[0]->image) {
            std::println(std::cerr, "A valid file was not loaded.");
            return 1;
        }

        auto exportImage = project->file[0]->image->duplicate_image(kIdentityTransform);
        for (int i = project->last_loaded; i > 0; i--) {
            if (project->file[i]) {
                project->file[i]->image->copy_image(kIdentityTransform, *exportImage);
            }
        }

        /* Propagate the exporters' failure as a non-zero status, like
           gerbv_project::save_layer_from_index does; the reason is
           already logged by the exporter itself. */
        switch (type) {
        case Type::Rs274x:
            return gerbv_export_rs274x_file_from_image(
                fileNameUtf8.constData(), *exportImage,
                project->file[0]->transform) ? 0 : 1;
        case Type::Drill:
            return gerbv_export_drill_file_from_image(
                fileNameUtf8.constData(), *exportImage,
                project->file[0]->transform) ? 0 : 1;
        case Type::IdRill:
            return gerbv_export_isel_drill_file_from_image(
                fileNameUtf8.constData(), *exportImage,
                project->file[0]->transform) ? 0 : 1;
        case Type::Dxf:
            return gerbv_export_dxf_file_from_image(
                fileNameUtf8.constData(), *exportImage,
                project->file[0]->transform) ? 0 : 1;
        default:
            break;
        }
    }
    return 0;
}

} // namespace gerbvExport