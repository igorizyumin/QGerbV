// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file ObjectReport.cpp
    \brief Port of the object property reports from callbacks.c. Format
    strings are kept identical so the output matches the GTK app. */

#include "ObjectReport.h"

#include <QString>

#include <cmath>

namespace objectReport {
namespace {

double s_lengthSum = 0.0;
DisplayUnit s_unit = DisplayUnit::Mils;

double su(double inches)
{
    return toDisplay(inches, s_unit);
}

const char *ustr()
{
    // static so the pointer stays valid for the whole asprintf call
    static QString cache;
    cache = unitName(s_unit);
    return cache.toUtf8().constData();
}

class LineBuilder
{
public:
    explicit LineBuilder(QStringList &out) : m_out(out) {}
    template <typename... Args>
    void operator()(const char *fmt, Args... args) const
    {
        m_out.append(QString::asprintf(fmt, args...));
    }

private:
    QStringList &m_out;
};

void apertureReport(QStringList &out, int apertureNum, double &x, double &y,
                    gerbv_image_t *img, gerbv_project_t *prj)
{
    const gerbv_aperture_type_t type = img->aperture[apertureNum]->type;
    double *params = img->aperture[apertureNum]->parameter;
    const std::vector<gerbv_simplified_amacro_t> &simp = img->aperture[apertureNum]->simplified;
    const gerbv_simplified_amacro_t *sam = simp.empty() ? nullptr : &simp.front();
    LineBuilder msg(out);

    msg("    Aperture used: D%d", apertureNum);
    msg("    Aperture type: %s",
        type == GERBV_APTYPE_MACRO
            ? gerbv_aperture_type_name(sam->type)
            : gerbv_aperture_type_name(type));

    switch (type) {
    case GERBV_APTYPE_CIRCLE:
        msg("    Diameter: %g %s", su(params[0]), ustr());
        break;
    case GERBV_APTYPE_RECTANGLE:
    case GERBV_APTYPE_OVAL:
        msg("    Dimensions: %gx%g %s", su(params[0]), su(params[1]), ustr());
        break;
    case GERBV_APTYPE_MACRO:
        switch (sam->type) {
        case GERBV_APTYPE_MACRO_CIRCLE:
            msg("    Diameter: %g %s", su(sam->parameter[CIRCLE_DIAMETER]),
                ustr());
            x += sam->parameter[CIRCLE_CENTER_X];
            y += sam->parameter[CIRCLE_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Center: (%g, %g) %s", su(x), su(y), ustr());
            break;
        case GERBV_APTYPE_MACRO_OUTLINE:
            msg("    Number of points: %g",
                sam->parameter[OUTLINE_NUMBER_OF_POINTS]);
            x += sam->parameter[OUTLINE_FIRST_X];
            y += sam->parameter[OUTLINE_FIRST_Y];
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Start: (%g, %g) %s", su(x), su(y), ustr());
            msg("    Rotation: %g deg",
                sam->parameter[OUTLINE_ROTATION_IDX(sam->parameter)]);
            break;
        case GERBV_APTYPE_MACRO_POLYGON:
            msg("    Number of points: %g",
                sam->parameter[POLYGON_NUMBER_OF_POINTS]);
            msg("    Diameter: %g %s", su(sam->parameter[POLYGON_DIAMETER]),
                ustr());
            x += sam->parameter[POLYGON_CENTER_X];
            y += sam->parameter[POLYGON_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Center: (%g, %g) %s", su(x), su(y), ustr());
            msg("    Rotation: %g deg", sam->parameter[POLYGON_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_MOIRE:
            msg("    Outside diameter: %g %s",
                su(sam->parameter[MOIRE_OUTSIDE_DIAMETER]), ustr());
            msg("    Ring thickness: %g %s",
                su(sam->parameter[MOIRE_CIRCLE_THICKNESS]), ustr());
            msg("    Gap width: %g %s", su(sam->parameter[MOIRE_GAP_WIDTH]),
                ustr());
            msg("    Number of rings: %g",
                sam->parameter[MOIRE_NUMBER_OF_CIRCLES]);
            msg("    Crosshair thickness: %g %s",
                su(sam->parameter[MOIRE_CROSSHAIR_THICKNESS]), ustr());
            msg("    Crosshair length: %g %s",
                su(sam->parameter[MOIRE_CROSSHAIR_LENGTH]), ustr());
            x += sam->parameter[MOIRE_CENTER_X];
            y += sam->parameter[MOIRE_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Center: (%g, %g) %s", su(x), su(y), ustr());
            msg("    Rotation: %g deg", sam->parameter[MOIRE_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_THERMAL:
            msg("    Outside diameter: %g %s",
                su(sam->parameter[THERMAL_OUTSIDE_DIAMETER]), ustr());
            msg("    Inside diameter: %g %s",
                su(sam->parameter[THERMAL_INSIDE_DIAMETER]), ustr());
            msg("    Crosshair thickness: %g %s",
                su(sam->parameter[THERMAL_CROSSHAIR_THICKNESS]), ustr());
            x += sam->parameter[THERMAL_CENTER_X];
            y += sam->parameter[THERMAL_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Center: (%g, %g) %s", su(x), su(y), ustr());
            msg("    Rotation: %g deg", sam->parameter[THERMAL_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_LINE20:
            msg("    Width: %g %s", su(sam->parameter[LINE20_WIDTH]), ustr());
            x += sam->parameter[LINE20_START_X];
            y += sam->parameter[LINE20_START_Y];
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Start: (%g, %g) %s", su(x), su(y), ustr());
            x += sam->parameter[LINE20_END_X];
            y += sam->parameter[LINE20_END_Y];
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Stop: (%g, %g) %s", su(x), su(y), ustr());
            msg("    Rotation: %g deg", sam->parameter[LINE20_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_LINE21:
            msg("    Width: %g %s", su(sam->parameter[LINE21_WIDTH]), ustr());
            msg("    Height: %g %s", su(sam->parameter[LINE21_HEIGHT]), ustr());
            x += sam->parameter[LINE21_CENTER_X];
            y += sam->parameter[LINE21_CENTER_Y];
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Center: (%g, %g) %s", su(x), su(y), ustr());
            msg("    Rotation: %g deg", sam->parameter[LINE21_ROTATION]);
            break;
        case GERBV_APTYPE_MACRO_LINE22:
            msg("    Width: %g %s", su(sam->parameter[LINE22_WIDTH]), ustr());
            msg("    Height: %g %s", su(sam->parameter[LINE22_HEIGHT]), ustr());
            x += sam->parameter[LINE22_LOWER_LEFT_X];
            y += sam->parameter[LINE22_LOWER_LEFT_Y];
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Lower left: (%g, %g) %s", su(x), su(y), ustr());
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

void drillReport(QStringList &out, gerbv_image_t *img, int apertureNum)
{
    const gerbv_aperture_type_t type = img->aperture[apertureNum]->type;
    double *params = img->aperture[apertureNum]->parameter;
    LineBuilder msg(out);

    msg("    Tool used: T%d", apertureNum);
    if (type == GERBV_APTYPE_CIRCLE) {
        msg("    Diameter: %g %s", su(params[0]), ustr());
    }
}

void netLayerFileReport(QStringList &out, gerbv_net_t *net,
                        gerbv_image_t *img, gerbv_project_t *prj)
{
    LineBuilder msg(out);
    if (!net->label.empty()) {
        msg("    Net label: %s", net->label.c_str());
    }
    if (!net->layer->name.empty()) {
        msg("    Layer name: %s", net->layer->name.c_str());
    }
    for (int i = 0; i <= prj->last_loaded; i++) {
        if (img == prj->file[i]->image.get()) {
            msg("    In file: %s", prj->file[i]->name.c_str());
        }
    }
}

void apertureStateReport(QStringList &out, gerbv_net_t *net,
                         gerbv_image_t *img, gerbv_project_t *prj)
{
    const gerbv_layertype_t layerType = img->layertype;
    bool showLength = false;
    bool apertureIsValid = net->aperture > 0;
    double x = 0, y = 0, len = 0;
    LineBuilder msg(out);

    switch (net->aperture_state) {
    case GERBV_APERTURE_STATE_OFF:
        break;
    case GERBV_APERTURE_STATE_ON:
        switch (net->interpolation) {
        case GERBV_INTERPOLATION_LINEARx1:
        case GERBV_INTERPOLATION_LINEARx10:
        case GERBV_INTERPOLATION_LINEARx01:
        case GERBV_INTERPOLATION_LINEARx001:
            msg(layerType != GERBV_LAYERTYPE_DRILL ? "Object type: Line"
                                                   : "Object type: Slot (drilled)");
            len = std::hypot(net->start_x - net->stop_x,
                             net->start_y - net->stop_y);
            showLength = true;
            break;
        case GERBV_INTERPOLATION_CW_CIRCULAR:
        case GERBV_INTERPOLATION_CCW_CIRCULAR:
            msg("Object type: Arc");
            len = M_PI * net->cirseg->width
                  * (std::fabs(net->cirseg->angle1 - net->cirseg->angle2)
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
                apertureReport(out, net->aperture,
                               net->start_x, net->start_y, img, prj);
            } else {
                drillReport(out, img, net->aperture);
            }
        }

        x = net->start_x;
        y = net->start_y;
        gerbv_transform_coord_for_image(&x, &y, img, prj);
        msg("    Start: (%g, %g) %s", su(x), su(y), ustr());

        x = net->stop_x;
        y = net->stop_y;
        gerbv_transform_coord_for_image(&x, &y, img, prj);
        msg("    Stop: (%g, %g) %s", su(x), su(y), ustr());

        switch (net->interpolation) {
        case GERBV_INTERPOLATION_CW_CIRCULAR:
        case GERBV_INTERPOLATION_CCW_CIRCULAR:
            x = net->cirseg->cp_x;
            y = net->cirseg->cp_y;
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Center: (%g, %g) %s", su(x), su(y), ustr());

            x = net->cirseg->width / 2;
            y = x;
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Radius: %g %s", su(x), ustr());

            msg("    Angle: %g deg",
                std::fabs(net->cirseg->angle1 - net->cirseg->angle2));
            msg("    Angles: (%g, %g) deg", net->cirseg->angle1,
                net->cirseg->angle2);
            msg("    Direction: %s",
                net->interpolation == GERBV_INTERPOLATION_CW_CIRCULAR
                    ? "CW"
                    : "CCW");
            break;
        default:
            break;
        }

        if (showLength) {
            gerbv_aperture_t *aper = img->aperture[net->aperture].get();
            if (layerType == GERBV_LAYERTYPE_DRILL && apertureIsValid
                && aper->type == GERBV_APTYPE_CIRCLE) {
                msg("    Slot length: %g %s", su(len + aper->parameter[0]),
                    ustr());
            }
            s_lengthSum += len;
            msg("    Length: %g (sum: %g) %s", su(len), su(s_lengthSum),
                ustr());
        }

        netLayerFileReport(out, net, img, prj);
        break;

    case GERBV_APERTURE_STATE_FLASH:
        msg(layerType != GERBV_LAYERTYPE_DRILL
                ? "Object type: Flashed aperture"
                : "Object type: Drill");
        if (apertureIsValid) {
            if (layerType != GERBV_LAYERTYPE_DRILL) {
                apertureReport(out, net->aperture,
                               net->stop_x, net->stop_y, img, prj);
            } else {
                drillReport(out, img, net->aperture);
            }
        }
        x = net->stop_x;
        y = net->stop_y;
        gerbv_transform_coord_for_image(&x, &y, img, prj);
        msg("    Location: (%g, %g) %s", su(x), su(y), ustr());
        netLayerFileReport(out, net, img, prj);
        break;
    default:
        break;
    }
}

void pareaReport(QStringList &out, gerbv_net_t *net, gerbv_image_t *img,
                 gerbv_project_t *prj)
{
    if (net->interpolation != GERBV_INTERPOLATION_PAREA_START) {
        return;
    }
    std::vector<gerbv_net_t> *netlist = nullptr;
    size_t index = 0;
    if (!gerbv_image_find_net(img, net, &netlist, &index)) {
        return;
    }
    unsigned int c = 0;
    for (size_t i = index + 1; i < netlist->size(); i++) {
        if ((*netlist)[i].interpolation == GERBV_INTERPOLATION_PAREA_END) {
            break;
        }
        c++;
    }
    LineBuilder msg(out);
    msg("    Number of vertices: %u", c - 1);

    gerbv_interpolation_t interPrev = net->interpolation;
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
                gerbv_transform_coord_for_image(&x, &y, img, prj);
                msg("    Line from: (%g, %g) %s", su(x), su(y), ustr());
            }
            x = n->stop_x;
            y = n->stop_y;
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("        Line to: (%g, %g) %s", su(x), su(y), ustr());
            break;
        case GERBV_INTERPOLATION_CW_CIRCULAR:
        case GERBV_INTERPOLATION_CCW_CIRCULAR:
            x = n->start_x;
            y = n->start_y;
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("    Arc from: (%g, %g) %s", su(x), su(y), ustr());
            x = n->stop_x;
            y = n->stop_y;
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("        Arc to: (%g, %g) %s", su(x), su(y), ustr());
            x = n->cirseg->cp_x;
            y = n->cirseg->cp_y;
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("        Center: (%g, %g) %s", su(x), su(y), ustr());
            x = n->cirseg->width;
            y = n->cirseg->height;
            gerbv_transform_coord_for_image(&x, &y, img, prj);
            msg("        Radius: %g %s", su(x) / 2, ustr());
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

void resetLengthSum()
{
    s_lengthSum = 0.0;
}

QStringList build(gerbv_net_t *net, gerbv_image_t *img,
                  gerbv_project_t *project, DisplayUnit unit)
{
    s_unit = unit;
    QStringList out;
    if (net->interpolation == GERBV_INTERPOLATION_PAREA_START) {
        out.append("Object type: Polygon");
        pareaReport(out, net, img, project);
        netLayerFileReport(out, net, img, project);
    } else {
        apertureStateReport(out, net, img, project);
    }
    return out;
}

} // namespace objectReport