/*
 * drill.c
 * Copyright (C) 2000-2006 Andreas Andersson
 *
 * $Id$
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

/** \file drill.c
    \brief Excellon drill parsing functions
    \ingroup libgerbv
*/

/*
 * 21 Feb 2007 patch for metric drill files:
 * 1) METRIC/INCH commands (partly) parsed to define units of the header
 * 2) units of the header and the program body are independent
 * 3) ICI command parsed in the header
 */

#include "gerbv.h"

#include <stdlib.h>

#ifdef HAVE_STRING_H
#include <string.h>
#endif
#include <string_view>
#include <algorithm>
#include <numbers>

#include <format>
#include <iostream>
#include <print>

#include <math.h>  /* pow(), atan2(), hypot(), cos(), sin(), fabs(), floor() */
#include <float.h> /* DBL_EPSILON */
#include <ctype.h>

#include <sys/types.h>
#include <sys/stat.h>

#ifdef HAVE_UNISTD_H
#include <unistd.h>
#endif

#include "common.h"
#include "drill.h"
#include "drill_stats.h"
#include "gerber.h"
using enum drill_g_code_t;
using enum drill_m_code_t;
using enum gerbv_layertype_t;
using enum gerbv_omit_zeros_t;


constexpr int DRILL_READ_DOUBLE_SIZE = 32;

/* Upper bound for the number of nets (holes / route segments) produced
   from a single Excellon file.  A tiny malicious file can otherwise
   request an absurd amount of nets (e.g. R2000000000, or K x M02
   pattern replays); parsing is truncated when this is reached (logged
   once). */
constexpr size_t DRILL_MAX_NETS = 1000000;

enum drill_file_section_t {
    DRILL_NONE, DRILL_HEADER, DRILL_DATA
};

enum drill_coordinate_mode_t {
    DRILL_MODE_ABSOLUTE, DRILL_MODE_INCREMENTAL
};

enum number_fmt_t {
    FMT_00_0000	/* INCH */,
    FMT_000_000	/* METRIC 6-digit, 1 um */,
    FMT_000_00	/* METRIC 5-digit, 10 um */,
    FMT_0000_00	/* METRIC 6-digit, 10 um */,
    FMT_USER	/* User defined format */
};

struct drill_pattern_entry {
    double x;
    double y;
    double prev_x;      /* start point for route segments */
    double prev_y;
    int tool;
    bool is_route;  /* false = drill hole, true = route segment */
};
using drill_pattern_entry_t = drill_pattern_entry;

struct drill_state {
    double curr_x;
    double curr_y;
    int current_tool;
    drill_file_section_t curr_section;
    drill_coordinate_mode_t coordinate_mode;
    double origin_x;
    double origin_y;
    gerbv_unit_t unit;
    /* number_format is used throughout the file itself.

       header_number_format is used to parse the tool definition C
       codes within the header.  It is fixed to FMT_00_0000 for INCH
       measures, and FMT_000_000 (1 um resolution) for metric
       measures. */
    number_fmt_t number_format, header_number_format;
    /* Used as a backup when temporarily switching to INCH. */
    number_fmt_t backup_number_format;

    /* 0 means we don't try to autodetect any of the other values */
    int autod;
    
    /* in FMT_USER this specifies the number of digits before the
     * decimal point when doing trailing zero suppression.  Otherwise
     * it is the number of digits *after* the decimal
     * place in the file
     */
    int decimals;

    /* When FILE_FORMAT=N:M is parsed, stores N (digits before decimal).
     * Used to correctly set decimals when trailing zero suppression is
     * later specified via INCH,LZ or METRIC,LZ, because decimals must be
     * N (not M) in FMT_USER + trailing suppression mode. */
    int digits_before;

    /* Routing mode state (G00/G01 + M15/M16/M17) */
    drill_g_code_t route_mode;  /* DRILL_G_DRILL (default), DRILL_G_ROUT, or DRILL_G_LINEARMOVE */
    bool       tool_down;   /* true after M15, false after M16/M17 */

    /* Arc center offsets for G02/G03 (I/J values, relative to start) */
    double delta_cp_x;
    double delta_cp_y;

    /* Arc radius for G02/G03 (A value) — alternative to I/J */
    double   arc_radius;
    bool found_arc_radius;

    /* Pattern recording state (M25/M01/M02) */
    bool in_pattern;
    std::vector<drill_pattern_entry_t> pattern_buffer;   /* Array of drill_pattern_entry_t */

    /* Axis transform state (M70/M80/M90) — toggles */
    bool swap_axis;   /* M70 */
    bool mirror_x;    /* M80 */
    bool mirror_y;    /* M90 */

};
using drill_state_t = drill_state;

/* Local function prototypes */
static drill_g_code_t drill_parse_G_code(gerb_file_t *fd,
				gerbv_image_t *image, unsigned int file_line);
static drill_m_code_t drill_parse_M_code(gerb_file_t *fd, drill_state_t *state,
				gerbv_image_t *image, unsigned int file_line);
static int drill_parse_T_code(gerb_file_t *fd, drill_state_t *state,
				gerbv_image_t *image, unsigned int file_line,
				const ToolTable *toolTable);
static int drill_parse_header_is_metric(gerb_file_t *fd, drill_state_t *state,
				gerbv_image_t *image, unsigned int file_line);
static int drill_parse_header_is_metric_comment(gerb_file_t *fd, drill_state_t *state,
                                                gerbv_image_t *image, unsigned int file_line);
static int drill_parse_header_is_inch(gerb_file_t *fd, drill_state_t *state,
				gerbv_image_t *image, unsigned int file_line);
static int drill_parse_header_is_ici(gerb_file_t *fd, drill_state_t *state,
				gerbv_image_t *image, unsigned int file_line);
static void drill_parse_coordinate(gerb_file_t *fd, char firstchar,
				gerbv_image_t *image, drill_state_t *state,
				unsigned int file_line);
static drill_state_t *new_state(void);
static gerbv_net_t *drill_add_route_segment(gerbv_image_t *image,
				drill_state_t *state,
				double prev_x, double prev_y);
static gerbv_net_t *drill_add_arc_segment(gerbv_image_t *image,
				drill_state_t *state,
				gerbv_drill_stats_t *stats,
				double prev_x, double prev_y);
static gerbv_net_t *drill_add_circle_segment(gerbv_image_t *image,
				drill_state_t *state,
				gerbv_drill_stats_t *stats,
				double start_x, double start_y,
				double center_x, double center_y,
				bool cw);
static double read_double(gerb_file_t *fd, number_fmt_t fmt,
				gerbv_omit_zeros_t omit_zeros, int decimals);
static void eat_line(gerb_file_t *fd);
static void eat_whitespace(gerb_file_t *fd);
static std::string get_line(gerb_file_t *fd);
static int file_check_str(gerb_file_t *fd, const char *str);

/* -------------------------------------------------------------- */
/* This is the list of specific attributes a drill file may have from
 * the point of view of parsing it.
 */

enum {
    SUP_NONE = 0,
    SUP_LEAD,
    SUP_TRAIL
};

static const std::vector<std::string> suppression_list{
    N_("None"),
    N_("Leading"),
    N_("Trailing")
};

static const std::vector<std::string> units_list{
    N_("inch"),
    N_("mm")
};

enum {
    HA_auto = 0,
    HA_suppression,
    HA_xy_units,
    HA_digits,
#if 0
    HA_tool_units,
#endif
};

static const gerbv_HID_Attribute drill_attribute_list[] = {
    /* This should be first */
  {N_("autodetect"), N_("Try to autodetect the file format"),
   HID_Boolean, 0, 0, {1, {}, 0}, {}, 0},

  {N_("zero_suppression"), N_("Zero suppression"),
   HID_Enum, 0, 0, {0, {}, 0}, suppression_list, 0},

  {N_("units"), N_("Length units"),
   HID_Enum, 0, 0, {0, {}, 0}, units_list, 0},

  {N_("digits"), N_("Number of digits.  For trailing zero suppression,"
   " this is the number of digits before the decimal point.  "
   "Otherwise this is the number of digits after the decimal point."),
   HID_Integer, 0, 20, {5, {}, 0}, {}, 0},

#if 0
  {"tool_units", "Tool size units",
   HID_Enum, 0, 0, {0, {}, 0}, units_list, 0},
#endif
};

void
drill_attribute_merge (gerbv_HID_Attribute *dest, int ndest, const gerbv_HID_Attribute *src, int nsrc)
{
    int i, j;

    /* Here is a brain dead merge algorithm which should make anyone cringe.
     * Still, it is simple and we won't merge many attributes and not
     * many times either.
     */

    for (i = 0 ; i < nsrc ; i++) {
	/* see if our destination wants this attribute */
	j = 0;
	while (j < ndest && src[i].name != dest[j].name)
	    j++;

	/* if we wanted it and it is the same type, copy it over */
	if (j < ndest && src[i].type == dest[j].type) {
	    dest[j].default_val = src[i].default_val;
	} else {
	    GERB_MESSAGE("Ignoring \"%s\" attribute for drill file", src[i].name.c_str());
	}
    }
}

static void
drill_update_image_info_min_max_from_bbox(gerbv_image_info_t *info,
		const gerbv_render_size_t *bbox)
{
    info->min_x = std::min(info->min_x, bbox->left);
    info->min_y = std::min(info->min_y, bbox->bottom);
    info->max_x = std::max(info->max_x, bbox->right);
    info->max_y = std::max(info->max_y, bbox->top);
}

/*
 * Adds the actual drill hole to the drawing 
 */
static gerbv_net_t *
drill_add_drill_hole (gerbv_image_t *image, drill_state_t *state)
{
    gerbv_render_size_t *bbox;
    double r;

    /* Add one to drill stats  for the current tool */
    drill_stats_increment_drill_counter(image->drill_stats.drill_list,
	    state->current_tool);

    image->netlist.emplace_back();

    gerbv_net_t *curr_net = &image->netlist.back();
    curr_net->layer = image->layers.front().get();
    curr_net->state = image->states.front().get();
    curr_net->start_x = state->curr_x;
    curr_net->start_y = state->curr_y;
    /* KLUDGE. This function isn't allowed to return anything
       but inches */
    if(state->unit == GERBV_UNIT_MM) {
	curr_net->start_x /= 25.4;
	curr_net->start_y /= 25.4;
	/* KLUDGE. All images, regardless of input format,
	   are returned in INCH format */
	curr_net->state->unit = GERBV_UNIT_INCH;
    }

    curr_net->stop_x = curr_net->start_x - state->origin_x;
    curr_net->stop_y = curr_net->start_y - state->origin_y;
    curr_net->aperture = state->current_tool;
    curr_net->aperture_state = GERBV_APERTURE_STATE_FLASH;

    /* Check if aperture is set. Ignore the below instead of
       causing SEGV... */
    if(image->aperture[state->current_tool] == nullptr) {
	return curr_net;
    }

    bbox = &curr_net->boundingBox;
    r = image->aperture[state->current_tool]->parameter[0] / 2;

    /* Set boundingBox */
    bbox->left   = curr_net->start_x - r;
    bbox->right  = curr_net->start_x + r;
    bbox->bottom = curr_net->start_y - r;
    bbox->top    = curr_net->start_y + r;

    drill_update_image_info_min_max_from_bbox(&image->info, bbox);

    return curr_net;
}

/*
 * Adds a routed line segment (G00/G01 with tool down) to the drawing.
 * Similar to drill_add_drill_hole but creates a line (APERTURE_STATE_ON)
 * instead of a flash, with start and stop coordinates.
 */
static gerbv_net_t *
drill_add_route_segment(gerbv_image_t *image, drill_state_t *state,
		double prev_x, double prev_y)
{
    gerbv_render_size_t *bbox;
    double r;
    double start_x, start_y, stop_x, stop_y;

    image->netlist.emplace_back();

    gerbv_net_t *curr_net = &image->netlist.back();
    curr_net->layer = image->layers.front().get();
    curr_net->state = image->states.front().get();

    start_x = prev_x;
    start_y = prev_y;
    stop_x = state->curr_x;
    stop_y = state->curr_y;

    if (state->unit == GERBV_UNIT_MM) {
	/* Convert to inches -- internal units */
	start_x /= 25.4;
	start_y /= 25.4;
	stop_x /= 25.4;
	stop_y /= 25.4;
	curr_net->state->unit = GERBV_UNIT_INCH;
    }

    curr_net->start_x = start_x;
    curr_net->start_y = start_y;
    curr_net->stop_x = stop_x;
    curr_net->stop_y = stop_y;
    curr_net->aperture = state->current_tool;
    curr_net->aperture_state = GERBV_APERTURE_STATE_ON;
    curr_net->interpolation = GERBV_INTERPOLATION_LINEARx1;

    /* Check if aperture is set. Ignore the below instead of
       causing SEGV... */
    if (image->aperture[state->current_tool] == nullptr) {
	return curr_net;
    }

    bbox = &curr_net->boundingBox;
    r = image->aperture[state->current_tool]->parameter[0] / 2;

    /* Set boundingBox covering both endpoints + tool radius */
    bbox->left   = std::min(start_x, stop_x) - r;
    bbox->right  = std::max(start_x, stop_x) + r;
    bbox->bottom = std::min(start_y, stop_y) - r;
    bbox->top    = std::max(start_y, stop_y) + r;

    drill_update_image_info_min_max_from_bbox(&image->info, bbox);

    return curr_net;
}

