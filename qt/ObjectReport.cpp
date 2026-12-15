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

/** \file ObjectReport.cpp
    \brief Port of the object property reports from callbacks.c. Format
    strings are kept identical so the output matches the GTK app. */

#include "ObjectReport.h"

#include <QString>

#include <cmath>
#include <numbers>
using enum gerbv_layertype_t;


namespace objectReport {
namespace {

/// Per-report state: the display unit and the accumulated line length
/// (old screen.length_sum), which survives across build() calls.
struct ReportState
{
    DisplayUnit unit;
    double lengthSum;
};

double su(const ReportState &state, double inches)
{
    return toDisplay(inches, state.unit);
}

QString ustr(const ReportState &state)
{
    return unitName(state.unit);
}

class LineBuilder
{
public:
    explicit LineBuilder(QStringList &out) : m_out(out) {}

    // fmt is a caller-supplied printf format by design (every call site
    // passes a literal).  Argument-less calls use the non-template overload
    // below and append verbatim: routing them through QString::asprintf
    // would pass a non-literal format string with no format arguments,
    // which -Wformat-security (GCC and clang) flags as a dangerous pattern.
    template <typename... Args>
    void operator()(const char *fmt, Args... args) const
    {
        m_out.append(QString::asprintf(fmt, args...));
    }

