/*
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2026 Source Parts contributors
 *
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

/** \file export-svg.c
    \brief Optimized SVG export that writes SVG directly from gerbv data structures,
           bypassing Cairo's SVG surface for dramatically smaller output files.
    \ingroup libgerbv
*/

#include "gerbv.h"
#include "common.h"
#include "export-svg.h"

#include <math.h>
#include <algorithm>
#include <numbers>
#include <cstdint>
#include <format>
#include <string.h>
#include <float.h>
#include <fstream>
#include <span>
using enum gerbv_axis_select_t;
using enum gerbv_mirror_state_t;


/* ------------------------------------------------------------------ */
/*  Coordinate formatting                                              */
/* ------------------------------------------------------------------ */

/** Format a coordinate value with reduced precision and stripped trailing zeros */
static void
svg_fmt_coord (std::string &out, double val)
{
	char buf[32];

	snprintf (buf, sizeof (buf), "%.*f", SVG_COORD_PRECISION, val);

	/* Strip trailing zeros after decimal point */
	if (strchr (buf, '.')) {
		char *end = buf + strlen (buf) - 1;

		while (*end == '0')
			*end-- = '\0';

		if (*end == '.')
			*end = '\0';
	}

	out += buf;
}

/** Append "x,y" formatted coordinate pair */
static void
svg_fmt_xy (std::string &out, double x, double y)
{
	svg_fmt_coord (out, x);
	out += ',';
	svg_fmt_coord (out, y);
}

/* ------------------------------------------------------------------ */
/*  Indentation helpers                                                */
/* ------------------------------------------------------------------ */

static void
svg_indent (std::string &out, int level)
{
	for (int i = 0; i < level; i++)
		out += "  ";
}

/* ------------------------------------------------------------------ */
/*  Style registry                                                     */
/* ------------------------------------------------------------------ */

/**
 * Find or create a style class for the given fill color.
 * Returns the class name (e.g. "c0").
 */
static const char *
svg_style_register_fill (svg_writer_ctx_t *ctx,
		double r, double g, double b)
{
	svg_style_registry_t *reg = &ctx->styles;

	for (int i = 0; i < reg->count; i++) {
		svg_style_class_t *sc = &reg->classes[i];

		if (sc->has_fill && !sc->has_stroke
		&&  fabs (sc->fill_r - r) < 0.001
		&&  fabs (sc->fill_g - g) < 0.001
		&&  fabs (sc->fill_b - b) < 0.001)
			return sc->class_name.c_str();
	}

	if (reg->count >= SVG_MAX_STYLES)
		return "c0";

	svg_style_class_t *sc = &reg->classes[reg->count];
	sc->fill_r = r;
	sc->fill_g = g;
	sc->fill_b = b;
	sc->has_fill = true;
	sc->has_stroke = false;
	sc->class_name = std::format("c{}", reg->count);
	reg->count++;

	return sc->class_name.c_str();
}

/**
 * Find or create a style class for a stroke with given color, width, and linecap.
 */
static const char *
svg_style_register_stroke (svg_writer_ctx_t *ctx,
		double r, double g, double b,
		double width, int linecap)
{
	svg_style_registry_t *reg = &ctx->styles;

	for (int i = 0; i < reg->count; i++) {
		svg_style_class_t *sc = &reg->classes[i];

		if (sc->has_stroke
		&&  fabs (sc->stroke_r - r) < 0.001
		&&  fabs (sc->stroke_g - g) < 0.001
		&&  fabs (sc->stroke_b - b) < 0.001
		&&  fabs (sc->stroke_width - width) < 0.0001
		&&  sc->stroke_linecap == linecap
		&&  sc->has_fill == false)
			return sc->class_name.c_str();
	}

	if (reg->count >= SVG_MAX_STYLES)
		return "c0";

	svg_style_class_t *sc = &reg->classes[reg->count];
	sc->stroke_r = r;
	sc->stroke_g = g;
	sc->stroke_b = b;
	sc->stroke_width = width;
	sc->stroke_linecap = linecap;
	sc->has_fill = false;
	sc->has_stroke = true;
	sc->class_name = std::format("c{}", reg->count);
	reg->count++;

	return sc->class_name.c_str();
}

/** Emit the <style> block into defs */
static void
svg_emit_style_block (svg_writer_ctx_t *ctx)
{
	svg_style_registry_t *reg = &ctx->styles;
	static const char *cap_names[] = { "butt", "round", "square" };

	if (reg->count == 0)
		return;

	ctx->defs += "  <style>\n";

	for (int i = 0; i < reg->count; i++) {
		svg_style_class_t *sc = &reg->classes[i];

		ctx->defs += gerbv_format("    .%s{", sc->class_name.c_str());

		if (sc->has_fill) {
			int ri = static_cast<int>(sc->fill_r * 255 + 0.5);
			int gi = static_cast<int>(sc->fill_g * 255 + 0.5);
			int bi = static_cast<int>(sc->fill_b * 255 + 0.5);

			ctx->defs += gerbv_format(
				"fill:rgb(%d,%d,%d);", ri, gi, bi);
		} else {
			ctx->defs += "fill:none;";
		}

		if (sc->has_stroke) {
			int ri = static_cast<int>(sc->stroke_r * 255 + 0.5);
			int gi = static_cast<int>(sc->stroke_g * 255 + 0.5);
			int bi = static_cast<int>(sc->stroke_b * 255 + 0.5);
			int cap = std::clamp (sc->stroke_linecap, 0, 2);

			ctx->defs += gerbv_format(
				"stroke:rgb(%d,%d,%d);", ri, gi, bi);
			ctx->defs += "stroke-width:";
			svg_fmt_coord (ctx->defs, sc->stroke_width);
			ctx->defs += gerbv_format(
				";stroke-linecap:%s;", cap_names[cap]);
		}

		ctx->defs += "}\n";
	}

	ctx->defs += "  </style>\n";
}

/* ------------------------------------------------------------------ */
/*  Macro primitive rendering into SVG                                 */
/* ------------------------------------------------------------------ */

/**
 * Render all simplified macro primitives for an aperture flash.
 * Instead of defining a reusable symbol (macro shapes vary per-flash
 * due to parameterization), we inline the shapes at the flash point.
 */