/*
 * Adds a routed arc segment (G02/G03 with tool down) to the drawing.
 */
static gerbv_net_t *
drill_add_arc_segment(gerbv_image_t *image, drill_state_t *state,
		gerbv_drill_stats_t *stats,
		double prev_x, double prev_y)
{
    gerbv_render_size_t *bbox;
    double r;
    double start_x, start_y, stop_x, stop_y;
    double delta_cp_x, delta_cp_y;
    int cw;

    image->netlist.emplace_back();

    gerbv_net_t *curr_net = &image->netlist.back();
    curr_net->layer = image->layers.front().get();
    curr_net->state = image->states.front().get();

    start_x = prev_x;
    start_y = prev_y;
    stop_x = state->curr_x;
    stop_y = state->curr_y;
    delta_cp_x = state->delta_cp_x;
    delta_cp_y = state->delta_cp_y;

    if (state->unit == GERBV_UNIT_MM) {
	/* Convert to inches -- internal units */
	start_x /= 25.4;
	start_y /= 25.4;
	stop_x /= 25.4;
	stop_y /= 25.4;
	delta_cp_x /= 25.4;
	delta_cp_y /= 25.4;
	curr_net->state->unit = GERBV_UNIT_INCH;
    }

    cw = (state->route_mode == DRILL_G_CWMOVE);

    if (state->found_arc_radius) {
	/* A-parameter arc: convert radius to center offsets.
	 * Given start (sx,sy), end (ex,ey), radius r, direction CW/CCW,
	 * solve for the arc center and derive delta_cp from it. */
	double radius = state->arc_radius;
	double dx, dy, d, h, mx, my, px, py, sign, cp_x, cp_y;

	if (state->unit == GERBV_UNIT_MM)
	    radius /= 25.4;

	dx = stop_x - start_x;
	dy = stop_y - start_y;
	d = hypot(dx, dy);

	if (d < DBL_EPSILON) {
	    /* Start == end: full circle.  Center is offset by radius
	     * perpendicular to the X axis (arbitrary choice). */
	    delta_cp_x = 0;
	    delta_cp_y = fabs(radius);
	} else if (d > 2.0 * fabs(radius)) {
	    /* Chord longer than diameter — clamp radius to minimum.
	     * This avoids sqrt of a negative number while still
	     * producing a reasonable (semicircle) arc. */
	    gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_WARNING, -1,
		    _("Arc radius %.4f too small for chord %.4f; "
		      "clamping to semicircle"),
		    fabs(radius), d);
	    delta_cp_x = dx / 2.0;
	    delta_cp_y = dy / 2.0;
	} else {
	    h = sqrt(radius * radius - (d / 2.0) * (d / 2.0));
	    mx = (start_x + stop_x) / 2.0;
	    my = (start_y + stop_y) / 2.0;

	    /* Perpendicular unit vector to the chord */
	    px = -dy / d;
	    py =  dx / d;

	    /* CW arc: center is to the right of start->end vector.
	     * CCW arc: center is to the left. */
	    sign = cw ? -1.0 : 1.0;

	    cp_x = mx + sign * h * px;
	    cp_y = my + sign * h * py;

	    delta_cp_x = cp_x - start_x;
	    delta_cp_y = cp_y - start_y;
	}

	state->found_arc_radius = false;
    }

    curr_net->start_x = start_x;
    curr_net->start_y = start_y;
    curr_net->stop_x = stop_x;
    curr_net->stop_y = stop_y;
    curr_net->aperture = state->current_tool;
    curr_net->aperture_state = GERBV_APERTURE_STATE_ON;

    curr_net->interpolation = cw ? GERBV_INTERPOLATION_CW_CIRCULAR
				 : GERBV_INTERPOLATION_CCW_CIRCULAR;

    curr_net->cirseg = gerbv_cirseg_t{};

    calc_cirseg_mq(curr_net, cw, delta_cp_x, delta_cp_y);

    /* Check if aperture is set. Skip bbox computation if not. */
    if (image->aperture[state->current_tool] == nullptr)
	return curr_net;

    /* Compute bounding box from arc geometry */
    bbox = &curr_net->boundingBox;
    r = image->aperture[state->current_tool]->parameter[0] / 2;

    {
	double ang1, ang2, step_pi_2, x, y;

	ang1 = DEG2RAD(std::min(curr_net->cirseg->angle1,
			   curr_net->cirseg->angle2));
	ang2 = DEG2RAD(std::max(curr_net->cirseg->angle1,
			   curr_net->cirseg->angle2));

	/* Start arc point */
	x = curr_net->cirseg->cp_x +
	    curr_net->cirseg->width * cos(ang1) / 2;
	y = curr_net->cirseg->cp_y +
	    curr_net->cirseg->width * sin(ang1) / 2;
	bbox->left   = x - r;
	bbox->right  = x + r;
	bbox->bottom = y - r;
	bbox->top    = y + r;

	/* Middle arc points at each 90-degree axis crossing */
	for (step_pi_2 = (floor(ang1 / (std::numbers::pi/2)) + 1) * (std::numbers::pi/2);
	     step_pi_2 < std::min(ang2, ang1 + 2 * std::numbers::pi);
	     step_pi_2 += (std::numbers::pi/2)) {
	    x = curr_net->cirseg->cp_x +
		curr_net->cirseg->width * cos(step_pi_2) / 2;
	    y = curr_net->cirseg->cp_y +
		curr_net->cirseg->width * sin(step_pi_2) / 2;
	    bbox->left   = std::min(bbox->left,   x - r);
	    bbox->right  = std::max(bbox->right,  x + r);
	    bbox->bottom = std::min(bbox->bottom, y - r);
	    bbox->top    = std::max(bbox->top,    y + r);
	}

	/* Stop arc point */
	x = curr_net->cirseg->cp_x +
	    curr_net->cirseg->width * cos(ang2) / 2;
	y = curr_net->cirseg->cp_y +
	    curr_net->cirseg->width * sin(ang2) / 2;
	bbox->left   = std::min(bbox->left,   x - r);
	bbox->right  = std::max(bbox->right,  x + r);
	bbox->bottom = std::min(bbox->bottom, y - r);
	bbox->top    = std::max(bbox->top,    y + r);
    }

    drill_update_image_info_min_max_from_bbox(&image->info, bbox);

    return curr_net;
}

/* -------------------------------------------------------------- */
/* Full-circle arc net for G32/G33 canned cycles.
 * start_x/y is the point on the circle (tool position before G-code),
 * center_x/y is the circle center. Both in file units. */
static gerbv_net_t *
drill_add_circle_segment(gerbv_image_t *image, drill_state_t *state,
	gerbv_drill_stats_t *stats,
	double start_x, double start_y,
	double center_x, double center_y, bool cw)
{
    gerbv_render_size_t *bbox;
    double r, tool_r;
    double cx, cy, sx, sy;
    double start_angle;

    image->netlist.emplace_back();

    gerbv_net_t *curr_net = &image->netlist.back();
    curr_net->layer = image->layers.front().get();
    curr_net->state = image->states.front().get();

    sx = start_x;
    sy = start_y;
    cx = center_x;
    cy = center_y;

    if (state->unit == GERBV_UNIT_MM) {
	sx /= 25.4;
	sy /= 25.4;
	cx /= 25.4;
	cy /= 25.4;
	curr_net->state->unit = GERBV_UNIT_INCH;
    }

    /* Full circle: start == stop (returns to same point) */
    curr_net->start_x = sx;
    curr_net->start_y = sy;
    curr_net->stop_x = sx;
    curr_net->stop_y = sy;
    curr_net->aperture = state->current_tool;
    curr_net->aperture_state = GERBV_APERTURE_STATE_ON;
    curr_net->interpolation = cw ? GERBV_INTERPOLATION_CW_CIRCULAR
				 : GERBV_INTERPOLATION_CCW_CIRCULAR;

    /* Populate cirseg for full 360 degree circle */
    curr_net->cirseg = gerbv_cirseg_t{};

    r = hypot(sx - cx, sy - cy);
    curr_net->cirseg->cp_x = cx;
    curr_net->cirseg->cp_y = cy;
    curr_net->cirseg->width = r * 2.0;
    curr_net->cirseg->height = r * 2.0;

    /* Angle from center to start point */
    start_angle = RAD2DEG(atan2(sy - cy, sx - cx));
    if (start_angle < 0)
	start_angle += 360.0;

    if (cw) {
	curr_net->cirseg->angle1 = start_angle;
	curr_net->cirseg->angle2 = start_angle - 360.0;
    } else {
	curr_net->cirseg->angle1 = start_angle;
	curr_net->cirseg->angle2 = start_angle + 360.0;
    }

    /* Bounding box: full circle centered at (cx, cy) with tool radius */
    if (image->aperture[state->current_tool] == nullptr)
	return curr_net;

    bbox = &curr_net->boundingBox;
    tool_r = image->aperture[state->current_tool]->parameter[0] / 2;

    bbox->left   = cx - r - tool_r;
    bbox->right  = cx + r + tool_r;
    bbox->bottom = cy - r - tool_r;
    bbox->top    = cy + r + tool_r;

    drill_update_image_info_min_max_from_bbox(&image->info, bbox);

    return curr_net;
}