    void operator()(const char *text) const
    {
        m_out.append(text);
    }

private:
    QStringList &m_out;
};

void apertureReport(QStringList &out, const ReportState &state,
                    int apertureNum, double &x, double &y,
                    const gerbv_image_t &img, const gerbv_project_t &prj)
{
    const gerbv_aperture_type_t type = img.aperture[apertureNum]->type;
    double *params = img.aperture[apertureNum]->parameter.data();
    const std::vector<gerbv_simplified_amacro_t> &simp = img.aperture[apertureNum]->simplified;
    const gerbv_simplified_amacro_t *sam = simp.empty() ? nullptr : &simp.front();
    LineBuilder msg(out);

    msg("    Aperture used: D%d", apertureNum);
    msg("    Aperture type: %s",
        type == GERBV_APTYPE_MACRO && sam
            ? gerbv_aperture_type_name(sam->type)
            : gerbv_aperture_type_name(type));

    switch (type) {
    case GERBV_APTYPE_CIRCLE:
        msg("    Diameter: %g %s", su(state, params[0]), qUtf8Printable(ustr(state)));
        break;
    case GERBV_APTYPE_RECTANGLE:
    case GERBV_APTYPE_OVAL:
        msg("    Dimensions: %gx%g %s", su(state, params[0]), su(state, params[1]),
            qUtf8Printable(ustr(state)));
        break;
    case GERBV_APTYPE_MACRO:
        // An aperture the parser could not simplify has an empty
        // `simplified` vector (sam == nullptr); the core tolerates it, the
        // report has nothing to show beyond the type line above.
        if (!sam) {
            break;
        }
        switch (sam->type) {
        case GERBV_APTYPE_MACRO_CIRCLE:
            msg("    Diameter: %g %s", su(state, sam->parameter[CIRCLE_DIAMETER]),
                qUtf8Printable(ustr(state)));
            x += sam->parameter[CIRCLE_CENTER_X];
            y += sam->parameter[CIRCLE_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Center: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            break;
        case GERBV_APTYPE_MACRO_OUTLINE:
            msg("    Number of points: %g",
                sam->parameter[OUTLINE_NUMBER_OF_POINTS]);
            x += sam->parameter[OUTLINE_FIRST_X];
            y += sam->parameter[OUTLINE_FIRST_Y];
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Start: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            msg("    Rotation: %g deg",
                sam->parameter[OUTLINE_ROTATION_IDX(sam->parameter)]);
            break;
        case GERBV_APTYPE_MACRO_POLYGON:
            msg("    Number of points: %g",
                sam->parameter[POLYGON_NUMBER_OF_POINTS]);
            msg("    Diameter: %g %s", su(state, sam->parameter[POLYGON_DIAMETER]),
                qUtf8Printable(ustr(state)));
            x += sam->parameter[POLYGON_CENTER_X];
            y += sam->parameter[POLYGON_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Center: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            msg("    Rotation: %g deg", sam->parameter[POLYGON_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_MOIRE:
            msg("    Outside diameter: %g %s",
                su(state, sam->parameter[MOIRE_OUTSIDE_DIAMETER]),
                qUtf8Printable(ustr(state)));
            msg("    Ring thickness: %g %s",
                su(state, sam->parameter[MOIRE_CIRCLE_THICKNESS]),
                qUtf8Printable(ustr(state)));
            msg("    Gap width: %g %s", su(state, sam->parameter[MOIRE_GAP_WIDTH]),
                qUtf8Printable(ustr(state)));
            msg("    Number of rings: %g",
                sam->parameter[MOIRE_NUMBER_OF_CIRCLES]);
            msg("    Crosshair thickness: %g %s",
                su(state, sam->parameter[MOIRE_CROSSHAIR_THICKNESS]),
                qUtf8Printable(ustr(state)));
            msg("    Crosshair length: %g %s",
                su(state, sam->parameter[MOIRE_CROSSHAIR_LENGTH]),
                qUtf8Printable(ustr(state)));
            x += sam->parameter[MOIRE_CENTER_X];
            y += sam->parameter[MOIRE_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Center: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            msg("    Rotation: %g deg", sam->parameter[MOIRE_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_THERMAL:
            msg("    Outside diameter: %g %s",
                su(state, sam->parameter[THERMAL_OUTSIDE_DIAMETER]),
                qUtf8Printable(ustr(state)));
            msg("    Inside diameter: %g %s",
                su(state, sam->parameter[THERMAL_INSIDE_DIAMETER]),
                qUtf8Printable(ustr(state)));
            msg("    Crosshair thickness: %g %s",
                su(state, sam->parameter[THERMAL_CROSSHAIR_THICKNESS]),
                qUtf8Printable(ustr(state)));
            x += sam->parameter[THERMAL_CENTER_X];
            y += sam->parameter[THERMAL_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Center: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            msg("    Rotation: %g deg", sam->parameter[THERMAL_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_LINE20:
            msg("    Width: %g %s", su(state, sam->parameter[LINE20_WIDTH]),
                qUtf8Printable(ustr(state)));
            x += sam->parameter[LINE20_START_X];
            y += sam->parameter[LINE20_START_Y];
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Start: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            x += sam->parameter[LINE20_END_X];
            y += sam->parameter[LINE20_END_Y];
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Stop: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            msg("    Rotation: %g deg", sam->parameter[LINE20_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_LINE21:
            msg("    Width: %g %s", su(state, sam->parameter[LINE21_WIDTH]),
                qUtf8Printable(ustr(state)));
            msg("    Height: %g %s", su(state, sam->parameter[LINE21_HEIGHT]),
                qUtf8Printable(ustr(state)));
            x += sam->parameter[LINE21_CENTER_X];
            y += sam->parameter[LINE21_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Center: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            msg("    Rotation: %g deg", sam->parameter[LINE21_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_LINE22:
            msg("    Width: %g %s", su(state, sam->parameter[LINE22_WIDTH]),
                qUtf8Printable(ustr(state)));
            msg("    Height: %g %s", su(state, sam->parameter[LINE22_HEIGHT]),
                qUtf8Printable(ustr(state)));
            x += sam->parameter[LINE22_LOWER_LEFT_X];
            y += sam->parameter[LINE22_LOWER_LEFT_Y];
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Lower left: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            msg("    Rotation: %g deg", sam->parameter[LINE22_ROTATION]);
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
}

void drillReport(QStringList &out, const ReportState &state,
                 const gerbv_image_t &img, int apertureNum)
{
    const gerbv_aperture_type_t type = img.aperture[apertureNum]->type;
    double *params = img.aperture[apertureNum]->parameter.data();
    LineBuilder msg(out);

    msg("    Tool used: T%d", apertureNum);
    if (type == GERBV_APTYPE_CIRCLE) {
        msg("    Diameter: %g %s", su(state, params[0]),
            qUtf8Printable(ustr(state)));
    }
}

void netLayerFileReport(QStringList &out,
                        const gerbv_selection_item_location &loc)
{
    const gerbv_net_t &net = *loc.net;
    LineBuilder msg(out);
    if (!net.label.empty()) {
        msg("    Net label: %s", net.label.c_str());
    }
    if (!net.layer->name.empty()) {
        msg("    Layer name: %s", net.layer->name.c_str());
    }
    msg("    In file: %s", loc.file->name.c_str());
}

void apertureStateReport(QStringList &out, ReportState &state,
                         const gerbv_selection_item_location &loc,
                         const gerbv_project_t &prj)
{
    gerbv_net_t &net = *loc.net;
    const gerbv_image_t &img = *loc.image;
    const gerbv_layertype_t layerType = img.layertype;
    bool showLength = false;
    /* Tool 0 is a legal drill tool (T0 may be defined with a C diameter),
       so the plain "> 0" test hid valid T0 holes.  But 0 is also the
       "no aperture selected" value for Gerber and pick-and-place nets and
       for deleted nets, and apertureReport()/drillReport() dereference
       the table entry unguarded -- so validity is "in range and the
       aperture table actually has it" (same pattern as draw.cpp's flash
       path). */
    bool apertureIsValid = net.aperture >= 0
	&& img.aperture[net.aperture] != nullptr;
    double x = 0, y = 0, len = 0;
    LineBuilder msg(out);

    switch (net.aperture_state) {
    case GERBV_APERTURE_STATE_OFF:
        break;
    case GERBV_APERTURE_STATE_ON:
        switch (net.interpolation) {
        case GERBV_INTERPOLATION_LINEARx1:
        case GERBV_INTERPOLATION_LINEARx10:
        case GERBV_INTERPOLATION_LINEARx01:
        case GERBV_INTERPOLATION_LINEARx001:
            msg(layerType != GERBV_LAYERTYPE_DRILL ? "Object type: Line"
                                                   : "Object type: Slot (drilled)");
            len = std::hypot(net.start_x - net.stop_x,
                             net.start_y - net.stop_y);
            showLength = true;
            break;
        case GERBV_INTERPOLATION_CW_CIRCULAR:
        case GERBV_INTERPOLATION_CCW_CIRCULAR:
            msg("Object type: Arc");
            len = std::numbers::pi * net.cirseg->width
                  * (std::fabs(net.cirseg->angle1 - net.cirseg->angle2)
                     / 360.0);
            showLength = true;
            break;
        default:
            msg("Object type: Unknown");
            break;
        }

        if (layerType != GERBV_LAYERTYPE_DRILL) {
            msg("    Exposure: On");
        }
        if (apertureIsValid) {
            if (layerType != GERBV_LAYERTYPE_DRILL) {
                apertureReport(out, state, net.aperture,
                               net.start_x, net.start_y, img, prj);
            } else {
                drillReport(out, state, img, net.aperture);
            }
        }

        x = net.start_x;
        y = net.start_y;
        gerbv_transform_coord_for_image(&x, &y, &img, &prj);
        msg("    Start: (%g, %g) %s", su(state, x), su(state, y),
            qUtf8Printable(ustr(state)));

        x = net.stop_x;
        y = net.stop_y;
        gerbv_transform_coord_for_image(&x, &y, &img, &prj);
        msg("    Stop: (%g, %g) %s", su(state, x), su(state, y),
            qUtf8Printable(ustr(state)));

        switch (net.interpolation) {
        case GERBV_INTERPOLATION_CW_CIRCULAR:
        case GERBV_INTERPOLATION_CCW_CIRCULAR:
            x = net.cirseg->cp_x;
            y = net.cirseg->cp_y;
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Center: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));

            x = net.cirseg->width / 2;
            y = x;
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Radius: %g %s", su(state, x),
                qUtf8Printable(ustr(state)));

            msg("    Angle: %g deg",
                std::fabs(net.cirseg->angle1 - net.cirseg->angle2));
            msg("    Angles: (%g, %g) deg", net.cirseg->angle1,
                net.cirseg->angle2);
            msg("    Direction: %s",
                net.interpolation == GERBV_INTERPOLATION_CW_CIRCULAR
                    ? "CW"
                    : "CCW");
            break;
        default:
            break;
        }

        if (showLength) {
            gerbv_aperture_t *aper = img.aperture[net.aperture].get();
            if (layerType == GERBV_LAYERTYPE_DRILL && apertureIsValid
                && aper->type == GERBV_APTYPE_CIRCLE) {
                msg("    Slot length: %g %s", su(state, len + aper->parameter[0]),
                    qUtf8Printable(ustr(state)));
            }
            state.lengthSum += len;
            msg("    Length: %g (sum: %g) %s", su(state, len),
                su(state, state.lengthSum), qUtf8Printable(ustr(state)));
        }

        netLayerFileReport(out, loc);
        break;

    case GERBV_APERTURE_STATE_FLASH:
        msg(layerType != GERBV_LAYERTYPE_DRILL
                ? "Object type: Flashed aperture"
                : "Object type: Drill");
        if (apertureIsValid) {
            if (layerType != GERBV_LAYERTYPE_DRILL) {
                apertureReport(out, state, net.aperture,
                               net.stop_x, net.stop_y, img, prj);
            } else {
                drillReport(out, state, img, net.aperture);
            }
        }
        x = net.stop_x;
        y = net.stop_y;
        gerbv_transform_coord_for_image(&x, &y, &img, &prj);
        msg("    Location: (%g, %g) %s", su(state, x), su(state, y),
            qUtf8Printable(ustr(state)));
        netLayerFileReport(out, loc);
        break;
    default:
        break;
    }
}

void pareaReport(QStringList &out, const ReportState &state,
                 const gerbv_selection_item_location &loc,
                 const gerbv_project_t &prj)
{
    const gerbv_net_t &net = *loc.net;
    const gerbv_image_t &img = *loc.image;
    if (net.interpolation != GERBV_INTERPOLATION_PAREA_START) {
        return;
    }
    std::vector<gerbv_net_t> *netlist = loc.netlist;
    size_t index = loc.index;
    unsigned int c = 0;
    for (size_t i = index + 1; i < netlist->size(); i++) {
        if ((*netlist)[i].interpolation == GERBV_INTERPOLATION_PAREA_END) {
            break;
        }
        c++;
    }
    LineBuilder msg(out);
    msg("    Number of vertices: %u", c - 1);

    gerbv_interpolation_t interPrev = net.interpolation;
    for (size_t i = index + 1; i < netlist->size()
         && (*netlist)[i].interpolation != GERBV_INTERPOLATION_PAREA_END;
         i++) {
        gerbv_net_t *n = &(*netlist)[i];
        double x = 0, y = 0;
        switch (n->interpolation) {
        case GERBV_INTERPOLATION_LINEARx1:
            if (interPrev != n->interpolation) {
                x = n->start_x;
                y = n->start_y;
                gerbv_transform_coord_for_image(&x, &y, &img, &prj);
                msg("    Line from: (%g, %g) %s", su(state, x), su(state, y),
                    qUtf8Printable(ustr(state)));
            }
            x = n->stop_x;
            y = n->stop_y;
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("        Line to: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            break;
        case GERBV_INTERPOLATION_CW_CIRCULAR:
        case GERBV_INTERPOLATION_CCW_CIRCULAR:
            x = n->start_x;
            y = n->start_y;
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("    Arc from: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            x = n->stop_x;
            y = n->stop_y;
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("        Arc to: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            x = n->cirseg->cp_x;
            y = n->cirseg->cp_y;
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("        Center: (%g, %g) %s", su(state, x), su(state, y),
                qUtf8Printable(ustr(state)));
            x = n->cirseg->width;
            y = n->cirseg->height;
            gerbv_transform_coord_for_image(&x, &y, &img, &prj);
            msg("        Radius: %g %s", su(state, x) / 2,
                qUtf8Printable(ustr(state)));
            msg("        Angle: %g deg",
                std::fabs(n->cirseg->angle1 - n->cirseg->angle2));
            msg("        Angles: (%g, %g) deg", n->cirseg->angle1,
                n->cirseg->angle2);
            msg("        Direction: %s",
                n->interpolation == GERBV_INTERPOLATION_CW_CIRCULAR
                    ? "CW"
                    : "CCW");
            break;
        default:
            msg("       Skipping interpolation: %s",
                gerbv_interpolation_name(n->interpolation));
            break;
        }
        interPrev = n->interpolation;
    }
}

} // namespace

QStringList Builder::build(const gerbv_selection_item_location &loc,
                           const gerbv_project_t &project, DisplayUnit unit)
{
    ReportState state {unit, m_lengthSum};
    QStringList out;
    if (loc.net->interpolation == GERBV_INTERPOLATION_PAREA_START) {
        out.append("Object type: Polygon");
        pareaReport(out, state, loc, project);
        netLayerFileReport(out, loc);
    } else {
        apertureStateReport(out, state, loc, project);
    }
    m_lengthSum = state.lengthSum;
    return out;
}

void Builder::reset()
{
    m_lengthSum = 0.0;
}

} // namespace objectReport