static void
svg_draw_amacro (svg_writer_ctx_t *ctx, const char *fill_class,
		std::span<gerbv_simplified_amacro_t const> s, int usesClearPrimitive)
{
	for (const gerbv_simplified_amacro_t &ls : s) {
		bool isClear = false;

		switch (ls.type) {
		case GERBV_APTYPE_MACRO_CIRCLE: {
			isClear = (ls.parameter[CIRCLE_EXPOSURE] == 0.0);
			const char *cls = isClear ?
				svg_style_register_fill (ctx,
					ctx->bg_r, ctx->bg_g, ctx->bg_b) :
				fill_class;
			double cx = ls.parameter[CIRCLE_CENTER_X];
			double cy = ls.parameter[CIRCLE_CENTER_Y];
			double dia = ls.parameter[CIRCLE_DIAMETER];
			double rot = ls.parameter[CIRCLE_ROTATION];

			if (fabs (rot) > 0.001) {
				svg_indent (ctx->body, ctx->indent);
				ctx->body += gerbv_format(
					"<g transform=\"rotate(");
				svg_fmt_coord (ctx->body, rot);
				ctx->body += ")\">\n";
				ctx->indent++;
			}

			svg_indent (ctx->body, ctx->indent);
			ctx->body += gerbv_format(
				"<circle class=\"%s\" cx=\"", cls);
			svg_fmt_coord (ctx->body, cx);
			ctx->body += "\" cy=\"";
			svg_fmt_coord (ctx->body, cy);
			ctx->body += "\" r=\"";
			svg_fmt_coord (ctx->body, dia / 2.0);
			ctx->body += "\"/>\n";

			if (fabs (rot) > 0.001) {
				ctx->indent--;
				svg_indent (ctx->body, ctx->indent);
				ctx->body += "</g>\n";
			}
			break;
		}
		case GERBV_APTYPE_MACRO_OUTLINE: {
			isClear = (ls.parameter[OUTLINE_EXPOSURE] == 0.0);
			const char *cls = isClear ?
				svg_style_register_fill (ctx,
					ctx->bg_r, ctx->bg_g, ctx->bg_b) :
				fill_class;
			double rot = ls.parameter[
				OUTLINE_ROTATION_IDX(ls.parameter)];
			int npoints = static_cast<int>(ls.parameter[
				OUTLINE_NUMBER_OF_POINTS]);

			if (fabs (rot) > 0.001) {
				svg_indent (ctx->body, ctx->indent);
				ctx->body +=
					"<g transform=\"rotate(";
				svg_fmt_coord (ctx->body, rot);
				ctx->body += ")\">\n";
				ctx->indent++;
			}

			svg_indent (ctx->body, ctx->indent);
			ctx->body += gerbv_format(
				"<polygon class=\"%s\" points=\"", cls);

			for (int pt = 0; pt <= npoints; pt++) {
				if (pt > 0)
					ctx->body += ' ';

				svg_fmt_xy (ctx->body,
					ls.parameter[OUTLINE_X_IDX_OF_POINT(pt)],
					ls.parameter[OUTLINE_Y_IDX_OF_POINT(pt)]);
			}

			ctx->body += "\"/>\n";

			if (fabs (rot) > 0.001) {
				ctx->indent--;
				svg_indent (ctx->body, ctx->indent);
				ctx->body += "</g>\n";
			}
			break;
		}
		case GERBV_APTYPE_MACRO_POLYGON: {
			isClear = (ls.parameter[POLYGON_EXPOSURE] == 0.0);
			const char *cls = isClear ?
				svg_style_register_fill (ctx,
					ctx->bg_r, ctx->bg_g, ctx->bg_b) :
				fill_class;
			double cx = ls.parameter[POLYGON_CENTER_X];
			double cy = ls.parameter[POLYGON_CENTER_Y];
			double dia = ls.parameter[POLYGON_DIAMETER];
			int nsides = static_cast<int>(ls.parameter[POLYGON_NUMBER_OF_POINTS]);
			double rot = ls.parameter[POLYGON_ROTATION];

			svg_indent (ctx->body, ctx->indent);
			ctx->body += gerbv_format(
				"<polygon class=\"%s\" points=\"", cls);

			for (int i = 0; i < nsides; i++) {
				double angle = DEG2RAD(rot) +
					(static_cast<double>(i)) * 2.0 * std::numbers::pi / nsides;
				double px = cx + cos (angle) * dia / 2.0;
				double py = cy + sin (angle) * dia / 2.0;

				if (i > 0)
					ctx->body += ' ';

				svg_fmt_xy (ctx->body, px, py);
			}

			ctx->body += "\"/>\n";
			break;
		}
		case GERBV_APTYPE_MACRO_MOIRE: {
			double cx = ls.parameter[MOIRE_CENTER_X];
			double cy = ls.parameter[MOIRE_CENTER_Y];
			double rot = ls.parameter[MOIRE_ROTATION];
			double outsideDia = ls.parameter[MOIRE_OUTSIDE_DIAMETER];
			double thickness = ls.parameter[MOIRE_CIRCLE_THICKNESS];
			double gap = ls.parameter[MOIRE_GAP_WIDTH];
			int numCircles = static_cast<int>(ls.parameter[MOIRE_NUMBER_OF_CIRCLES]);
			double crossThick = ls.parameter[MOIRE_CROSSHAIR_THICKNESS];
			double crossLen = ls.parameter[MOIRE_CROSSHAIR_LENGTH];

			/* Register stroke style for concentric circles */
			const char *circle_cls = svg_style_register_stroke (
				ctx, ctx->bg_r, ctx->bg_g, ctx->bg_b,
				thickness, 0);

			svg_indent (ctx->body, ctx->indent);
			ctx->body +=
				"<g transform=\"translate(";
			svg_fmt_xy (ctx->body, cx, cy);

			if (fabs (rot) > 0.001) {
				ctx->body += ") rotate(";
				svg_fmt_coord (ctx->body, rot);
			}

			ctx->body += ")\">\n";
			ctx->indent++;

			/* Concentric ring strokes */
			double diameter = outsideDia - thickness;
			double diaDiff = 2.0 * (gap + thickness);

			for (int c = 0; c < numCircles; c++) {
				double dia = diameter - diaDiff * c;

				if (dia <= 0) {
					/* dia shrinks monotonically whenever diaDiff >= 0
					   (any sane aperture), so one non-positive
					   diameter means every later circle is
					   invisible too: stop instead of spinning
					   through the absurd count a corrupt
					   file could carry.  (With diaDiff < 0
					   the diameter grows again, so keep
					   scanning as before.) */
					if (diaDiff >= 0)
						break;
					continue;
				}

				svg_indent (ctx->body, ctx->indent);
				ctx->body += gerbv_format(
					"<circle class=\"%s\" cx=\"0\" cy=\"0\" r=\"",
					circle_cls);
				svg_fmt_coord (ctx->body, dia / 2.0);
				ctx->body += "\"/>\n";
			}

			/* Crosshair lines */
			const char *cross_cls = svg_style_register_stroke (
				ctx, ctx->bg_r, ctx->bg_g, ctx->bg_b,
				crossThick, 0);
			double halfCross = crossLen / 2.0;

			svg_indent (ctx->body, ctx->indent);
			ctx->body += gerbv_format(
				"<line class=\"%s\" x1=\"", cross_cls);
			svg_fmt_coord (ctx->body, -halfCross);
			ctx->body += "\" y1=\"0\" x2=\"";
			svg_fmt_coord (ctx->body, halfCross);
			ctx->body += "\" y2=\"0\"/>\n";

			svg_indent (ctx->body, ctx->indent);
			ctx->body += gerbv_format(
				"<line class=\"%s\" x1=\"0\" y1=\"", cross_cls);
			svg_fmt_coord (ctx->body, -halfCross);
			ctx->body += "\" x2=\"0\" y2=\"";
			svg_fmt_coord (ctx->body, halfCross);
			ctx->body += "\"/>\n";

			ctx->indent--;
			svg_indent (ctx->body, ctx->indent);
			ctx->body += "</g>\n";
			break;
		}
		case GERBV_APTYPE_MACRO_THERMAL: {
			double cx = ls.parameter[THERMAL_CENTER_X];
			double cy = ls.parameter[THERMAL_CENTER_Y];
			double outerDia = ls.parameter[THERMAL_OUTSIDE_DIAMETER];
			double innerDia = ls.parameter[THERMAL_INSIDE_DIAMETER];
			double crossThick = ls.parameter[THERMAL_CROSSHAIR_THICKNESS];
			double rot = ls.parameter[THERMAL_ROTATION];

			double startAngle1 = asin (crossThick / innerDia);
			double endAngle1 = (std::numbers::pi/2) - startAngle1;
			double endAngle2 = asin (crossThick / outerDia);
			double startAngle2 = (std::numbers::pi/2) - endAngle2;

			svg_indent (ctx->body, ctx->indent);
			ctx->body +=
				"<g transform=\"translate(";
			svg_fmt_xy (ctx->body, cx, cy);

			if (fabs (rot) > 0.001) {
				ctx->body += ") rotate(";
				svg_fmt_coord (ctx->body, rot);
			}

			ctx->body += gerbv_format(
				")\" class=\"%s\">\n", fill_class);
			ctx->indent++;

			double ri = innerDia / 2.0;
			double ro = outerDia / 2.0;

			for (int q = 0; q < 4; q++) {
				double qrot = q * (std::numbers::pi/2);
				/* Inner arc start */
				double ix1 = ri * cos (startAngle1 + qrot);
				double iy1 = ri * sin (startAngle1 + qrot);
				/* Inner arc end */
				double ix2 = ri * cos (endAngle1 + qrot);
				double iy2 = ri * sin (endAngle1 + qrot);
				/* Outer arc start (from endAngle perspective) */
				double ox1 = ro * cos (startAngle2 + qrot);
				double oy1 = ro * sin (startAngle2 + qrot);
				/* Outer arc end */
				double ox2 = ro * cos (endAngle2 + qrot);
				double oy2 = ro * sin (endAngle2 + qrot);

				svg_indent (ctx->body, ctx->indent);
				ctx->body += "<path d=\"M ";
				svg_fmt_xy (ctx->body, ix1, iy1);
				ctx->body += " A ";
				svg_fmt_coord (ctx->body, ri);
				ctx->body += ',';
				svg_fmt_coord (ctx->body, ri);
				ctx->body += " 0 0,1 ";
				svg_fmt_xy (ctx->body, ix2, iy2);
				ctx->body += " L ";
				svg_fmt_xy (ctx->body, ox1, oy1);
				ctx->body += " A ";
				svg_fmt_coord (ctx->body, ro);
				ctx->body += ',';
				svg_fmt_coord (ctx->body, ro);
				ctx->body += " 0 0,0 ";
				svg_fmt_xy (ctx->body, ox2, oy2);
				ctx->body += " Z\"/>\n";
			}

			ctx->indent--;
			svg_indent (ctx->body, ctx->indent);
			ctx->body += "</g>\n";
			break;
		}
		case GERBV_APTYPE_MACRO_LINE20: {
			isClear = (ls.parameter[LINE20_EXPOSURE] == 0.0);
			const char *cls = isClear ?
				svg_style_register_stroke (ctx,
					ctx->bg_r, ctx->bg_g, ctx->bg_b,
					ls.parameter[LINE20_LINE_WIDTH], 0) :
				svg_style_register_stroke (ctx, 0, 0, 0,
					ls.parameter[LINE20_LINE_WIDTH], 0);
			double rot = ls.parameter[LINE20_ROTATION];

			if (fabs (rot) > 0.001) {
				svg_indent (ctx->body, ctx->indent);
				ctx->body +=
					"<g transform=\"rotate(";
				svg_fmt_coord (ctx->body, rot);
				ctx->body += ")\">\n";
				ctx->indent++;
			}

			svg_indent (ctx->body, ctx->indent);
			ctx->body += gerbv_format(
				"<line class=\"%s\" x1=\"", cls);
			svg_fmt_coord (ctx->body,
				ls.parameter[LINE20_START_X]);
			ctx->body += "\" y1=\"";
			svg_fmt_coord (ctx->body,
				ls.parameter[LINE20_START_Y]);
			ctx->body += "\" x2=\"";
			svg_fmt_coord (ctx->body,
				ls.parameter[LINE20_END_X]);
			ctx->body += "\" y2=\"";
			svg_fmt_coord (ctx->body,
				ls.parameter[LINE20_END_Y]);
			ctx->body += "\"/>\n";

			if (fabs (rot) > 0.001) {
				ctx->indent--;
				svg_indent (ctx->body, ctx->indent);
				ctx->body += "</g>\n";
			}
			break;
		}
		case GERBV_APTYPE_MACRO_LINE21: {
			isClear = (ls.parameter[LINE21_EXPOSURE] == 0.0);
			const char *cls = isClear ?
				svg_style_register_fill (ctx,
					ctx->bg_r, ctx->bg_g, ctx->bg_b) :
				fill_class;
			double w = ls.parameter[LINE21_WIDTH];
			double h = ls.parameter[LINE21_HEIGHT];
			double cx = ls.parameter[LINE21_CENTER_X];
			double cy = ls.parameter[LINE21_CENTER_Y];
			double rot = ls.parameter[LINE21_ROTATION];

			if (fabs (rot) > 0.001) {
				svg_indent (ctx->body, ctx->indent);
				ctx->body +=
					"<g transform=\"rotate(";
				svg_fmt_coord (ctx->body, rot);
				ctx->body += ")\">\n";
				ctx->indent++;
			}

			svg_indent (ctx->body, ctx->indent);
			ctx->body += gerbv_format(
				"<rect class=\"%s\" x=\"", cls);
			svg_fmt_coord (ctx->body, cx - w / 2.0);
			ctx->body += "\" y=\"";
			svg_fmt_coord (ctx->body, cy - h / 2.0);
			ctx->body += "\" width=\"";
			svg_fmt_coord (ctx->body, w);
			ctx->body += "\" height=\"";
			svg_fmt_coord (ctx->body, h);
			ctx->body += "\"/>\n";

			if (fabs (rot) > 0.001) {
				ctx->indent--;
				svg_indent (ctx->body, ctx->indent);
				ctx->body += "</g>\n";
			}
			break;
		}
		case GERBV_APTYPE_MACRO_LINE22: {
			isClear = (ls.parameter[LINE22_EXPOSURE] == 0.0);
			const char *cls = isClear ?
				svg_style_register_fill (ctx,
					ctx->bg_r, ctx->bg_g, ctx->bg_b) :
				fill_class;
			double w = ls.parameter[LINE22_WIDTH];
			double h = ls.parameter[LINE22_HEIGHT];
			double llx = ls.parameter[LINE22_LOWER_LEFT_X];
			double lly = ls.parameter[LINE22_LOWER_LEFT_Y];
			double rot = ls.parameter[LINE22_ROTATION];

			if (fabs (rot) > 0.001) {
				svg_indent (ctx->body, ctx->indent);
				ctx->body +=
					"<g transform=\"rotate(";
				svg_fmt_coord (ctx->body, rot);
				ctx->body += ")\">\n";
				ctx->indent++;
			}

			svg_indent (ctx->body, ctx->indent);
			ctx->body += gerbv_format(
				"<rect class=\"%s\" x=\"", cls);
			svg_fmt_coord (ctx->body, llx);
			ctx->body += "\" y=\"";
			svg_fmt_coord (ctx->body, lly);
			ctx->body += "\" width=\"";
			svg_fmt_coord (ctx->body, w);
			ctx->body += "\" height=\"";
			svg_fmt_coord (ctx->body, h);
			ctx->body += "\"/>\n";

			if (fabs (rot) > 0.001) {
				ctx->indent--;
				svg_indent (ctx->body, ctx->indent);
				ctx->body += "</g>\n";
			}
			break;
		}
		default:
			break;
		}
	}
}