/* -------------------------------------------------------------- */
std::unique_ptr<gerbv_image_t>
parse_drillfile(gerb_file_t &fd, std::span<const gerbv_HID_Attribute> attr_list, int reload,
		const ToolTable *toolTable)
{
    drill_state_t *state = nullptr;
    gerbv_net_t *curr_net = nullptr;
    gerbv_HID_Attribute *hid_attrs;
    int read;
    bool parsing_done = false;
    gerbv_drill_stats_t *stats;
    std::string tmps;
    unsigned int file_line = 1;
    /* Log-once flags for the DoS-cap truncations below. */
    bool net_cap_logged = false;
    bool repeat_cap_logged = false;

    /*
     * many locales redefine "." as "," and so on, so sscanf and strtod
     * has problems when reading files using %f format.
     * Fixes bug #1963618 reported by Lorenzo Marcantonio.
     * The guard restores the caller's LC_NUMERIC on return, so parsing
     * does not leave process-wide locale state mutated for the host.
     */
    const CLocaleGuard cLocaleGuard;

    /* Create new image for this layer */
    DPRINTF("In parse_drillfile, about to create image for this layer");

    std::unique_ptr<gerbv_image_t> image = gerbv_create_image("Excellon Drill File");

    if (reload && !attr_list.empty()) {
	/* Copy the caller's attribute list over the defaults. */
	image->info.attr_list = gerbv_attribute_dup(attr_list);

    } else {
	/* Copy in the default attribute list for drill files.  We make a
	 * copy here because we will allow per-layer editing of the
	 * attributes.
	 */
	image->info.attr_list = gerbv_attribute_dup (drill_attribute_list);

	/* now merge any project attributes */
	drill_attribute_merge (image->info.attr_list.data(),
			static_cast<int>(image->info.attr_list.size()),
			 attr_list.data(), static_cast<int>(attr_list.size()));
    }
    
    image->layertype = GERBV_LAYERTYPE_DRILL;
    stats = &image->drill_stats;

    /* Create local state variable to track photoplotter state */
    state = new_state();

    image->format = std::make_unique<gerbv_format_t>();

    image->format->omit_zeros = GERBV_OMIT_ZEROS_UNSPECIFIED;

    hid_attrs = image->info.attr_list.data();

    if (!hid_attrs[HA_auto].default_val.int_value) {
	state->autod = 0;
	state->number_format = FMT_USER;
	state->decimals = hid_attrs[HA_digits].default_val.int_value;

	if (GERBV_UNIT_MM == hid_attrs[HA_xy_units].default_val.int_value) {
	    state->unit = GERBV_UNIT_MM;
	}

	switch (hid_attrs[HA_suppression].default_val.int_value) {
	case SUP_LEAD:
	    image->format->omit_zeros = GERBV_OMIT_ZEROS_LEADING;
	    break;
	    
	case SUP_TRAIL:
	    image->format->omit_zeros = GERBV_OMIT_ZEROS_TRAILING;
	    break;

	default:
	    image->format->omit_zeros = GERBV_OMIT_ZEROS_EXPLICIT;
	    break;
	}
    }

    DPRINTF("{}():  Starting parsing of drill file \"{}\"",
		__FUNCTION__, fd.name().c_str());

    while (!parsing_done && (read = fd.get()) != EOF) {

	switch (static_cast<char>(read)) {

	case ';' :
	    /* Comment found. Eat rest of line */
	    if (drill_parse_header_is_metric_comment(&fd, state, image.get(), file_line)) {
		break;
	    }
	    tmps = get_line(&fd);
	    gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
		    _("Comment \"%s\" at line %u in file \"%s\""),
		    tmps.c_str(), file_line, fd.name().c_str());
	    DPRINTF("    Comment with ';' \"{}\" at line {}",
		    tmps.c_str(), file_line);
	    break;

	case 'A' :
	    /* ATC,ON/OFF — automatic tool change.  Machine-only command
	     * found in Zuken CR-8000 Excellon output.  Silently ignored,
	     * similar to DETECT,ON/OFF.  See issue #93. */
	    fd.unget();
	    tmps = get_line(&fd);
	    if (tmps == "ATC,ON" ||
		tmps == "ATC,OFF") {
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
			_("Ignoring ATC command \"%s\" "
			    "at line %u in file \"%s\""),
			tmps.c_str(), file_line, fd.name().c_str());
	    } else {
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
			_("Undefined code \"%s\" "
			    "at line %u in file \"%s\""),
			tmps.c_str(), file_line, fd.name().c_str());
	    }
	    break;

	case 'D' :
	    fd.unget();
	    tmps = get_line (&fd);
	    if (tmps == "DETECT,ON" ||
		tmps == "DETECT,OFF") {
		const char *tmps3;
		if (tmps == "DETECT,ON") {
		    tmps3 = "ON";
		} else {
		    tmps3 = "OFF";
		}

		/* broken tool detect on/off.  Silently ignored. */
		if (!stats->detect.empty()) {
		    stats->detect = gerbv_format("%s\n%s", stats->detect.c_str(),
						 tmps3);
		} else {
		    stats->detect = tmps3;
		}
	    } else {
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
			_("Unrecognised string \"%s\" in header "
			    "at line %u in file \"%s\""),
			tmps.c_str(), file_line, fd.name().c_str());
	    }
	    break;

	case 'F' :
	    fd.unget();
	    tmps = get_line (&fd);

	    /* Silently ignore FMAT,2.  Not sure what others are allowed */
	    if (tmps == "FMAT,2") {
		break;
	    }

	    if (tmps == "FMAT,1") {
		gerbv_stats_printf(stats->error_list,
			GERBV_MESSAGE_ERROR, -1,
			_("File in unsupported format 1 "
			    "at line %u in file \"%s\""),
			file_line, fd.name().c_str());

		delete state;
		return nullptr;
	    }
	    
	    gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_ERROR, -1,
			    _("Unrecognised string \"%s\" in header "
				    "at line %u in file \"%s\""),
			    tmps.c_str(), file_line, fd.name().c_str());

	    break;

	case 'G': {
	    /* Most G codes aren't used, for now */
	    drill_g_code_t  g_code;

	    switch (g_code = drill_parse_G_code(&fd, image.get(), file_line)) {

	    case DRILL_G_DRILL :
		/* Drill mode - reset routing state */
		state->route_mode = DRILL_G_DRILL;
		state->tool_down = false;
		break;

	    case DRILL_G_ROUT :         /* G00 - rapid positioning */
		state->route_mode = DRILL_G_ROUT;
		break;
	    case DRILL_G_LINEARMOVE :   /* G01 - linear routing */
		state->route_mode = DRILL_G_LINEARMOVE;
		break;
	    case DRILL_G_CWMOVE :      /* G02 - CW arc routing */
		state->route_mode = DRILL_G_CWMOVE;
		break;
	    case DRILL_G_CCWMOVE :     /* G03 - CCW arc routing */
		state->route_mode = DRILL_G_CCWMOVE;
		break;

	    case DRILL_G_SLOT : {
		/* Parse drilled slot end coords */
		gerbv_render_size_t *bbox;
		double r;

		if (EOF == (read = fd.get())) {
		    gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_ERROR, -1,
			    _("Unexpected EOF found in file \"%s\""),
			    fd.name().c_str());
		    break;
		}

		drill_parse_coordinate(&fd, read, image.get(), state, file_line);

		if (curr_net == nullptr)
		    break;	/* slot before any net exists: nothing to modify */

		/* Modify last curr_net as drilled slot */
		bbox = &curr_net->boundingBox;
		curr_net->stop_x = state->curr_x;
		curr_net->stop_y = state->curr_y;

		if (state->unit == GERBV_UNIT_MM) {
		    /* Convert to inches -- internal units */
		    curr_net->stop_x /= 25.4;
		    curr_net->stop_y /= 25.4;
		}

		/* Check if aperture is set. Skip bbox computation if not. */
		if (image->aperture[state->current_tool] == nullptr)
			break;

		r = image->aperture[state->current_tool]->parameter[0]/2;

		/* Update boundingBox with drilled slot stop_x,y coords */
		bbox->left   = std::min(bbox->left,   curr_net->stop_x - r);
		bbox->right  = std::max(bbox->right,  curr_net->stop_x + r);
		bbox->bottom = std::min(bbox->bottom, curr_net->stop_y - r);
		bbox->top    = std::max(bbox->top,    curr_net->stop_y + r);

		drill_update_image_info_min_max_from_bbox(&image->info, bbox);

		curr_net->aperture_state = GERBV_APERTURE_STATE_ON;

		break;
	    }

	    case DRILL_G_ROUTSLOT : {
		/* G87 routed slot: read end XY coordinate, then create
		 * a routed line segment from current position to end */
		double prev_x = state->curr_x;
		double prev_y = state->curr_y;

		if (EOF == (read = fd.get())) {
		    gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_ERROR, -1,
			    _("Unexpected EOF found in file \"%s\""),
			    fd.name().c_str());
		    break;
		}

		drill_parse_coordinate(&fd, read, image.get(), state, file_line);

		curr_net = drill_add_route_segment(image.get(), state,
			prev_x, prev_y);
		break;
	    }
                       
	    case DRILL_G_ROUTCIRCLE:       /* G32 -- routed CW circle */
	    case DRILL_G_ROUTCIRCLECCW: {  /* G33 -- routed CCW circle */
		double circ_start_x = state->curr_x;
		double circ_start_y = state->curr_y;

                if (EOF == (read = fd.get())) {
		    gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_ERROR, -1,
			    _("Unexpected EOF found in file \"%s\""),
			    fd.name().c_str());
		    break;
		}

		/* Parse center coordinates */
		drill_parse_coordinate(&fd, read, image.get(), state, file_line);

		/* curr_x/y now holds the center; start is on the circle */
		curr_net = drill_add_circle_segment(image.get(), state, stats,
			circ_start_x, circ_start_y,
			state->curr_x, state->curr_y,
			g_code == DRILL_G_ROUTCIRCLE);

		/* Restore position (full circle returns to origin) */
		state->curr_x = circ_start_x;
		state->curr_y = circ_start_y;
                    
        break;
        }

	    case DRILL_G_ABSOLUTE :
		state->coordinate_mode = DRILL_MODE_ABSOLUTE;
		break;

	    case DRILL_G_INCREMENTAL :
		state->coordinate_mode = DRILL_MODE_INCREMENTAL;
		break;

	    case DRILL_G_ZEROSET :
		if (EOF == (read = fd.get())) {
		    gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_ERROR, -1,
			    _("Unexpected EOF found in file \"%s\""),
			    fd.name().c_str());
		    break;
		}

		drill_parse_coordinate(&fd, static_cast<char>(read), image.get(),
			state, file_line);
		state->origin_x = state->curr_x;
		state->origin_y = state->curr_y;
		break;

	    case DRILL_G_UNKNOWN:
		tmps = get_line(&fd);
		gerbv_stats_printf(stats->error_list,
			GERBV_MESSAGE_ERROR, -1,
			_("Unrecognized string \"%s\" found "
			    "at line %u in file \"%s\""),
			tmps.c_str(), file_line, fd.name().c_str());
		break;

	    case DRILL_G_OVERRIDETOOLSPEED:        /* G07 */
	    case DRILL_G_VISTOOL:                  /* G34 */
	    case DRILL_G_VISSINGLEPOINTOFFSET:     /* G35 */
	    case DRILL_G_VISMULTIPOINTTRANS:       /* G36 */
	    case DRILL_G_VISCANCEL:                /* G37 */
	    case DRILL_G_VISCORRHOLEDRILL:         /* G38 */
	    case DRILL_G_VISAUTOCALIBRATION:       /* G39 */
	    case DRILL_G_CUTTERCOMPOFF:            /* G40 */
	    case DRILL_G_CUTTERCOMPLEFT:           /* G41 */
	    case DRILL_G_CUTTERCOMPRIGHT:          /* G42 */
	    case DRILL_G_VISSINGLEPOINTOFFSETREL:  /* G45 */
	    case DRILL_G_VISMULTIPOINTTRANSREL:    /* G46 */
	    case DRILL_G_VISCANCELREL:             /* G47 */
	    case DRILL_G_VISCORRHOLEDRILLREL:      /* G48 */
	    case DRILL_G_PACKDIP2:                 /* G81 */
	    case DRILL_G_PACKDIP:                  /* G82 */
	    case DRILL_G_PACK8PINL:                /* G83 */
	    case DRILL_G_CIRLE:                    /* G84 */
		eat_line(&fd);
		gerbv_stats_printf(stats->error_list,
			GERBV_MESSAGE_NOTE, -1,
			_("Ignoring machine-only G%02d (%s) "
			    "at line %u in file \"%s\""),
			static_cast<int>(g_code), _(drill_g_code_name(g_code)),
			file_line, fd.name().c_str());
		break;

	    default:
		eat_line(&fd);
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
			_("Unsupported G%02d (%s) code "
			    "at line %u in file \"%s\""),
			static_cast<int>(g_code), drill_g_code_name(g_code),
			file_line, fd.name().c_str());
		break;
	    }

	    break;
	}

	case 'I':
	    fd.unget(); /* To compare full string in function or
				report full string  */
	    if (drill_parse_header_is_inch(&fd, state, image.get(), file_line)) {
		break;
	    }

	    if (drill_parse_header_is_ici(&fd, state, image.get(), file_line)) {
		break;
	    }

	    tmps = get_line(&fd);
	    gerbv_stats_printf(stats->error_list,
		    GERBV_MESSAGE_ERROR, -1,
		    _("Unrecognized string \"%s\" found "
			"at line %u in file \"%s\""),
		    tmps.c_str(), file_line, fd.name().c_str());

	    break;

	case 'M': {
	    drill_m_code_t m_code;

	    switch (m_code = drill_parse_M_code(&fd, state, image.get(), file_line)) {
	    case DRILL_M_HEADER :
		state->curr_section = DRILL_HEADER;
		break;
	    case DRILL_M_HEADEREND :
		state->curr_section = DRILL_DATA;

		if (image->format->omit_zeros == GERBV_OMIT_ZEROS_UNSPECIFIED) {
		    /* Excellon says they default to specify leading
		       zeros, i.e. omit trailing zeros.	 The Excellon
		       files floating around that don't specify the
		       leading/trailing zeros in the header seem to
		       contradict to this though.

		       XXX We should probably ask the user. */

		    gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_ERROR, -1,
			    _("End of Excellon header reached "
				"but no leading/trailing zero "
				"handling specified "
				"at line %u in file \"%s\""),
			    file_line, fd.name().c_str());
		    gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_WARNING, -1,
			    _("Assuming leading zeros in file \"%s\""),
			    fd.name().c_str());
		    image->format->omit_zeros = GERBV_OMIT_ZEROS_LEADING;
		}
		break;
	    case DRILL_M_METRIC :
		if (state->unit == GERBV_UNIT_UNSPECIFIED
		&&  state->curr_section != DRILL_HEADER) {
		    double size;

		    gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_WARNING, -1,
			    _("M71 code found but no METRIC "
				"specification in header "
				"at line %u in file \"%s\""),
			    file_line, fd.name().c_str());
		    gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_WARNING, -1,
			    _("Assuming all tool sizes are MM in file \"%s\""),
			    fd.name().c_str());

		    stats = &image->drill_stats;
		    for (int tool_num = TOOL_MIN; tool_num < TOOL_MAX;
			    tool_num++) {
			if (image->aperture[tool_num]) {
			    /* First update stats.   Do this before changing drill dias.
			     * Maybe also put error into stats? */
			    size = image->aperture[tool_num]->parameter[0];
			    drill_stats_modify_drill_list(stats->drill_list, 
							  tool_num, 
							  size, 
							  "MM");
			    /* Now go back and update all tool dias, since
			     * tools are displayed in inch units
			     */
			    image->aperture[tool_num]->parameter[0] /= 25.4;
			}
		    }
		}
		if (state->autod) {
		    state->number_format = state->backup_number_format;
		    state->unit = GERBV_UNIT_MM;
		}
		break;
	    case DRILL_M_IMPERIAL :
		if (state->autod) {
		    if (state->number_format != FMT_00_0000) {
			/* save metric format definition for later */
			state->backup_number_format = state->number_format;
		    }
		    state->number_format = FMT_00_0000;
		    state->decimals = 4;
		    state->unit = GERBV_UNIT_INCH;
		}

		break;
	    case DRILL_M_CANNEDTEXTX :
	    case DRILL_M_CANNEDTEXTY :
		tmps = get_line(&fd);
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
			_("Canned text \"%s\" "
			    "at line %u in drill file \"%s\""),
			tmps.c_str(), file_line, fd.name().c_str());
		break;
	    case DRILL_M_MESSAGELONG :
	    case DRILL_M_MESSAGE :
		tmps = get_line(&fd);
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
			_("Message \"%s\" embedded "
			    "at line %u in drill file \"%s\""),
			tmps.c_str(), file_line, fd.name().c_str());
		break;
	    case DRILL_M_PATTERN:    /* M25 — begin pattern recording */
		state->in_pattern = true;
		state->pattern_buffer.clear();
		break;

	    case DRILL_M_PATTERNEND:    /* M01 — end pattern recording */
		state->in_pattern = false;
		break;

	    case DRILL_M_REPEATPATTERNOFFSET: {    /* M02 — repeat pattern at offset */
		double offset_x = 0.0, offset_y = 0.0;
		int c, saved_tool;

		/* Parse X/Y offsets (same format as R-code step) */
		c = fd.get();
		if (c == 'X') {
		    offset_x = read_double(&fd, state->number_format,
			    image->format->omit_zeros, state->decimals);
		    c = fd.get();
		}
		if (c == 'Y') {
		    offset_y = read_double(&fd, state->number_format,
			    image->format->omit_zeros, state->decimals);
		} else {
		    fd.unget();
		}

		/* Replay buffered drills at offset */
		if (!state->pattern_buffer.empty()) {
		    double save_x = state->curr_x;
		    double save_y = state->curr_y;
		    saved_tool = state->current_tool;

		    for (unsigned int i = 0; i < state->pattern_buffer.size(); i++) {
			/* Bound the replay: K M02 lines replaying N
			 * buffered holes would otherwise produce N*K nets. */
			if (image->netlist.size() >= DRILL_MAX_NETS) {
			    if (!net_cap_logged) {
				net_cap_logged = true;
				gerbv_stats_printf(stats->error_list,
				    GERBV_MESSAGE_WARNING, -1,
				    _("Drill file \"%s\" exceeds %zu nets "
					"at line %u; truncating"),
				    fd.name().c_str(), DRILL_MAX_NETS,
				    file_line);
			    }
			    break;
			}
			drill_pattern_entry_t *e = &state->pattern_buffer[i];
			state->current_tool = e->tool;
			state->curr_x = e->x + offset_x;
			state->curr_y = e->y + offset_y;

			if (e->is_route) {
			    curr_net = drill_add_route_segment(image.get(), state,
				    e->prev_x + offset_x,
				    e->prev_y + offset_y);
			} else {
			    curr_net = drill_add_drill_hole(image.get(), state);
			}
		    }

		    state->curr_x = save_x;
		    state->curr_y = save_y;
		    state->current_tool = saved_tool;
		}
		break;
	    }

	    case DRILL_M_TOOLTIPCHECK:
		break;

	    case DRILL_M_ZAXISROUTEPOSITIONDEPTHCTRL: /* M14 */
	    case DRILL_M_ZAXISROUTEPOSITION:          /* M15 */
		state->tool_down = true;
		break;
	    case DRILL_M_RETRACTCLAMPING:             /* M16 */
	    case DRILL_M_RETRACTNOCLAMPING:           /* M17 */
		state->tool_down = false;
		break;

	    case DRILL_M_SWAPAXIS:                    /* M70 */
		state->swap_axis = !state->swap_axis;
		break;
	    case DRILL_M_MIRRORX:                     /* M80 */
		state->mirror_x = !state->mirror_x;
		break;
	    case DRILL_M_MIRRORY:                     /* M90 */
		state->mirror_y = !state->mirror_y;
		break;

	    case DRILL_M_END :
		/* M00 has optional arguments */
		eat_line(&fd);
		/* M00 ends the program the same way as M30 */
		[[fallthrough]];

	    case DRILL_M_ENDREWIND :
		parsing_done = true;
		break;

	    case DRILL_M_UNKNOWN:
		fd.unget(); /* To compare full string in function or
				    report full string  */
		if (drill_parse_header_is_metric(&fd, state, image.get(), file_line)) {
		    break;
		}

		stats->M_unknown++;
		tmps = get_line(&fd);
		gerbv_stats_printf(stats->error_list,
			GERBV_MESSAGE_ERROR, -1,
			_("Unrecognized string \"%s\" found "
			    "at line %u in file \"%s\""),
			tmps.c_str(), file_line, fd.name().c_str());

		break;

	    case DRILL_M_STOPOPTIONAL:                    /* M06 */
	    case DRILL_M_SANDREND:                        /* M08 */
	    case DRILL_M_STOPINSPECTION:                  /* M09 */
	    case DRILL_M_VISANDRPATTERN:                  /* M50 */
	    case DRILL_M_VISANDRPATTERNREWIND:            /* M51 */
	    case DRILL_M_VISANDRPATTERNOFFSETCOUNTERCTRL: /* M52 */
	    case DRILL_M_REFSCALING:                      /* M60 */
	    case DRILL_M_REFSCALINGEND:                   /* M61 */
	    case DRILL_M_PECKDRILLING:                    /* M62 */
	    case DRILL_M_PECKDRILLINGEND:                 /* M63 */
		eat_line(&fd);
		gerbv_stats_printf(stats->error_list,
			GERBV_MESSAGE_NOTE, -1,
			_("Ignoring machine-only M%02d (%s) "
			    "at line %u in file \"%s\""),
			static_cast<int>(m_code), _(drill_m_code_name(m_code)),
			file_line, fd.name().c_str());
		break;

	    default:
		stats->M_unknown++;
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
			_("Unsupported M%02d (%s) code found "
			    "at line %u in file \"%s\""),
			static_cast<int>(m_code), _(drill_m_code_name(m_code)),
			file_line, fd.name().c_str());
		break;
	    } /* switch(m_code) */

	    break;
	} /* case 'M' */

	case 'R':
	    if (state->curr_section == DRILL_HEADER) {
		stats->unknown++;
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
			_("Not allowed 'R' code in the header "
			    "at line %u in file \"%s\""),
			file_line, fd.name().c_str());
	    } else {
	      double start_x, start_y;
	      double step_x, step_y;
	      int c;
	      int rcnt;
	      /*
	       * This is the "Repeat hole" command.  Format is:
	       * R##[X##][Y##]
	       * This repeats the previous hole stepping in the X and
	       * Y increments give.  Example:
	       * R04X0.1 -- repeats the drill hole 4 times, stepping
	       * 0.1" in the X direction.  Note that the X and Y step
	       * sizes default to zero if not given and that they use
	       * the same format and units as the normal X,Y
	       * coordinates.
	       */
	      stats->R++;

	      start_x = state->curr_x;
	      start_y = state->curr_y;

	      /* figure out how many repeats there are */
	      c = fd.get();
	      rcnt = 0;
	      while ( '0' <= c && c <= '9') {
		/* Clamp while parsing: R2000000000 would overflow int
		   and request billions of holes. */
		if (static_cast<size_t>(rcnt) >= DRILL_MAX_NETS) {
		    rcnt = static_cast<int>(DRILL_MAX_NETS);
		    if (!repeat_cap_logged) {
			repeat_cap_logged = true;
			gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_WARNING, -1,
			    _("Repeat count truncated to %zu at line %u "
				"in drill file \"%s\""),
			    DRILL_MAX_NETS, file_line, fd.name().c_str());
		    }
		} else {
		    rcnt = 10*rcnt + (c - '0');
		}
		c = fd.get();
	      }
	      DPRINTF("working on R code (repeat) with a number of reps equal to {}", rcnt);

	      step_x = 0.0;
	      if (c == 'X') {
		step_x = read_double(&fd, state->number_format, image->format->omit_zeros, state->decimals);
		c = fd.get();
	      }

	      step_y = 0.0;
	      if( c == 'Y') {
		  step_y = read_double(&fd, state->number_format, image->format->omit_zeros, state->decimals);
	      } else {
		fd.unget();
	      }
	      
	      DPRINTF("Getting ready to repeat the drill {} times with delta_x = {:.6g}, delta_y = {:.6g}", rcnt, step_x, step_y);

	      /* spit out the drills */
	      for (c = 1 ; c <= rcnt ; c++) {
		if (image->netlist.size() >= DRILL_MAX_NETS) {
		    if (!net_cap_logged) {
			net_cap_logged = true;
			gerbv_stats_printf(stats->error_list,
			    GERBV_MESSAGE_WARNING, -1,
			    _("Drill file \"%s\" exceeds %zu nets "
				"at line %u; truncating"),
			    fd.name().c_str(), DRILL_MAX_NETS, file_line);
		    }
		    break;
		}
		state->curr_x = start_x + c*step_x;
		state->curr_y = start_y + c*step_y;
		DPRINTF("    Repeat #{} - new location is ({:.6g}, {:.6g})", c, state->curr_x, state->curr_y);
		curr_net = drill_add_drill_hole (image.get(), state);
		if (state->in_pattern) {
		    drill_pattern_entry_t entry = {
			state->curr_x, state->curr_y,
			0, 0, state->current_tool, false
		    };
		    state->pattern_buffer.push_back(entry);
		}
	      }

	    }
	    break;

	case 'S':
	    gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
		    _("Ignoring setting spindle speed "
			"at line %u in drill file \"%s\""),
		    file_line, fd.name().c_str());
	    eat_line(&fd);
	    break;
	case 'T':
	    drill_parse_T_code(&fd, state, image.get(), file_line, toolTable);
	    state->route_mode = DRILL_G_DRILL;
	    state->tool_down = false;
	    state->delta_cp_x = 0;
	    state->delta_cp_y = 0;
	    break;
	case 'V' :
	    fd.unget();
	    tmps = get_line (&fd);
	    /* Silently ignore VER,1.  Not sure what others are allowed */
	    if (tmps != "VER,1") {
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
			_("Undefined string \"%s\" in header "
			    "at line %u in file \"%s\""),
			tmps.c_str(), file_line, fd.name().c_str());
	    }
	    break;

	case 'X':
	case 'Y': {
	    double prev_x = state->curr_x;
	    double prev_y = state->curr_y;

	    /* Parse the coordinate(s) */
	    drill_parse_coordinate(&fd, read, image.get(), state, file_line);

	    if ((state->route_mode == DRILL_G_ROUT ||
		 state->route_mode == DRILL_G_LINEARMOVE ||
		 state->route_mode == DRILL_G_CWMOVE ||
		 state->route_mode == DRILL_G_CCWMOVE) && !state->tool_down) {
		/* Routing mode, tool up: reposition only, no geometry */
		state->delta_cp_x = 0;
		state->delta_cp_y = 0;
		state->found_arc_radius = false;
		break;
	    }

	    if ((state->route_mode == DRILL_G_CWMOVE ||
		 state->route_mode == DRILL_G_CCWMOVE) && state->tool_down) {
		/* Arc routing mode, tool down: create arc segment */
		curr_net = drill_add_arc_segment(image.get(), state, stats,
			prev_x, prev_y);
		state->delta_cp_x = 0;
		state->delta_cp_y = 0;
		state->found_arc_radius = false;
	    } else if ((state->route_mode == DRILL_G_LINEARMOVE ||
		 state->route_mode == DRILL_G_ROUT) && state->tool_down) {
		/* Routing mode, tool down: create line segment */
		curr_net = drill_add_route_segment(image.get(), state,
			prev_x, prev_y);
		if (state->in_pattern) {
		    drill_pattern_entry_t entry = {
			state->curr_x, state->curr_y,
			prev_x, prev_y, state->current_tool, true
		    };
		    state->pattern_buffer.push_back(entry);
		}
	    } else {
		/* Drill mode (default): create flash hole */
		curr_net = drill_add_drill_hole(image.get(), state);
		if (state->in_pattern) {
		    drill_pattern_entry_t entry = {
			state->curr_x, state->curr_y,
			0, 0, state->current_tool, false
		    };
		    state->pattern_buffer.push_back(entry);
		}
	    }
	    break;
	}

	case '%':
	    state->curr_section = DRILL_DATA;
	    break;

	case '\n' :
	    file_line++;

	    /* Get <CR> char, if any, from <LF><CR> pair */
	    read = fd.get();
	    if (read != '\r' && read != EOF) {
		    fd.unget();
	    }
	    break;

	case '\r' :
	    file_line++;

	    /* Get <LF> char, if any, from <CR><LF> pair */
	    read = fd.get();
	    if (read != '\n' && read != EOF) {
		    fd.unget();
	    }
	    break;

	case ' ' :	/* White space */
	case '\t' :
	    break;

	default:
	    stats->unknown++;

	    if (DRILL_HEADER == state->curr_section) {
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
			_("Undefined code '%s' (0x%x) found in header "
			    "at line %u in file \"%s\""),
			gerbv_escape_char(read), read,
			file_line, fd.name().c_str());
		fd.unget();

		/* Unrecognised crap in the header is thrown away */
		tmps = get_line(&fd);
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
			_("Unrecognised string \"%s\" in header "
			    "at line %u in file \"%s\""),
			tmps.c_str(), file_line, fd.name().c_str());
	    } else {
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
			_("Ignoring undefined character '%s' (0x%x) "
			    "found inside data at line %u in file \"%s\""),
			gerbv_escape_char(read), read, file_line, fd.name().c_str());
	    }
	}
    }

    if (!parsing_done) {
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("No EOF found in drill file \"%s\""), fd.name().c_str());
    }

    DPRINTF("{}():  Populating file attributes", __FUNCTION__);

    hid_attrs = image->info.attr_list.data();

    switch (state->unit) {
    case GERBV_UNIT_MM:
	hid_attrs[HA_xy_units].default_val.int_value = GERBV_UNIT_MM;
	break;

    default:
	hid_attrs[HA_xy_units].default_val.int_value = GERBV_UNIT_INCH;
	break;
    }

    switch (state->number_format) {
    case FMT_000_00:
    case FMT_0000_00:
	hid_attrs[HA_digits].default_val.int_value = 2;
	break;

    case FMT_000_000:
	hid_attrs[HA_digits].default_val.int_value = 3;
	break;
	
    case FMT_00_0000:
	hid_attrs[HA_digits].default_val.int_value = 4;
	break;
	
    case FMT_USER:
	DPRINTF("{}():  Keeping user specified number of decimal places ({})",
		 __FUNCTION__,
		 hid_attrs[HA_digits].default_val.int_value);
	break;
	
    default:
	break;
    }

    switch (image->format->omit_zeros) {
    case GERBV_OMIT_ZEROS_LEADING:
	hid_attrs[HA_suppression].default_val.int_value = SUP_LEAD;
	break;
	    
    case GERBV_OMIT_ZEROS_TRAILING:
	hid_attrs[HA_suppression].default_val.int_value = SUP_TRAIL;
	break;

    default:
	hid_attrs[HA_suppression].default_val.int_value = SUP_NONE;
	break;
    }

    delete state;

    return image;
} /* parse_drillfile */


/* -------------------------------------------------------------- */
/*! Read the next line of the file for drill-file sniffing.
 *  Returns false at end of data.  The line is returned with its
 *  trailing '\n' (if any) intact, as the old fgets() buffer had it;
 *  a final line without a terminator is returned as-is.
 */
static bool
read_sniff_line(gerb_file_t *fd, std::string &line)
{
    if (fd->pos() >= fd->datalen())
	return false;

    std::size_t start = fd->pos();
    line = fd->get_string('\n');
    if (fd->pos() > start) {
	fd->get();       /* consume the '\n' */
	line += '\n';    /* keep it in the inspected data, as fgets() did */
	return true;
    }

    /* No '\n' ahead: either an empty line ("\n"), or the last line of
     * the file runs to EOF without a terminator. */
    int c = fd->get();
    if (c == '\n') {
	line += '\n';
	return true;
    }
    fd->unget();
    while (fd->pos() < fd->datalen())
	line += static_cast<char>(fd->get());
    return true;
} /* read_sniff_line */


/* -------------------------------------------------------------- */
/*
 * Checks for signs that this is a drill file
 * Returns true if it is, false if not.
 */
bool
drill_file_p(gerb_file_t *fd, bool *returnFoundBinary)
{
    int ascii;
    int zero = 48; /* ascii 0 */
    int nine = 57; /* ascii 9 */
    bool found_binary = false;
    bool found_M48 = false;
    bool found_M30 = false;
    bool found_percent = false;
    bool found_T = false;
    bool found_X = false;
    bool found_Y = false;
    bool end_comments=false;
    std::string line;
    std::size_t pos;

    fd->rewind();
    while (read_sniff_line(fd, line)) {
	/* check for comments at top of file.  */
	if(!end_comments){
		if(line.find(';') != std::string::npos){/* comments at top of file  */
			/* The original code scanned this line for a '\n'
			 * followed by a character that is not ';', '\r'
			 * or '\n', to find where the comment block ends,
			 * and resumed parsing after it.  A single line
			 * read can only hold a '\n' at its very end, so
			 * that scan never matched: every line containing
			 * ';' was skipped until the first line without
			 * one. */
			continue;
		} else {
			end_comments=true;
		}
	}

	/* First look through the file for indications of its type */

	/* check that file is not binary (non-printing chars) */
	for (char c : line) {
	    ascii = static_cast<int>(c);
	    if ((ascii > 128) || (ascii < 0)) {
		found_binary = true;
	    }
	}

	/* Check for M48 = start of drill header */
	if (line.find("M48") != std::string::npos) {
	    found_M48 = true;
	}

	/* Check for M30 = end of drill program */
	if (line.find("M30") != std::string::npos) {
	    if (found_percent) {
		found_M30 = true; /* Found M30 after % = good */
	    }
	}

	/* Check for % on its own line at end of header */
	pos = line.find('%');
	if (pos != std::string::npos) {
	    if ((line[pos + 1] ==  '\r') || (line[pos + 1] ==  '\n')) {
		found_percent = true;
	    }
	}

	/* Check for T<number> */
	pos = line.find('T');
	if (pos != std::string::npos) {
	    if (!found_T && (found_X || found_Y)) {
		found_T = false;  /* Found first T after X or Y */
	    } else {
		if (isdigit(static_cast<int>(line[pos + 1]))) { /* verify next char is digit */
		    found_T = true;
		}
	    }
	}

	/* look for X<number> or Y<number> */
	pos = line.find('X');
	if (pos != std::string::npos) {
	    ascii = static_cast<int>(line[pos + 1]); /* grab char after X */
	    if ((ascii >= zero) && (ascii <= nine)) {
		found_X = true;
	    }
	}
	pos = line.find('Y');
	if (pos != std::string::npos) {
	    ascii = static_cast<int>(line[pos + 1]); /* grab char after Y */
	    if ((ascii >= zero) && (ascii <= nine)) {
		found_Y = true;
	    }
	}
    } /* while (read_sniff_line(fd, line)) */

    fd->rewind();
    *returnFoundBinary = found_binary;
    
    /* Now form logical expression determining if this is a drill file */
    if ( ((found_X || found_Y) && found_T) &&
	 (found_M48 || (found_percent && found_M30)) ) {
	return true;
    } else if (found_M48 && found_percent && found_M30) {
	/* Pathological case of drill file with valid header
	   and EOF but no drill XY locations. */
	return true;
    } else {
	return false;
    }
} /* drill_file_p */