/* ------------------------------------------------------------------ */
/*  Polygon area fill rendering                                        */
/* ------------------------------------------------------------------ */

/**
 * Render a polygon area fill (PAREA_START ... PAREA_END) into SVG.
 * Walks the netlist from netlist[startIndex + 1] until PAREA_END,
 * building a single <path> element.
 */
static void
svg_render_polygon_area (svg_writer_ctx_t *ctx,
		const std::vector<gerbv_net_t> &netlist, size_t startIndex,
		double sr_x, double sr_y, const char *fill_class,
		bool isClear)
{
	bool haveFirst = false;
	const char *cls;

	if (isClear)
		cls = svg_style_register_fill (ctx,
			ctx->bg_r, ctx->bg_g, ctx->bg_b);
	else
		cls = fill_class;

	svg_indent (ctx->body, ctx->indent);
	ctx->body += gerbv_format("<path class=\"%s\" d=\"", cls);

	for (size_t i = startIndex + 1; i < netlist.size(); i++) {
		const gerbv_net_t *currentNet = &netlist[i];
		double x2 = currentNet->stop_x + sr_x;
		double y2 = currentNet->stop_y + sr_y;

		if (!haveFirst) {
			ctx->body += "M ";
			svg_fmt_xy (ctx->body, x2, y2);
			haveFirst = true;
			continue;
		}

		switch (currentNet->interpolation) {
		case GERBV_INTERPOLATION_LINEARx1:
		case GERBV_INTERPOLATION_LINEARx10:
		case GERBV_INTERPOLATION_LINEARx01:
		case GERBV_INTERPOLATION_LINEARx001:
			ctx->body += " L ";
			svg_fmt_xy (ctx->body, x2, y2);
			break;

		case GERBV_INTERPOLATION_CW_CIRCULAR:
		case GERBV_INTERPOLATION_CCW_CIRCULAR: {
			if (!currentNet->cirseg)
				break;

			double cp_x = currentNet->cirseg->cp_x + sr_x;
			double cp_y = currentNet->cirseg->cp_y + sr_y;
			double rx = currentNet->cirseg->width / 2.0;
			double ry = currentNet->cirseg->height / 2.0;
			double a1 = currentNet->cirseg->angle1;
			double a2 = currentNet->cirseg->angle2;

			/* Determine arc direction */
			int sweep;
			int large_arc;

			if (a2 > a1) {
				/* cairo_arc (positive direction) */
				double delta = a2 - a1;
				sweep = 1;
				large_arc = (delta > 180.0) ? 1 : 0;
			} else {
				/* cairo_arc_negative */
				double delta = a1 - a2;
				sweep = 0;
				large_arc = (delta > 180.0) ? 1 : 0;
			}

			/* Endpoint (computed from cirseg center + angle2) */
			double ex = cp_x + rx * cos (DEG2RAD(a2));
			double ey = cp_y + ry * sin (DEG2RAD(a2));

			ctx->body += " A ";
			svg_fmt_coord (ctx->body, rx);
			ctx->body += ',';
			svg_fmt_coord (ctx->body, ry);
			ctx->body += gerbv_format(
				" 0 %d,%d ", large_arc, sweep);
			svg_fmt_xy (ctx->body, ex, ey);
			break;
		}
		case GERBV_INTERPOLATION_PAREA_END:
			ctx->body += " Z\"/>\n";
			return;

		default:
			break;
		}
	}

	/* Shouldn't reach here, but close the path just in case */
	ctx->body += "\"/>\n";
}