/* -------------------------------------------------------------- */
/* Parse tool definition. This can get a bit tricky since it can
   appear in the header and/or data section.
   Returns tool number on success, -1 on error */
static int
drill_parse_T_code(gerb_file_t *fd, drill_state_t *state,
			gerbv_image_t *image, unsigned int file_line,
			const ToolTable *toolTable)
{
    int tool_num;
    bool done = false;
    int temp;
    double size;
    gerbv_drill_stats_t *stats = &image->drill_stats;
    gerbv_aperture_t *apert;
    std::string tmps;
    std::string string;

    DPRINTF("---> entering {}()...", __FUNCTION__);

    /* Sneak a peek at what's hiding after the 'T'. Ugly fix for
       broken headers from Orcad, which is crap */
    temp = fd->get();
    DPRINTF("  Found a char '{}' (0x{:02x}) after the T",
	    gerbv_escape_char(temp), temp);
    
    /* might be a tool tool change stop switch on/off*/
    if((temp == 'C') && ((fd->pos() + 2) < fd->datalen())){
    	if(fd->get() == 'S'){
    	    if (fd->get() == 'T' ){
    	  	fd->back(4);
    	  	tmps = get_line(fd);
    	  	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_NOTE, -1,
			_("Tool change stop switch found \"%s\" "
			    "at line %u in file \"%s\""),
			tmps.c_str(), file_line, fd->name().c_str());

	  	return -1;
	    }
	    fd->unget();
	}
	fd->unget();
    }

    if( !(isdigit(temp) != 0 || temp == '+' || temp =='-') ) {
	if(temp != EOF) {
	    gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		   _("OrCAD bug: Junk text found in place of tool definition"));
	    tmps = get_line(fd);
	    gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_WARNING, -1,
		    _("Junk text \"%s\" "
			"at line %u in file \"%s\""),
		    tmps.c_str(), file_line, fd->name().c_str());
	    gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_WARNING, -1,
				  _("Ignoring junk text"));
	}
	return -1;
    }
    fd->unget();

    tool_num = static_cast<int>(fd->read_int(nullptr));
    DPRINTF("  Handling tool T{} at line {}", tool_num, file_line);

    if (tool_num == 0) {
	/* T0 is nominally an unload-tool command, but some CAD tools
	   (e.g. ekf2) define T0 with a C diameter parameter in the
	   header.  Consume any trailing parameters so they don't get
	   mis-parsed as unknown header codes, then return. */
	temp = fd->get();
	while (temp != EOF && temp != '\n' && temp != '\r') {
	    if (temp == 'C') {
		read_double(fd, state->header_number_format,
			    GERBV_OMIT_ZEROS_TRAILING, state->decimals);
	    } else if (temp == 'F' || temp == 'S') {
		fd->read_int(nullptr);
	    } else {
		fd->unget();
		break;
	    }
	    temp = fd->get();
	}
	if (temp == '\n' || temp == '\r')
	    fd->unget();
	return tool_num;
    }

    if (tool_num < TOOL_MIN || tool_num >= TOOL_MAX) {
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("Out of bounds drill number %d "
		    "at line %u in file \"%s\""),
		tool_num, file_line, fd->name().c_str());
	return -1;
    }

    /* Set the current tool to the correct one */
    state->current_tool = tool_num;
    apert = image->aperture[tool_num].get();

    /* Check for a size definition */
    temp = fd->get();

    /* This bit of code looks for a tool definition by scanning for strings
     * of form TxxC, TxxF, TxxS.  */
    while (!done) {
	switch(static_cast<char>(temp)) {
	case 'C':
	    size = read_double(fd, state->header_number_format, GERBV_OMIT_ZEROS_TRAILING, state->decimals);
	    DPRINTF("  Read a size of {:.6g}", size);

	    if (state->unit == GERBV_UNIT_MM) {
		size /= 25.4;
	    } else if(size >= 4.0) {
		/* If the drill size is >= 4 inches, assume that this
		   must be wrong and that the units are mils.
		   The limit being 4 inches is because the smallest drill
		   I've ever seen used is 0,3mm(about 12mil). Half of that
		   seemed a bit too small a margin, so a third it is */

		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
			_("Read a drill of diameter %g inches "
			    "at line %u in file \"%s\""),
			    size, file_line, fd->name().c_str());
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_WARNING, -1,
			_("Assuming units are mils"));
		size /= 1000.0;
	    }

	    if (size <= 0. || size >= 10000.) {
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
			_("Unreasonable drill size %g found for drill %d "
			    "at line %u in file \"%s\""),
			    size, tool_num, file_line, fd->name().c_str());
	    } else {
		if (apert != nullptr) {
		    /* allow a redefine of a tool only if the new definition is exactly the same.
		     * This avoid lots of spurious complaints with the output of some cad
		     * tools while keeping complaints if there is a true problem
		     */
		    if (apert->parameter[0] != size
		    ||  apert->type != GERBV_APTYPE_CIRCLE
		    ||  apert->nuf_parameters != 1
		    ||  apert->unit != GERBV_UNIT_INCH) {

			gerbv_stats_printf(stats->error_list,
				GERBV_MESSAGE_ERROR, -1,
				_("Found redefinition of drill %d "
				"at line %u in file \"%s\""),
				tool_num, file_line, fd->name().c_str());
		    }
		} else {
		    image->aperture[tool_num] = std::make_unique<gerbv_aperture_t>(); apert = image->aperture[tool_num].get();

		    /* There's really no way of knowing what unit the tools
		       are defined in without sneaking a peek in the rest of
		       the file first. That's done in drill_guess_format() */
		    apert->parameter.resize(gerbv_aperture_parameter_min_slots(GERBV_APTYPE_CIRCLE));
		    apert->parameter[0] = size;
		    apert->type = GERBV_APTYPE_CIRCLE;
		    apert->nuf_parameters = 1;
		    apert->unit = GERBV_UNIT_INCH;
		}
	    }
	    
	    /* Add the tool whose definition we just found into the list
	     * of tools for this layer used to generate statistics. */
	    stats = &image->drill_stats;
	    string = state->unit == GERBV_UNIT_MM ? _("mm") : _("inch");
	    drill_stats_add_to_drill_list(stats->drill_list, 
					  tool_num, 
					  state->unit == GERBV_UNIT_MM ? size*25.4 : size, 
					  string.c_str());
	    break;

	case 'F':
	case 'S' :
	    /* Silently ignored. They're not important. */
	    fd->read_int(nullptr);
	    break;

	default:
	    /* Stop when finding anything but what's expected
	       (and put it back) */
	    fd->unget();
	    done = true;
	    break;
	}  /* switch((char)temp) */

	temp = fd->get();
	if (EOF == temp) {
	    gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Unexpected EOF encountered in header of "
			"drill file \"%s\""), fd->name().c_str());
	}
    }   /* while(!done) */  /* Done looking at tool definitions */

    /* Catch the tools that aren't defined.
       This isn't strictly a good thing, but at least something is shown */
    if (apert == nullptr) {
        double dia;

	image->aperture[tool_num] = std::make_unique<gerbv_aperture_t>(); apert = image->aperture[tool_num].get();

        /* See if the tool table (when one is available) defines this tool;
           a missing or unloaded table yields 0, like the old global reader */
        dia = (toolTable != nullptr) ? toolTable->get_diameter(tool_num) : 0;
        if (dia <= 0) {
            /*
             * There is no tool. So go out and make some.
             * This size calculation is, of course, totally bogus.
             */
            dia = static_cast<double>(16 + 8 * tool_num) / 1000;
            /*
             * Oooh, this is sooo ugly. But some CAD systems seem to always
             * use T00 at the end of the file while others that don't have
             * tool definitions inside the file never seem to use T00 at all.
             */
            if (tool_num != 0) {
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
			_("Tool %02d used without being defined "
			    "at line %u in file \"%s\""),
			tool_num, file_line, fd->name().c_str());
		gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_WARNING, -1,
			_("Setting a default size of %g\""), dia);
            }
	}

	apert->type = GERBV_APTYPE_CIRCLE;
	apert->nuf_parameters = 1;
	apert->parameter.resize(gerbv_aperture_parameter_min_slots(GERBV_APTYPE_CIRCLE));
	apert->parameter[0] = dia;

	/* Add the tool whose definition we just found into the list
	 * of tools for this layer used to generate statistics. */
	if (tool_num != 0) {  /* Only add non-zero tool nums.  
			       * Zero = unload command. */
	    stats = &image->drill_stats;
	    string = state->unit == GERBV_UNIT_MM ? _("mm") : _("inch");
	    drill_stats_add_to_drill_list(stats->drill_list, 
					  tool_num, 
					  state->unit == GERBV_UNIT_MM ? dia*25.4 : dia,
					  string.c_str());
	}
    } /* if(image->aperture[tool_num] == nullptr) */	
    
    DPRINTF("<----  ...leaving {}", __FUNCTION__);

    return tool_num;
} /* drill_parse_T_code() */


/* -------------------------------------------------------------- */
static drill_m_code_t
drill_parse_M_code(gerb_file_t *fd, drill_state_t *state,
	gerbv_image_t *image, unsigned int file_line)
{
    gerbv_drill_stats_t *stats = &image->drill_stats;
    drill_m_code_t m_code;
    char op[3];

    DPRINTF("---> entering {} ...", __FUNCTION__);

    op[0] = fd->get();
    op[1] = fd->get();
    op[2] = '\0';

    if (op[0] == EOF
    ||  op[1] == EOF) {
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("Unexpected EOF found while parsing M-code in file \"%s\""),
		fd->name().c_str());

	return DRILL_M_UNKNOWN;
    }

    DPRINTF("  Compare M-code \"{}\" at line {}", op, file_line);

    switch (m_code = static_cast<drill_m_code_t>(atoi(op))) {
    case DRILL_M_END:
	/* atoi() return 0 in case of error, recheck string */
	if (std::string_view(op, 2) != "00") {
	    m_code = DRILL_M_UNKNOWN;
	    fd->unget();
	    fd->unget();
	    break;
	}
	stats->M00++;
	break;
    case DRILL_M_PATTERNEND:
	stats->M01++;
	break;
    case DRILL_M_REPEATPATTERNOFFSET:
	stats->M02++;
	break;
    case DRILL_M_ZAXISROUTEPOSITIONDEPTHCTRL: break;  /* M14 - Z-axis route position with depth control */
    case DRILL_M_ZAXISROUTEPOSITION: break;  /* M15 - Z-axis route position (tool down) */
    case DRILL_M_RETRACTCLAMPING: break;  /* M16 - Retract with clamping */
    case DRILL_M_RETRACTNOCLAMPING: break;  /* M17 - Retract without clamping */
    case DRILL_M_TOOLTIPCHECK:
	stats->M18++;
	break;
    case DRILL_M_PATTERN:
	stats->M25++;
	break;
    case DRILL_M_ENDREWIND:
	stats->M30++;
	break;
    case DRILL_M_MESSAGELONG:
	stats->M45++;
	break;
    case DRILL_M_MESSAGE:
	stats->M47++;
	break;
    case DRILL_M_HEADER:
	stats->M48++;
	break;
    case DRILL_M_SWAPAXIS:
	stats->M70++;
	break;
    case DRILL_M_METRIC:
	stats->M71++;
	eat_line(fd);
	break;
    case DRILL_M_IMPERIAL:
	stats->M72++;
	eat_line(fd);
	break;
    case DRILL_M_MIRRORX:
	stats->M80++;
	break;
    case DRILL_M_MIRRORY:
	stats->M90++;
	break;
    case DRILL_M_HEADEREND:
	stats->M95++;
	break;
    case DRILL_M_CANNEDTEXTX:
	stats->M97++;
	break;
    case DRILL_M_CANNEDTEXTY:
	stats->M98++;
	break;

    case DRILL_M_STOPOPTIONAL:
    case DRILL_M_SANDREND: case DRILL_M_STOPINSPECTION:
    case DRILL_M_VISANDRPATTERN: case DRILL_M_VISANDRPATTERNREWIND: case DRILL_M_VISANDRPATTERNOFFSETCOUNTERCTRL:
    case DRILL_M_REFSCALING: case DRILL_M_REFSCALINGEND: case DRILL_M_PECKDRILLING: case DRILL_M_PECKDRILLINGEND:
	stats->M_machine_only++;
	break;

    default:
    case DRILL_M_UNKNOWN:
	break;
    }


    DPRINTF("<----  ...leaving {}", __FUNCTION__);

    return m_code;
} /* drill_parse_M_code() */

/* -------------------------------------------------------------- */
static int
drill_parse_header_is_metric(gerb_file_t *fd, drill_state_t *state,
			gerbv_image_t *image, unsigned int file_line)
{
    gerbv_drill_stats_t *stats = &image->drill_stats;
    char c, op[3];

    DPRINTF("    {}: entering", __FUNCTION__);

    /* METRIC is not an actual M code but a command that is only
     * acceptable within the header.
     *
     * The syntax is
     * METRIC[,{TZ|LZ}][,{000.000|000.00|0000.00}]
     */

    if (DRILL_HEADER != state->curr_section) {
	return 0;
    }

    switch (file_check_str(fd, "METRIC")) {
    case -1:
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("Unexpected EOF found while parsing \"%s\" string "
		    "in file \"%s\""), "METRIC", fd->name().c_str());
	return 0;

    case 0:
	return 0;
    }

    for (;;) {
	bool found_junk = false;

	if (',' != fd->get()) {
	    fd->unget();
	    eat_line(fd);
	    break;
	}

	/* Is it TZ, LZ, or zerofmt? */
	switch (c = fd->get()) {
	case 'T':
	case 'L':
	    if ('Z' != fd->get()) {
		found_junk = true;
		break;
	    }

	    if (c == 'L') {
		DPRINTF("    {}: Detected a file that probably has "
			"trailing zero suppression", __FUNCTION__);
		image->format->omit_zeros = GERBV_OMIT_ZEROS_TRAILING;
	    } else {
		DPRINTF("    {}: Detected a file that probably has "
			"leading zero suppression", __FUNCTION__);
		image->format->omit_zeros = GERBV_OMIT_ZEROS_LEADING;
	    }

	    if (!state->autod && state->number_format == FMT_USER
	    &&  state->digits_before > 0 && c == 'L') {
		/* FILE_FORMAT=N:M was seen; for trailing suppression,
		 * decimals must be N (digits before decimal point). */
		state->decimals = state->digits_before;
	    }

	    /* Tool definitions always use standard metric format
	     * (1 um resolution), regardless of FILE_FORMAT= settings. */
	    state->header_number_format = FMT_000_000;

	    if (state->autod && state->number_format != FMT_USER) {
		/* Default metric number format is 6-digit, 1 um
		 * resolution.  If the number_format is already
		 * FMT_USER, that means that we have set the number
		 * format in another way, maybe with one of the altium
		 * FILE_FORMAT= style comments, so don't do this
		 * default. */
		state->number_format = FMT_000_000;
		state->decimals = 3;
	    }

	    if (',' == fd->get()) {
		/* Another option follows */
		continue;
	    }

	    fd->unget();
	    break;

	case '0':
	    if ('0' != fd->get()
	    ||  '0' != fd->get()) {
		found_junk = true;
		break;
	    }

	    /* We just parsed three 0s, the remainder options
	       so far are: .000 | .00 | 0.00 */
	    op[0] = fd->get();
	    op[1] = fd->get();
	    op[2] = '\0';
	    if (EOF == op[0]
	    ||  EOF == op[1]) {
		found_junk = true;
		break;
	    }

	    if (std::string_view(op) == "0.") {
		/* expecting FMT_0000_00,
		   two trailing 0s must follow */
		if ('0' != fd->get()
		||  '0' != fd->get()) {
		    found_junk = true;
		    break;
		}

		eat_line(fd);

		if (state->autod) {
		    state->number_format = FMT_0000_00;
		    state->decimals = 2;
		}
		break;
	    }

	    if (std::string_view(op) != ".0") {
		found_junk = true;
		break;
	    }

	    /* Must be either FMT_000_000 or FMT_000_00, depending
	     * on whether one or two 0s are following */
	    if ('0' != fd->get()) {
		found_junk = true;
		break;
	    }

	    /* Either FMT_000_000 or FMT_000_00.
	     * No longer rewind to beginning, as either option
	     * results in an accepted value. */
	    {
		int last_char = fd->get();
		if (last_char == '0') {
		    if (state->autod) {
			state->number_format = FMT_000_000;
			state->decimals = 3;
		    }
		} else {
		    if (last_char != EOF) {
			fd->unget();
		    }
		    if (state->autod) {
			state->number_format = FMT_000_00;
			state->decimals = 2;
		    }
		}
	    }

	    eat_line(fd);
	    break;

	default:
	    found_junk = true;
	    break;
	}

	if (found_junk) {
	    fd->unget();
	    eat_line(fd);

	    gerbv_stats_printf(stats->error_list,
		    GERBV_MESSAGE_WARNING, -1,
		    _("Found junk after METRIC command "
			"at line %u in file \"%s\""),
		    file_line, fd->name().c_str());
	}

	break;
    }

    if (state->autod) {
        state->unit = GERBV_UNIT_MM;
    }

    return 1;
} /* drill_parse_header_is_metric() */

/* -------------------------------------------------------------- */
/* Look for a comment like FILE_FORMAT=4:4 and interpret it as if the
 * format will be 4 digits before the decimal point and 4 after.
 * Return non-zero if we find a FILE_FORMAT header, otherwise return
 * 0. */