/* ------------------------------------------------------------------ */
/*  Netstate transform                                                 */
/* ------------------------------------------------------------------ */

/** Build a transform attribute string for a netstate */
static std::string
svg_netstate_transform (gerbv_netstate_t *state)
{
	std::string t;
	bool hasTransform = false;

	if (fabs (state->scaleA - 1.0) > 0.0001 ||
	    fabs (state->scaleB - 1.0) > 0.0001) {
		t += "scale(";
		svg_fmt_coord (t, state->scaleA);
		t += ',';
		svg_fmt_coord (t, state->scaleB);
		t += ") ";
		hasTransform = true;
	}

	if (fabs (state->offsetA) > 0.0001 ||
	    fabs (state->offsetB) > 0.0001) {
		t += "translate(";
		svg_fmt_coord (t, state->offsetA);
		t += ',';
		svg_fmt_coord (t, state->offsetB);
		t += ") ";
		hasTransform = true;
	}

	switch (state->mirrorState) {
	case GERBV_MIRROR_STATE_FLIPA:
		t += "scale(-1,1) ";
		hasTransform = true;
		break;
	case GERBV_MIRROR_STATE_FLIPB:
		t += "scale(1,-1) ";
		hasTransform = true;
		break;
	case GERBV_MIRROR_STATE_FLIPAB:
		t += "scale(-1,-1) ";
		hasTransform = true;
		break;
	default:
		break;
	}

	if (state->axisSelect == GERBV_AXIS_SELECT_SWAPAB) {
		t += "rotate(270) scale(1,-1) ";
		hasTransform = true;
	}

	if (!hasTransform) {
		return std::string();
	}

	return t;
}

/* ------------------------------------------------------------------ */
/*  Layer rendering                                                    */
/* ------------------------------------------------------------------ */

/**
 * Render a single image (layer) to the SVG body.
 * This replicates the logic of draw_image_to_cairo_target() but
 * outputs SVG elements instead of Cairo drawing commands.
 */