static int
drill_parse_header_is_metric_comment(gerb_file_t *fd, drill_state_t *state,
                                     gerbv_image_t *image, unsigned int file_line) {
  gerbv_drill_stats_t *stats = &image->drill_stats;

  DPRINTF("    {}: entering", __FUNCTION__);
  /* The leading semicolon is already gone. */
  if (DRILL_HEADER != state->curr_section) {
    return 0;
  }

  switch (file_check_str(fd, "FILE_FORMAT")) {
    case -1:
      gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
                         _("Unexpected EOF found while parsing \"%s\" string "
                           "in file \"%s\" on line %u"),
                         "FILE_FORMAT", fd->name().c_str(), file_line);
      return 0;
    case 0:
      return 0;
  }

  eat_whitespace(fd);
  if (file_check_str(fd, "=") != 1) {
    gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
                       _("Expected '=' while parsing \"%s\" string "
                         "in file \"%s\" on line %u"),
                       "FILE_FORMAT", fd->name().c_str(), file_line);
    return 0;
  }
  eat_whitespace(fd);
  std::size_t len = 0;
  int digits_before = fd->read_int(&len);
  if (len < 1) {
    /* We've failed to read a number. */
    gerbv_stats_printf(
        stats->error_list, GERBV_MESSAGE_ERROR, -1,
        _("Expected integer after '=' while parsing \"%s\" string "
          "in file \"%s\" on line %u"),
        "FILE_FORMAT", fd->name().c_str(), file_line);
    return 0;
  }
  eat_whitespace(fd);
  if (file_check_str(fd, ":") != 1) {
    gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
                       _("Expected ':' while parsing \"%s\" string "
                         "in file \"%s\" on line %u"),
                       "FILE_FORMAT", fd->name().c_str(), file_line);
    return 0;
  }
  eat_whitespace(fd);
  len = 0;
  int digits_after = fd->read_int(&len);
  if (len < 1) {
    gerbv_stats_printf(
        stats->error_list, GERBV_MESSAGE_ERROR, -1,
        _("Expected integer after ':' while parsing \"%s\" string "
          "in file \"%s\" on line %u"),
        "FILE_FORMAT", fd->name().c_str(), file_line);
    /* We've failed to read a number. */
    return 0;
  }
  state->number_format = FMT_USER;
  /* header_number_format is intentionally NOT set here — tool definitions
   * use standard formats (FMT_00_0000 for inch, FMT_000_000 for metric),
   * never FMT_USER.  See issue #214. */
  state->decimals = digits_after;
  state->digits_before = digits_before;
  state->autod = 0;
  return 1;
} /* drill_parse_header_is_metric_comment() */

/* -------------------------------------------------------------- */
static int
drill_parse_header_is_inch(gerb_file_t *fd, drill_state_t *state,
			gerbv_image_t *image, unsigned int file_line)
{
    gerbv_drill_stats_t *stats = &image->drill_stats;
    char c;

    DPRINTF("    {}: entering", __FUNCTION__);

    if (DRILL_HEADER != state->curr_section) {
	return 0;
    }

    switch (file_check_str(fd, "INCH")) {
    case -1:
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("Unexpected EOF found while parsing \"%s\" string "
		    "in file \"%s\""), "INCH", fd->name().c_str());
	return 0;

    case 0:
	return 0;
    }

    /* Look for TZ/LZ */
    if (',' != fd->get()) {
	/* Unget the char in case we just advanced past a new line char */
	fd->unget();
    } else {
	c = fd->get();
	if (c != EOF && 'Z' == fd->get()) {
	    switch (c) {
	    case 'L':
		image->format->omit_zeros = GERBV_OMIT_ZEROS_TRAILING;
		state->header_number_format = FMT_00_0000;
		if (state->autod) {
		    state->number_format = FMT_00_0000;
		    state->decimals = 4;
		} else if (state->number_format == FMT_USER
			&& state->digits_before > 0) {
		    /* FILE_FORMAT=N:M was seen; for trailing suppression,
		     * decimals must be N (digits before decimal point). */
		    state->decimals = state->digits_before;
		}
		break;

	    case 'T':
		image->format->omit_zeros = GERBV_OMIT_ZEROS_LEADING;
		state->header_number_format = FMT_00_0000;
		if (state->autod) {
		    state->number_format = FMT_00_0000;
		    state->decimals = 4;
		}
		/* For TZ (leading suppression), decimals stays as M (digits
		 * after decimal, already set by FILE_FORMAT parser). */
		break;

	    default:
		gerbv_stats_printf(stats->error_list,
			GERBV_MESSAGE_WARNING, -1,
			_("Found junk '%s' after "
			    "INCH command "
			    "at line %u in file \"%s\""),
			gerbv_escape_char(c),
			file_line, fd->name().c_str());
		break;
	    }
	} else {
	    gerbv_stats_printf(stats->error_list,
		    GERBV_MESSAGE_WARNING, -1,
		    _("Found junk '%s' after INCH command "
			"at line %u in file \"%s\""),
		    gerbv_escape_char(c),
		    file_line, fd->name().c_str());
	}
    }

    if (state->autod) {
        state->unit = GERBV_UNIT_INCH;
    }

    return 1;
} /* drill_parse_header_is_inch() */

/* -------------------------------------------------------------- */
/* Check "ICI" incremental input of coordinates */
static int
drill_parse_header_is_ici(gerb_file_t *fd, drill_state_t *state,
			gerbv_image_t *image, unsigned int file_line)
{
    gerbv_drill_stats_t *stats = &image->drill_stats;

    switch (file_check_str(fd, "ICI,ON")) {
    case -1:
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("Unexpected EOF found while parsing \"%s\" string "
		    "in file \"%s\""), "ICI,ON", fd->name().c_str());
	return 0;

    case 1:
	state->coordinate_mode = DRILL_MODE_INCREMENTAL;
	return 1;
    }

    switch (file_check_str(fd, "ICI,OFF")) {
    case -1:
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("Unexpected EOF found while parsing \"%s\" string "
		    "in file \"%s\""), "ICI,OFF", fd->name().c_str());
	return 0;

    case 1:
	state->coordinate_mode = DRILL_MODE_ABSOLUTE;
	return 1;
    }

    return 0;
} /* drill_parse_header_is_ici() */

/* -------------------------------------------------------------- */
static drill_g_code_t
drill_parse_G_code(gerb_file_t *fd, gerbv_image_t *image, unsigned int file_line)
{
    char op[3];
    drill_g_code_t g_code;
    gerbv_drill_stats_t *stats = &image->drill_stats;
    
    DPRINTF("---> entering {}()...", __FUNCTION__);

    op[0] = fd->get();
    op[1] = fd->get();
    op[2] = '\0';

    if (op[0] == EOF
    ||  op[1] == EOF) {
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("Unexpected EOF found while parsing G-code in file \"%s\""),
		fd->name().c_str());
	return DRILL_G_UNKNOWN;
    }

    DPRINTF("  Compare G-code \"{}\" at line {}", op, file_line);

    switch (g_code = static_cast<drill_g_code_t>(atoi(op))) {
    case DRILL_G_ROUT:
	/* atoi() return 0 in case of error, recheck string */
	if (std::string_view(op, 2) != "00") {
	    g_code = DRILL_G_UNKNOWN;
	    fd->unget();
	    fd->unget();
	    break;
	}
	stats->G00++;
	break;
    case DRILL_G_LINEARMOVE:
	stats->G01++;
	break;
    case DRILL_G_CWMOVE:
	stats->G02++;
	break;
    case DRILL_G_CCWMOVE:
	stats->G03++;
	break;
    case DRILL_G_DRILL:
	stats->G05++;
	break;
    case DRILL_G_ROUTCIRCLE:
	stats->G32++;
	break;
    case DRILL_G_ROUTCIRCLECCW:
	stats->G33++;
	break;
    case DRILL_G_SLOT:
	stats->G85++;
	break;
    case DRILL_G_ROUTSLOT:
	stats->G87++;
	break;
    case DRILL_G_ABSOLUTE:
	stats->G90++;
	break;
    case DRILL_G_INCREMENTAL:
	stats->G91++;
	break;
    case DRILL_G_ZEROSET:
	stats->G93++;
	break;

    case DRILL_G_OVERRIDETOOLSPEED:
    case DRILL_G_VISTOOL: case DRILL_G_VISSINGLEPOINTOFFSET: case DRILL_G_VISMULTIPOINTTRANS: case DRILL_G_VISCANCEL: case DRILL_G_VISCORRHOLEDRILL: case DRILL_G_VISAUTOCALIBRATION:
    case DRILL_G_CUTTERCOMPOFF: case DRILL_G_CUTTERCOMPLEFT: case DRILL_G_CUTTERCOMPRIGHT:
    case DRILL_G_VISSINGLEPOINTOFFSETREL: case DRILL_G_VISMULTIPOINTTRANSREL: case DRILL_G_VISCANCELREL: case DRILL_G_VISCORRHOLEDRILLREL:
    case DRILL_G_PACKDIP2: case DRILL_G_PACKDIP: case DRILL_G_PACK8PINL: case DRILL_G_CIRLE:
	stats->G_machine_only++;
	break;

    case DRILL_G_UNKNOWN:
    default:
	stats->G_unknown++;
	break;
    }

    DPRINTF("<----  ...leaving {}", __FUNCTION__);

    return g_code;
} /* drill_parse_G_code() */


/* -------------------------------------------------------------- */
/* Parse on drill file coordinate.
   Returns nothing, but modifies state */
static void
drill_parse_coordinate(gerb_file_t *fd, char firstchar,
		       gerbv_image_t *image, drill_state_t *state,
		       unsigned int file_line)
{
    gerbv_drill_stats_t *stats = &image->drill_stats;

    double x = 0;
    bool found_x = false;
    double y = 0;
    bool found_y = false;
    double i_val = 0;
    bool found_i = false;
    double j_val = 0;
    bool found_j = false;


    while (true) {
      if (firstchar == 'X') {
        x = read_double(fd, state->number_format, image->format->omit_zeros, state->decimals);
        found_x = true;
      } else if (firstchar == 'Y') {
        y = read_double(fd, state->number_format, image->format->omit_zeros, state->decimals);
        found_y = true;
      } else if (firstchar == 'I') {
        i_val = read_double(fd, state->number_format, image->format->omit_zeros, state->decimals);
        found_i = true;
      } else if (firstchar == 'J') {
        j_val = read_double(fd, state->number_format, image->format->omit_zeros, state->decimals);
        found_j = true;
      } else if (firstchar == 'A') {
        state->arc_radius = read_double(fd, state->number_format,
                                        image->format->omit_zeros, state->decimals);
        state->found_arc_radius = true;
      } else {
        fd->unget();
        break;
      }
      eat_whitespace(fd);
      firstchar = fd->get();
    }
    /* Apply axis transforms (M70/M80/M90) to raw parsed values */
    if (state->swap_axis) {
      double tmp = x;  x = y;  y = tmp;
      bool ftmp = found_x;  found_x = found_y;  found_y = ftmp;
    }
    if (state->mirror_x && found_x)
      x = -x;
    if (state->mirror_y && found_y)
      y = -y;

    if(state->coordinate_mode == DRILL_MODE_ABSOLUTE) {
      if (found_x) {
        state->curr_x = x;
      }
      if (found_y) {
        state->curr_y = y;
      }
    } else if(state->coordinate_mode == DRILL_MODE_INCREMENTAL) {
      if (found_x) {
        state->curr_x += x;
      }
      if (found_y) {
        state->curr_y += y;
      }
    } else {
      gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
                         _("Coordinate mode is not absolute and not incremental "
                           "at line %u in file \"%s\""),
                         file_line, fd->name().c_str());
    }

    /* Store arc center offsets for G02/G03 */
    if (found_i)
      state->delta_cp_x = i_val;
    if (found_j)
      state->delta_cp_y = j_val;
} /* drill_parse_coordinate */


/* Allocates and returns a new drill_state structure
   Returns state pointer on success, NULL on ERROR */
static drill_state_t *
new_state(void)
{
    drill_state_t *state = new drill_state_t();
    if (state != nullptr) {
	/* Init structure */
	state->curr_section = DRILL_NONE;
	state->coordinate_mode = DRILL_MODE_ABSOLUTE;
	state->origin_x = 0.0;
	state->origin_y = 0.0;
	state->unit = GERBV_UNIT_UNSPECIFIED;
	state->backup_number_format = FMT_000_000; /* only used for METRIC */
	state->header_number_format = state->number_format = FMT_00_0000; /* i. e. INCH */
	state->autod = 1;
	state->decimals = 4;
	state->route_mode = DRILL_G_DRILL;
	state->tool_down = false;
    }

    return state;
} /* new_state */


/* -------------------------------------------------------------- */
/* Reads one double from fd and returns it.
   If a decimal point is found, fmt is not used. */
static double
read_double(gerb_file_t *fd, number_fmt_t fmt, gerbv_omit_zeros_t omit_zeros, int decimals)
{
    int read;
    char temp[DRILL_READ_DOUBLE_SIZE];
    unsigned int i = 0;
    double result;
    bool decimal_point = false;
    bool sign_prepend = false;

    memset(temp, 0, sizeof(temp));

    read = fd->get();
    while(read != EOF && i < (DRILL_READ_DOUBLE_SIZE -1) &&
	  (isdigit(read) || read == '.' || read == ',' || read == '+' || read == '-')) {
      if(read == ',' || read == '.') decimal_point = true;
      
      /*
       * FIXME -- if we are going to do this, don't we need a
       * locale-independent strtod()?  I think pcb has one.
       */
      if(read == ',') {
	    read = '.'; /* adjust for strtod() */
      }

	if(read == '-' || read == '+') {
	    sign_prepend = true;
	}

      temp[i++] = static_cast<char>(read);
      read = fd->get();
    }

    temp[i] = 0;
    fd->unget();

    if (decimal_point) {
	result = strtod(temp, nullptr);
    } else {
	unsigned int wantdigits;
	double scale;
	char tmp2[DRILL_READ_DOUBLE_SIZE];

	memset(tmp2, 0, sizeof(tmp2));

	/* Nothing to take care for when leading zeros are
	   omitted. */
	if (omit_zeros == GERBV_OMIT_ZEROS_TRAILING) {
	    switch (fmt) {
	    case FMT_00_0000:
	      wantdigits = 2;
	      break;

	    case FMT_000_000:
	      wantdigits = 3;
	      break;

	    case FMT_0000_00:
		wantdigits = 4;
		break;

	    case FMT_000_00:
		wantdigits = 3;
		break;

	    case FMT_USER:
		wantdigits = decimals;
		break;

	    default:
	      /* cannot happen, just plugs a compiler warning */
	      const int fmt_num = static_cast<int>(fmt);
	      std::println(std::cerr, "{}", std::vformat(
		      _("{}():  omit_zeros == GERBV_OMIT_ZEROS_TRAILING but fmt = {}.\n"
		      "This should never have happened"),
		      std::make_format_args(__FUNCTION__, fmt_num)));
	      return 0;
	    }
	    
	    /* need to add an extra char for '+' or '-' */
	    if (sign_prepend) {
	      wantdigits++;
	    }


	    /* 
	     * we need at least wantdigits + one for the decimal place
	     * + one for the terminating null character
	     */
	    if (wantdigits > sizeof(tmp2) - 2) {
	      std::println(std::cerr, "{}", std::vformat(
		      _("{}():  wantdigits = {} which exceeds the maximum allowed size"),
		      std::make_format_args(__FUNCTION__, wantdigits)));
	      return 0;
	    }

	    /*
	     * After we have read the correct number of digits
	     * preceeding the decimal point, insert a decimal point
	     * and append the rest of the digits.
	     */
	    size_t const temp_len = strlen(temp);

	    /* The rebuild below writes max(wantdigits, temp_len)
	       characters plus the inserted decimal point, so a token
	       longer than the buffer minus the decimal point and the
	       terminating NUL would fill tmp2 completely and leave it
	       unterminated. */
	    if (temp_len > sizeof(tmp2) - 2) {
	      std::println(std::cerr, "{}", std::vformat(
		      _("{}():  token length = {} which exceeds the maximum allowed size"),
		      std::make_format_args(__FUNCTION__, temp_len)));
	      return 0;
	    }

	    DPRINTF("{}():  wantdigits = {}, strlen(\"{}\") = {}",
		    __FUNCTION__, wantdigits, temp, static_cast<long>(temp_len));
	    for (i = 0 ; i < wantdigits && i < temp_len ; i++) {
	      tmp2[i] = temp[i];
	    }
	    for ( ; i < wantdigits ; i++) {
	      tmp2[i] = '0';
	    }
	    tmp2[i++] = '.';
	    for ( ; i <= temp_len ; i++) {
	      tmp2[i] = temp[i-1];
	    }
	    DPRINTF("{}():  After dealing with trailing zero suppression, convert \"{}\"", __FUNCTION__, tmp2);
	    scale = 1.0;

	    size_t const tmp2_len = strlen(tmp2);

	    for (i = 0 ; i <= tmp2_len && i < sizeof (temp) ; i++) {
	      temp[i] = tmp2[i];
	    }

	} else {

	  /*
	   * figure out the scale factor when we are not suppressing
	   * trailing zeros.
	   */
	  switch (fmt) {
	  case FMT_00_0000:
	    scale = 1E-4;
	    break;
	    
	  case FMT_000_000:
	    scale = 1E-3;
	    break;
	    
	  case FMT_000_00:
	  case FMT_0000_00:
	    scale = 1E-2;
	    break;
	    
	  case FMT_USER:
	    scale = pow (10.0, -1.0*decimals);
	    break;
	    
	  default:
	    /* cannot happen, just plugs a compiler warning */
	    const int fmt_num = static_cast<int>(fmt);
	    std::println(std::cerr, "{}", std::vformat(
		    _("{}(): Unhandled fmt ` {}"),
		    std::make_format_args(__FUNCTION__, fmt_num)));
	    return 0;
	  }
	}

	result = strtod(temp, nullptr) * scale;
    }

    if (!isfinite(result)) {
	result = 0.0;
    }

    DPRINTF("    {}()={:.6f}: fmt={}, omit_zeros={}, decimals={} ",
		    __FUNCTION__, result, static_cast<int>(fmt), static_cast<int>(omit_zeros), decimals);

    return result;
} /* read_double */

/* -------------------------------------------------------------- */
/* Eats all characters up to and including
   the first one of CR or LF */
static void
eat_line(gerb_file_t *fd)
{
    int read;

    do {
	read = fd->get();
    } while (read != '\n' && read != '\r' && read != EOF);

    /* Restore new line character for processing */
    if (read != EOF) {
	fd->unget();
    }
} /* eat_line */

/* -------------------------------------------------------------- */
/* Eats all tabs and spaces. */
static void
eat_whitespace(gerb_file_t *fd)
{
    int read;

    do {
	read = fd->get();
    } while ((read == ' ' || read == '\t') && read != EOF);

    /* Restore the non-whitespace character for processing */
    if (read != EOF) {
	fd->unget();
    }
} /* eat_whitespace */

/* -------------------------------------------------------------- */
static std::string
get_line(gerb_file_t *fd)
{
	int read;
	std::string tmps;

	read = fd->get();
	while (read != '\n' && read != '\r' && read != EOF) {
		tmps += static_cast<char>(read);
		read = fd->get();
	}

	/* Restore new line character for processing */
	if (read != EOF) {
	    fd->unget();
	}

	return tmps;
} /* get_line */

/* -------------------------------------------------------------- */
/* Look for str in the file fd.  If found, return 1.  If not, return
 * 0.  If EOF is reached while searching, return -1. If the find
 * fails, rewinds the file descriptor.  Otherwise, it doesn't and the
 * string is consumed.
 */
static int
file_check_str(gerb_file_t *fd, const char *str)
{
    char c;

    for (int i = 0; str[i] != '\0'; i++) {

	c = fd->get();

	if (c == EOF) {
	    return -1;
	}

	if (c != str[i]) {
	    do {
		/* Restore checked string */
		fd->unget();
	    } while (i--);

	    return 0;
	}
    }

    return 1;
}

/* -------------------------------------------------------------- */
/** Return drill G-code name by code number. */
const char *drill_g_code_name(drill_g_code_t g_code)
{
    switch (g_code) {
    case DRILL_G_ROUT:
	return N_("rout mode");
    case DRILL_G_LINEARMOVE:
	return N_("linear mode");
    case DRILL_G_CWMOVE:
	return N_("circular CW mode");
    case DRILL_G_CCWMOVE:
	return N_("circular CCW mode");
    case DRILL_G_VARIABLEDWELL:
	return N_("variable dwell");
    case DRILL_G_DRILL:
	return N_("drill mode");
    case DRILL_G_OVERRIDETOOLSPEED:
	return N_("override tool feed or speed");
    case DRILL_G_ROUTCIRCLE:
	return N_("routed CW circle");
    case DRILL_G_ROUTCIRCLECCW:
	return N_("routed CCW circle");
    case DRILL_G_VISTOOL:
	return N_("select vision tool");
    case DRILL_G_VISSINGLEPOINTOFFSET:
	return N_("single point vision offset");
    case DRILL_G_VISMULTIPOINTTRANS:
	return N_("multipoint vision translation");
    case DRILL_G_VISCANCEL:
	return N_("cancel vision translation or offset");
    case DRILL_G_VISCORRHOLEDRILL:
	return N_("vision corrected single hole drilling");
    case DRILL_G_VISAUTOCALIBRATION:
	return N_("vision system autocalibration");
    case DRILL_G_CUTTERCOMPOFF:
	return N_("cutter compensation off");
    case DRILL_G_CUTTERCOMPLEFT:
	return N_("cutter compensation left");
    case DRILL_G_CUTTERCOMPRIGHT:
	return N_("cutter compensation right");
    case DRILL_G_VISSINGLEPOINTOFFSETREL:
	return N_("single point vision relative offset");
    case DRILL_G_VISMULTIPOINTTRANSREL:
	return N_("multipoint vision relative translation");
    case DRILL_G_VISCANCELREL:
	return N_("cancel vision relative translation or offset");
    case DRILL_G_VISCORRHOLEDRILLREL:
	return N_("vision corrected single hole relative drilling");
    case DRILL_G_PACKDIP2:
	return N_("dual in line package");
    case DRILL_G_PACKDIP:
	return N_("dual in line package");
    case DRILL_G_PACK8PINL:
	return N_("eight pin L package");
    case DRILL_G_CIRLE:
	return N_("canned circle");
    case DRILL_G_SLOT:
	return N_("canned slot");
    case DRILL_G_ROUTSLOT:
	return N_("routed step slot");
    case DRILL_G_ABSOLUTE:
	return N_("absolute input mode");
    case DRILL_G_INCREMENTAL:
	return N_("incremental input mode");
    case DRILL_G_ZEROSET:
	return N_("zero set");

    case DRILL_G_UNKNOWN:
    default:
	return N_("unknown G-code");
    }
} /* drill_g_code_name() */

/* -------------------------------------------------------------- */
/** Return drill M-code name by code number. */
const char *drill_m_code_name(drill_m_code_t m_code)
{
    switch (m_code) {
    case DRILL_M_END:
	return N_("end of program");
    case DRILL_M_PATTERNEND:
	return N_("pattern end");
    case DRILL_M_REPEATPATTERNOFFSET:
	return N_("repeat pattern offset");
    case DRILL_M_STOPOPTIONAL:
	return N_("stop optional");
    case DRILL_M_SANDREND:
	return N_("step and repeat end");
    case DRILL_M_STOPINSPECTION:
	return N_("stop for inspection");
    case DRILL_M_ZAXISROUTEPOSITIONDEPTHCTRL:
	return N_("Z-axis rout position with depth control");
    case DRILL_M_ZAXISROUTEPOSITION:
	return N_("Z-axis rout position");
    case DRILL_M_RETRACTCLAMPING:
	return N_("retract with clamping");
    case DRILL_M_RETRACTNOCLAMPING:
	return N_("retract without clamping");
    case DRILL_M_TOOLTIPCHECK:
	return N_("tool tip check");
    case DRILL_M_PATTERN:
	return N_("pattern start");
    case DRILL_M_ENDREWIND:
	return N_("end of program with rewind");
    case DRILL_M_MESSAGELONG:
	return N_("long operator message");
    case DRILL_M_MESSAGE:
	return N_("operator message");
    case DRILL_M_HEADER:
	return N_("header start");
    case DRILL_M_VISANDRPATTERN:
	return N_("vision step and repeat pattern start");
    case DRILL_M_VISANDRPATTERNREWIND:
	return N_("vision step and repeat rewind");
    case DRILL_M_VISANDRPATTERNOFFSETCOUNTERCTRL:
	return N_("vision step and repeat offset counter control");
    case DRILL_M_REFSCALING:
	return N_("reference scaling on");
    case DRILL_M_REFSCALINGEND:
	return N_("reference scaling off");
    case DRILL_M_PECKDRILLING:
	return N_("peck drilling on");
    case DRILL_M_PECKDRILLINGEND:
	return N_("peck drilling off");
    case DRILL_M_SWAPAXIS:
	return N_("swap axes");
    case DRILL_M_METRIC:
	return N_("metric measuring mode");
    case DRILL_M_IMPERIAL:
	return N_("inch measuring mode");
    case DRILL_M_MIRRORX:
	return N_("mirror image X-axis");
    case DRILL_M_MIRRORY:
	return N_("mirror image Y-axis");
    case DRILL_M_HEADEREND:
	return N_("header end");
    case DRILL_M_CANNEDTEXTX:
	return N_("canned text along X-axis");
    case DRILL_M_CANNEDTEXTY:
	return N_("canned text along Y-axis");
    case DRILL_M_USERDEFPATTERN:
	return N_("user defined stored pattern");

    case DRILL_M_UNKNOWN:
    default:
	return N_("unknown M-code");
    }
} /* drill_m_code_name() */