static void
svg_render_layer (svg_writer_ctx_t *ctx, const gerbv_image_t *image,
		gerbv_user_transformation_t transform,
		double color_r, double color_g, double color_b)
{
	const gerbv_net_t *net;
	gerbv_netstate_t *oldState;
	gerbv_layer_t *oldLayer;
	bool invertPolarity = false;
	double scaleX = transform.scaleX;
	double scaleY = transform.scaleY;
	int stateGroupOpen = 0;
	int layerGroupOpen = 0;

	/* The fill class for this layer's color */
	const char *darkFillClass = svg_style_register_fill (ctx,
		color_r, color_g, color_b);
	const char *clearFillClass = svg_style_register_fill (ctx,
		ctx->bg_r, ctx->bg_g, ctx->bg_b);
	const char *currentFillClass;

	if (transform.mirrorAroundX)
		scaleY *= -1;
	if (transform.mirrorAroundY)
		scaleX *= -1;

	/* Emit user transform group */
	{
		std::string userTransform;

		if (fabs (transform.translateX) > 0.0001 ||
		    fabs (transform.translateY) > 0.0001) {
			userTransform += "translate(";
			svg_fmt_xy (userTransform, transform.translateX,
				transform.translateY);
			userTransform += ") ";
		}

		if (fabs (scaleX - 1.0) > 0.0001 ||
		    fabs (scaleY - 1.0) > 0.0001) {
			userTransform += "scale(";
			svg_fmt_xy (userTransform, scaleX, scaleY);
			userTransform += ") ";
		}

		if (fabs (transform.rotation) > 0.0001) {
			userTransform += "rotate(";
			svg_fmt_coord (userTransform,
				transform.rotation * 180.0 / std::numbers::pi);
			userTransform += ") ";
		}

		svg_indent (ctx->body, ctx->indent);
		if (userTransform.size() > 0) {
			ctx->body += gerbv_format(
				"<g transform=\"%s\" fill-rule=\"evenodd\">\n",
				userTransform.c_str());
		} else {
			ctx->body +=
				"<g fill-rule=\"evenodd\">\n";
		}

	}
	ctx->indent++;

	/* Image justify offset */
	if (fabs (image->info.imageJustifyOffsetActualA) > 0.0001 ||
	    fabs (image->info.imageJustifyOffsetActualB) > 0.0001) {
		svg_indent (ctx->body, ctx->indent);
		ctx->body += "<g transform=\"translate(";
		svg_fmt_xy (ctx->body,
			image->info.imageJustifyOffsetActualA,
			image->info.imageJustifyOffsetActualB);
		ctx->body += ")\">\n";
		ctx->indent++;
	}

	/* Image offset */
	if (fabs (image->info.offsetA) > 0.0001 ||
	    fabs (image->info.offsetB) > 0.0001) {
		svg_indent (ctx->body, ctx->indent);
		ctx->body += "<g transform=\"translate(";
		svg_fmt_xy (ctx->body, image->info.offsetA, image->info.offsetB);
		ctx->body += ")\">\n";
		ctx->indent++;
	}

	/* Image rotation */
	if (fabs (image->info.imageRotation) > 0.0001) {
		svg_indent (ctx->body, ctx->indent);
		ctx->body += "<g transform=\"rotate(";
		svg_fmt_coord (ctx->body,
			image->info.imageRotation * 180.0 / std::numbers::pi);
		ctx->body += ")\">\n";
		ctx->indent++;
	}

	/* Polarity setup */
	invertPolarity = transform.inverted;
	if (image->info.polarity == GERBV_POLARITY_NEGATIVE)
		invertPolarity = !invertPolarity;

	if (invertPolarity) {
		/* In inverted mode: "dark" draws background, "clear" draws foreground */
		currentFillClass = clearFillClass;
		/* Paint the entire area with the fill color first */
		/* This is tricky in SVG without knowing bounds, but we can use a large rect */
		/* We'll handle this with a background rect in the layer group */
	} else {
		currentFillClass = darkFillClass;
	}

	/* Open layer and state groups (simulating the two cairo_save() calls) */
	svg_indent (ctx->body, ctx->indent);
	ctx->body += "<g>\n";
	ctx->indent++;
	layerGroupOpen = 1;

	svg_indent (ctx->body, ctx->indent);
	ctx->body += "<g>\n";
	ctx->indent++;
	stateGroupOpen = 1;

	oldLayer = image->layers.front().get();
	oldState = image->states.front().get();

	const std::vector<gerbv_net_t> &netlist = image->netlist;

	for (size_t i = 0; i < netlist.size();
			i = gerbv_next_renderable_object(netlist, i)) {
		net = &netlist[i];

		/* Check for new layer */
		if (net->layer != oldLayer) {
			/* Close state and layer groups */
			if (stateGroupOpen) {
				ctx->indent--;
				svg_indent (ctx->body, ctx->indent);
				ctx->body += "</g>\n";
			}
			if (layerGroupOpen) {
				ctx->indent--;
				svg_indent (ctx->body, ctx->indent);
				ctx->body += "</g>\n";
			}

			/* Open new layer group with rotation */
			svg_indent (ctx->body, ctx->indent);
			if (fabs (net->layer->rotation) > 0.0001) {
				ctx->body +=
					"<g transform=\"rotate(";
				svg_fmt_coord (ctx->body,
					net->layer->rotation * 180.0 / std::numbers::pi);
				ctx->body += ")\">\n";
			} else {
				ctx->body += "<g>\n";
			}
			ctx->indent++;
			layerGroupOpen = 1;

			/* Update polarity based on layer */
			if ((net->layer->polarity == GERBV_POLARITY_CLEAR) ^ invertPolarity) {
				currentFillClass = clearFillClass;
			} else {
				currentFillClass = darkFillClass;
			}

			/* Handle knockout areas */
			gerbv_knockout_t *ko = &net->layer->knockout;
			if (ko->firstInstance == true) {
				const char *koClass;

				if (ko->polarity == GERBV_POLARITY_CLEAR) {
					koClass = clearFillClass;
				} else {
					koClass = darkFillClass;
				}

				/* For vector export fix: clear polarity uses bg color */
				if ((net->layer->polarity == GERBV_POLARITY_CLEAR) ^ invertPolarity) {
					/* Draw knockout with clear=bg workaround */
					if (ko->polarity == GERBV_POLARITY_CLEAR) {
						koClass = svg_style_register_fill (ctx,
							ctx->bg_r, ctx->bg_g, ctx->bg_b);
					}
				}

				svg_indent (ctx->body, ctx->indent);
				ctx->body += gerbv_format(
					"<rect class=\"%s\" x=\"", koClass);
				svg_fmt_coord (ctx->body, ko->lowerLeftX - ko->border);
				ctx->body += "\" y=\"";
				svg_fmt_coord (ctx->body, ko->lowerLeftY - ko->border);
				ctx->body += "\" width=\"";
				svg_fmt_coord (ctx->body, ko->width + 2 * ko->border);
				ctx->body += "\" height=\"";
				svg_fmt_coord (ctx->body, ko->height + 2 * ko->border);
				ctx->body += "\"/>\n";
			}

			/* Open new state group */
			std::string stateTransform = svg_netstate_transform (net->state);
			svg_indent (ctx->body, ctx->indent);
			if (!stateTransform.empty()) {
				ctx->body += gerbv_format(
					"<g transform=\"%s\">\n", stateTransform.c_str());
			} else {
				ctx->body += "<g>\n";
			}
			ctx->indent++;
			stateGroupOpen = 1;

			oldLayer = net->layer;
		}

		/* Check for new netstate */
		if (net->state != oldState) {
			/* Close and reopen state group */
			if (stateGroupOpen) {
				ctx->indent--;
				svg_indent (ctx->body, ctx->indent);
				ctx->body += "</g>\n";
			}

			std::string stateTransform = svg_netstate_transform (net->state);
			svg_indent (ctx->body, ctx->indent);
			if (!stateTransform.empty()) {
				ctx->body += gerbv_format(
					"<g transform=\"%s\">\n", stateTransform.c_str());
			} else {
				ctx->body += "<g>\n";
			}
			ctx->indent++;
			stateGroupOpen = 1;

			oldState = net->state;
		}

		/* Step and repeat */
		gerbv_step_and_repeat_t *sr = &net->layer->stepAndRepeat;

		for (int ix = 0; ix < sr->X; ix++) {
			for (int iy = 0; iy < sr->Y; iy++) {
				double sr_x = ix * sr->dist_X;
				double sr_y = iy * sr->dist_Y;

				double x1 = net->start_x + sr_x;
				double y1 = net->start_y + sr_y;
				double x2 = net->stop_x + sr_x;
				double y2 = net->stop_y + sr_y;

				/* Determine if we're in clear mode */
				bool isClearOp =
					((net->layer->polarity == GERBV_POLARITY_CLEAR)
					 ^ invertPolarity);

				/* Polygon area fill */
				if (net->interpolation == GERBV_INTERPOLATION_PAREA_START) {
					svg_render_polygon_area (ctx, netlist, i,
						sr_x, sr_y, currentFillClass,
						isClearOp);
					continue;
				}

				if (net->interpolation == GERBV_INTERPOLATION_DELETED)
					continue;

				/* Check aperture exists */
				if (image->aperture[net->aperture] == nullptr)
					continue;

				switch (net->aperture_state) {
				case GERBV_APERTURE_STATE_ON: {
					/* Stroke operations */
					gerbv_aperture_t *ap = image->aperture[net->aperture].get();
					double lineWidth = ap->parameter[0];
					const char *strokeClass;
					int linecap;

					switch (net->interpolation) {
					case GERBV_INTERPOLATION_LINEARx1:
					case GERBV_INTERPOLATION_LINEARx10:
					case GERBV_INTERPOLATION_LINEARx01:
					case GERBV_INTERPOLATION_LINEARx001:
						switch (ap->type) {
						case GERBV_APTYPE_CIRCLE:
							linecap = 1; /* round */
							if (isClearOp)
								strokeClass = svg_style_register_stroke (ctx,
									ctx->bg_r, ctx->bg_g, ctx->bg_b,
									lineWidth, linecap);
							else
								strokeClass = svg_style_register_stroke (ctx,
									color_r, color_g, color_b,
									lineWidth, linecap);

							svg_indent (ctx->body, ctx->indent);
							ctx->body += gerbv_format(
								"<line class=\"%s\" x1=\"",
								strokeClass);
							svg_fmt_coord (ctx->body, x1);
							ctx->body += "\" y1=\"";
							svg_fmt_coord (ctx->body, y1);
							ctx->body += "\" x2=\"";
							svg_fmt_coord (ctx->body, x2);
							ctx->body += "\" y2=\"";
							svg_fmt_coord (ctx->body, y2);
							ctx->body += "\"/>\n";
							break;

						case GERBV_APTYPE_RECTANGLE: {
							/* Rectangle stroke draws a filled polygon */
							double dx = ap->parameter[0] / 2.0;
							double dy = ap->parameter[1] / 2.0;
							const char *cls;

							if (x1 > x2) dx = -dx;
							if (y1 > y2) dy = -dy;

							if (isClearOp)
								cls = svg_style_register_fill (ctx,
									ctx->bg_r, ctx->bg_g, ctx->bg_b);
							else
								cls = currentFillClass;

							svg_indent (ctx->body, ctx->indent);
							ctx->body += gerbv_format(
								"<polygon class=\"%s\" points=\"",
								cls);
							svg_fmt_xy (ctx->body, x1 - dx, y1 - dy);
							ctx->body += ' ';
							svg_fmt_xy (ctx->body, x1 - dx, y1 + dy);
							ctx->body += ' ';
							svg_fmt_xy (ctx->body, x2 - dx, y2 + dy);
							ctx->body += ' ';
							svg_fmt_xy (ctx->body, x2 + dx, y2 + dy);
							ctx->body += ' ';
							svg_fmt_xy (ctx->body, x2 + dx, y2 - dy);
							ctx->body += ' ';
							svg_fmt_xy (ctx->body, x1 + dx, y1 - dy);
							ctx->body += "\"/>\n";
							break;
						}
						case GERBV_APTYPE_OVAL:
						case GERBV_APTYPE_POLYGON:
							/* Render like circle for strokes (matching draw.c behavior) */
							linecap = 1;
							if (isClearOp)
								strokeClass = svg_style_register_stroke (ctx,
									ctx->bg_r, ctx->bg_g, ctx->bg_b,
									lineWidth, linecap);
							else
								strokeClass = svg_style_register_stroke (ctx,
									color_r, color_g, color_b,
									lineWidth, linecap);

							svg_indent (ctx->body, ctx->indent);
							ctx->body += gerbv_format(
								"<line class=\"%s\" x1=\"",
								strokeClass);
							svg_fmt_coord (ctx->body, x1);
							ctx->body += "\" y1=\"";
							svg_fmt_coord (ctx->body, y1);
							ctx->body += "\" x2=\"";
							svg_fmt_coord (ctx->body, x2);
							ctx->body += "\" y2=\"";
							svg_fmt_coord (ctx->body, y2);
							ctx->body += "\"/>\n";
							break;

						default:
							break;
						}
						break;

					case GERBV_INTERPOLATION_CW_CIRCULAR:
					case GERBV_INTERPOLATION_CCW_CIRCULAR: {
						if (!net->cirseg)
							break;

						double cp_x = net->cirseg->cp_x + sr_x;
						double cp_y = net->cirseg->cp_y + sr_y;
						double a1 = net->cirseg->angle1;
						double a2 = net->cirseg->angle2;
						double rw = net->cirseg->width / 2.0;
						double rh = net->cirseg->height / 2.0;

						/* Start point from angle1 */
						double sx = cp_x + rw * cos (DEG2RAD(a1));
						double sy = cp_y + rh * sin (DEG2RAD(a1));
						/* End point from angle2 */
						double ex = cp_x + rw * cos (DEG2RAD(a2));
						double ey = cp_y + rh * sin (DEG2RAD(a2));

						int sweep, large_arc;
						if (a2 > a1) {
							double delta = a2 - a1;
							sweep = 1;
							large_arc = (delta > 180.0) ? 1 : 0;
						} else {
							double delta = a1 - a2;
							sweep = 0;
							large_arc = (delta > 180.0) ? 1 : 0;
						}

						linecap = (ap->type == GERBV_APTYPE_RECTANGLE) ? 2 : 1;
						if (isClearOp)
							strokeClass = svg_style_register_stroke (ctx,
								ctx->bg_r, ctx->bg_g, ctx->bg_b,
								lineWidth, linecap);
						else
							strokeClass = svg_style_register_stroke (ctx,
								color_r, color_g, color_b,
								lineWidth, linecap);

						svg_indent (ctx->body, ctx->indent);
						ctx->body += gerbv_format(
							"<path class=\"%s\" d=\"M ", strokeClass);
						svg_fmt_xy (ctx->body, sx, sy);
						ctx->body += " A ";
						svg_fmt_coord (ctx->body, rw);
						ctx->body += ',';
						svg_fmt_coord (ctx->body, rh);
						ctx->body += gerbv_format(
							" 0 %d,%d ", large_arc, sweep);
						svg_fmt_xy (ctx->body, ex, ey);
						ctx->body += "\"/>\n";
						break;
					}
					default:
						break;
					}
					break;
				}
				case GERBV_APERTURE_STATE_OFF:
					break;

				case GERBV_APERTURE_STATE_FLASH: {
					gerbv_aperture_t *ap = image->aperture[net->aperture].get();
					double *p = ap->parameter.data();
					const char *cls;

					if (isClearOp)
						cls = clearFillClass;
					else
						cls = currentFillClass;

					switch (ap->type) {
					case GERBV_APTYPE_CIRCLE:
						svg_indent (ctx->body, ctx->indent);
						ctx->body += gerbv_format(
							"<circle class=\"%s\" cx=\"", cls);
						svg_fmt_coord (ctx->body, x2);
						ctx->body += "\" cy=\"";
						svg_fmt_coord (ctx->body, y2);
						ctx->body += "\" r=\"";
						svg_fmt_coord (ctx->body, p[0] / 2.0);
						ctx->body += "\"/>\n";

						/* Aperture hole */
						if (p[1] > 0) {
							const char *holeCls = isClearOp ?
								currentFillClass : clearFillClass;

							if (p[2] > 0) {
								/* Rectangular hole */
								svg_indent (ctx->body, ctx->indent);
								ctx->body += gerbv_format(
									"<rect class=\"%s\" x=\"", holeCls);
								svg_fmt_coord (ctx->body, x2 - p[1] / 2.0);
								ctx->body += "\" y=\"";
								svg_fmt_coord (ctx->body, y2 - p[2] / 2.0);
								ctx->body += "\" width=\"";
								svg_fmt_coord (ctx->body, p[1]);
								ctx->body += "\" height=\"";
								svg_fmt_coord (ctx->body, p[2]);
								ctx->body += "\"/>\n";
							} else {
								/* Circular hole */
								svg_indent (ctx->body, ctx->indent);
								ctx->body += gerbv_format(
									"<circle class=\"%s\" cx=\"", holeCls);
								svg_fmt_coord (ctx->body, x2);
								ctx->body += "\" cy=\"";
								svg_fmt_coord (ctx->body, y2);
								ctx->body += "\" r=\"";
								svg_fmt_coord (ctx->body, p[1] / 2.0);
								ctx->body += "\"/>\n";
							}
						}
						break;

					case GERBV_APTYPE_RECTANGLE:
						svg_indent (ctx->body, ctx->indent);
						ctx->body += gerbv_format(
							"<rect class=\"%s\" x=\"", cls);
						svg_fmt_coord (ctx->body, x2 - p[0] / 2.0);
						ctx->body += "\" y=\"";
						svg_fmt_coord (ctx->body, y2 - p[1] / 2.0);
						ctx->body += "\" width=\"";
						svg_fmt_coord (ctx->body, p[0]);
						ctx->body += "\" height=\"";
						svg_fmt_coord (ctx->body, p[1]);
						ctx->body += "\"/>\n";

						/* Aperture hole */
						if (p[2] > 0) {
							const char *holeCls = isClearOp ?
								currentFillClass : clearFillClass;

							if (p[3] > 0) {
								svg_indent (ctx->body, ctx->indent);
								ctx->body += gerbv_format(
									"<rect class=\"%s\" x=\"", holeCls);
								svg_fmt_coord (ctx->body, x2 - p[2] / 2.0);
								ctx->body += "\" y=\"";
								svg_fmt_coord (ctx->body, y2 - p[3] / 2.0);
								ctx->body += "\" width=\"";
								svg_fmt_coord (ctx->body, p[2]);
								ctx->body += "\" height=\"";
								svg_fmt_coord (ctx->body, p[3]);
								ctx->body += "\"/>\n";
							} else {
								svg_indent (ctx->body, ctx->indent);
								ctx->body += gerbv_format(
									"<circle class=\"%s\" cx=\"", holeCls);
								svg_fmt_coord (ctx->body, x2);
								ctx->body += "\" cy=\"";
								svg_fmt_coord (ctx->body, y2);
								ctx->body += "\" r=\"";
								svg_fmt_coord (ctx->body, p[2] / 2.0);
								ctx->body += "\"/>\n";
							}
						}
						break;

					case GERBV_APTYPE_OVAL: {
						/* Inline oblong path at flash position */
						svg_indent (ctx->body, ctx->indent);
						ctx->body += gerbv_format(
							"<path class=\"%s\" d=\"", cls);

						if (p[0] < p[1]) {
							double r = p[0] / 2.0;
							double hs = (p[1] - p[0]) / 2.0;

							ctx->body += "M ";
							svg_fmt_xy (ctx->body, x2 + r, y2 + hs);
							ctx->body += " A ";
							svg_fmt_coord (ctx->body, r);
							ctx->body += ',';
							svg_fmt_coord (ctx->body, r);
							ctx->body += " 0 1,0 ";
							svg_fmt_xy (ctx->body, x2 - r, y2 + hs);
							ctx->body += " L ";
							svg_fmt_xy (ctx->body, x2 - r, y2 - hs);
							ctx->body += " A ";
							svg_fmt_coord (ctx->body, r);
							ctx->body += ',';
							svg_fmt_coord (ctx->body, r);
							ctx->body += " 0 1,0 ";
							svg_fmt_xy (ctx->body, x2 + r, y2 - hs);
						} else {
							double r = p[1] / 2.0;
							double hs = (p[0] - p[1]) / 2.0;

							ctx->body += "M ";
							svg_fmt_xy (ctx->body, x2 + hs, y2 + r);
							ctx->body += " A ";
							svg_fmt_coord (ctx->body, r);
							ctx->body += ',';
							svg_fmt_coord (ctx->body, r);
							ctx->body += " 0 1,0 ";
							svg_fmt_xy (ctx->body, x2 + hs, y2 - r);
							ctx->body += " L ";
							svg_fmt_xy (ctx->body, x2 - hs, y2 - r);
							ctx->body += " A ";
							svg_fmt_coord (ctx->body, r);
							ctx->body += ',';
							svg_fmt_coord (ctx->body, r);
							ctx->body += " 0 1,0 ";
							svg_fmt_xy (ctx->body, x2 - hs, y2 + r);
						}

						ctx->body += " Z\"/>\n";

						/* Aperture hole */
						if (p[2] > 0) {
							const char *holeCls = isClearOp ?
								currentFillClass : clearFillClass;

							if (p[3] > 0) {
								svg_indent (ctx->body, ctx->indent);
								ctx->body += gerbv_format(
									"<rect class=\"%s\" x=\"", holeCls);
								svg_fmt_coord (ctx->body, x2 - p[2] / 2.0);
								ctx->body += "\" y=\"";
								svg_fmt_coord (ctx->body, y2 - p[3] / 2.0);
								ctx->body += "\" width=\"";
								svg_fmt_coord (ctx->body, p[2]);
								ctx->body += "\" height=\"";
								svg_fmt_coord (ctx->body, p[3]);
								ctx->body += "\"/>\n";
							} else {
								svg_indent (ctx->body, ctx->indent);
								ctx->body += gerbv_format(
									"<circle class=\"%s\" cx=\"", holeCls);
								svg_fmt_coord (ctx->body, x2);
								ctx->body += "\" cy=\"";
								svg_fmt_coord (ctx->body, y2);
								ctx->body += "\" r=\"";
								svg_fmt_coord (ctx->body, p[2] / 2.0);
								ctx->body += "\"/>\n";
							}
						}
						break;
					}
					case GERBV_APTYPE_POLYGON: {
						int n = static_cast<int>(p[1]);
						double rot = DEG2RAD(p[2]);

						svg_indent (ctx->body, ctx->indent);
						ctx->body += gerbv_format(
							"<polygon class=\"%s\" points=\"", cls);

						for (int i = 0; i < n; i++) {
							double angle = rot +
								(static_cast<double>(i)) * 2.0 * std::numbers::pi / n;
							double px = x2 + cos (angle) * p[0] / 2.0;
							double py = y2 + sin (angle) * p[0] / 2.0;

							if (i > 0)
								ctx->body += ' ';

							svg_fmt_xy (ctx->body, px, py);
						}

						ctx->body += "\"/>\n";

						/* Aperture hole */
						if (p[3] > 0) {
							const char *holeCls = isClearOp ?
								currentFillClass : clearFillClass;

							if (p[4] > 0) {
								svg_indent (ctx->body, ctx->indent);
								ctx->body += gerbv_format(
									"<rect class=\"%s\" x=\"", holeCls);
								svg_fmt_coord (ctx->body, x2 - p[3] / 2.0);
								ctx->body += "\" y=\"";
								svg_fmt_coord (ctx->body, y2 - p[4] / 2.0);
								ctx->body += "\" width=\"";
								svg_fmt_coord (ctx->body, p[3]);
								ctx->body += "\" height=\"";
								svg_fmt_coord (ctx->body, p[4]);
								ctx->body += "\"/>\n";
							} else {
								svg_indent (ctx->body, ctx->indent);
								ctx->body += gerbv_format(
									"<circle class=\"%s\" cx=\"", holeCls);
								svg_fmt_coord (ctx->body, x2);
								ctx->body += "\" cy=\"";
								svg_fmt_coord (ctx->body, y2);
								ctx->body += "\" r=\"";
								svg_fmt_coord (ctx->body, p[3] / 2.0);
								ctx->body += "\"/>\n";
							}
						}
						break;
					}
					case GERBV_APTYPE_MACRO: {
						/* Macro flash: translate to position and inline all primitives */
						svg_indent (ctx->body, ctx->indent);
						ctx->body +=
							"<g transform=\"translate(";
						svg_fmt_xy (ctx->body, x2, y2);
						ctx->body += ")\">\n";
						ctx->indent++;

						svg_draw_amacro (ctx, currentFillClass,
							ap->simplified,
							static_cast<int>(p[0]));

						ctx->indent--;
						svg_indent (ctx->body, ctx->indent);
						ctx->body += "</g>\n";
						break;
					}
					default:
						break;
					}
					break;
				}
				default:
					break;
				}
			}
		}
	}

	/* Close state and layer groups */
	if (stateGroupOpen) {
		ctx->indent--;
		svg_indent (ctx->body, ctx->indent);
		ctx->body += "</g>\n";
	}
	if (layerGroupOpen) {
		ctx->indent--;
		svg_indent (ctx->body, ctx->indent);
		ctx->body += "</g>\n";
	}

	/* Close image rotation group */
	if (fabs (image->info.imageRotation) > 0.0001) {
		ctx->indent--;
		svg_indent (ctx->body, ctx->indent);
		ctx->body += "</g>\n";
	}

	/* Close image offset group */
	if (fabs (image->info.offsetA) > 0.0001 ||
	    fabs (image->info.offsetB) > 0.0001) {
		ctx->indent--;
		svg_indent (ctx->body, ctx->indent);
		ctx->body += "</g>\n";
	}

	/* Close image justify group */
	if (fabs (image->info.imageJustifyOffsetActualA) > 0.0001 ||
	    fabs (image->info.imageJustifyOffsetActualB) > 0.0001) {
		ctx->indent--;
		svg_indent (ctx->body, ctx->indent);
		ctx->body += "</g>\n";
	}

	/* Close user transform group */
	ctx->indent--;
	svg_indent (ctx->body, ctx->indent);
	ctx->body += "</g>\n";
}

/* ------------------------------------------------------------------ */
/*  Project-level rendering                                            */
/* ------------------------------------------------------------------ */

void
export_svg_render_project (const gerbv_project_t &project,
		const gerbv_render_info_t &renderInfo,
		const char *filename,
		bool exportLayersAsSvgLayers)
{
	svg_writer_ctx_t ctx = {};
	const gerbv_color_t *bg = &project.background;
	std::string svgOut;

	ctx.renderInfo = &renderInfo;
	ctx.indent = 1;

	/* Background color (normalized to 0..1) */
	ctx.bg_r = static_cast<double>(bg->red) / UINT16_MAX;
	ctx.bg_g = static_cast<double>(bg->green) / UINT16_MAX;
	ctx.bg_b = static_cast<double>(bg->blue) / UINT16_MAX;

	/* Global transform: replicate gerbv_render_cairo_set_scale_and_translation */
	double translateX = renderInfo.lowerLeftX * renderInfo.scaleFactorX;
	double translateY = renderInfo.lowerLeftY * renderInfo.scaleFactorY;

	/* Render each visible layer (back to front, matching Cairo path) */
	for (int i = project.last_loaded; i >= 0; i--) {
		gerbv_fileinfo_t *fileInfo = project.file[i].get();

		if (fileInfo == nullptr || !fileInfo->isVisible)
			continue;

		double lr = static_cast<double>(fileInfo->color.red) / UINT16_MAX;
		double lg = static_cast<double>(fileInfo->color.green) / UINT16_MAX;
		double lb = static_cast<double>(fileInfo->color.blue) / UINT16_MAX;

		if (exportLayersAsSvgLayers) {
			std::string labelEscaped = gerbv_xml_escape (
				fileInfo->name.empty () ? _("Unnamed layer") : fileInfo->name.c_str ());

			svg_indent (ctx.body, ctx.indent);
			ctx.body += gerbv_format(
				"<g inkscape:groupmode=\"layer\" inkscape:label=\"%s\">\n",
				labelEscaped.c_str());
			ctx.indent++;
		}

		svg_render_layer (&ctx, fileInfo->image.get(),
			fileInfo->transform, lr, lg, lb);

		if (exportLayersAsSvgLayers) {
			ctx.indent--;
			svg_indent (ctx.body, ctx.indent);
			ctx.body += "</g>\n";
		}
	}

	/* Now assemble the final SVG document */
	/* First pass complete: all styles have been collected.
	   Emit the style block into defs. */
	svg_emit_style_block (&ctx);

	/* Add the aperture hole style */
	if (ctx.styles.count > 0) {
		/* ap-hole class uses even-odd fill for cutout holes */
	}


	/* SVG header */
	svgOut += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
	svgOut += "<svg xmlns=\"http://www.w3.org/2000/svg\"";

	if (exportLayersAsSvgLayers) {
		svgOut +=
			" xmlns:inkscape=\"http://www.inkscape.org/namespaces/inkscape\"";
	}

	svgOut += " version=\"1.1\"";
	svgOut += gerbv_format(" width=\"%d\" height=\"%d\"",
		renderInfo.displayWidth, renderInfo.displayHeight);
	svgOut += gerbv_format(" viewBox=\"0 0 %d %d\">\n",
		renderInfo.displayWidth, renderInfo.displayHeight);

	/* Defs block */
	if (ctx.defs.size() > 0) {
		svgOut += "<defs>\n";
		svgOut += ctx.defs;
		svgOut += "</defs>\n";
	}

	/* Background rectangle (matching existing behavior: skip pure white/black) */
	if ((bg->red != 0xffff || bg->green != 0xffff || bg->blue != 0xffff)
	 && (bg->red != 0x0000 || bg->green != 0x0000 || bg->blue != 0x0000)) {
		svgOut += gerbv_format(
			"<rect x=\"0\" y=\"0\" width=\"100%%\" height=\"100%%\" fill=\"rgb(%u,%u,%u)\"/>\n",
			bg->red / 257, bg->green / 257, bg->blue / 257);
	}

	/* Global coordinate transform group:
	 * translate(-llx*sx, lly*sy + dh) scale(sx, -sy)
	 * This flips Y axis (Gerber Y-up to SVG Y-down). */
	svgOut += "<g transform=\"translate(";
	svg_fmt_coord (svgOut, -translateX);
	svgOut += ',';
	svg_fmt_coord (svgOut, translateY + renderInfo.displayHeight);
	svgOut += ") scale(";
	svg_fmt_coord (svgOut, renderInfo.scaleFactorX);
	svgOut += ',';
	svg_fmt_coord (svgOut, -renderInfo.scaleFactorY);
	svgOut += ")\">\n";

	/* Body content */
	svgOut += ctx.body;

	/* Close global transform group */
	svgOut += "</g>\n";
	svgOut += "</svg>\n";

	/* Write to file */
	std::ofstream svgFile (filename, std::ios::out | std::ios::binary | std::ios::trunc);
	bool writeOk = svgFile.is_open ();
	if (writeOk) {
		svgFile.write (svgOut.data (), static_cast<std::streamsize> (svgOut.size ()));
		writeOk = static_cast<bool> (svgFile);
		svgFile.close ();
	}
	if (!writeOk) {
		GERB_COMPILE_ERROR (_("Exporting error to file \"%s\""), filename);
	}
}
