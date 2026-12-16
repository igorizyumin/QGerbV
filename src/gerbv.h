/*
 * This file is a part of Gerbv.
 *
 *   Copyright (C) 2000-2003 Stefan Petersen (spe@stacken.kth.se)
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

//! \example example1.c
//! \example example2.c
//! \example example3.c
//! \example example4.c
//! \example example5.c

//! \defgroup gerbv Gerbv
//! @{ Gerbv program @}

//! \defgroup libgerbv libgerbv
//! @{ Gerber library @}

/** \file gerbv.h
    \brief The main header file for the libgerbv library
    \ingroup libgerbv
*/

/**
\mainpage Gerbv/libgerbv Index Page

\section intro_sec Introduction

Gerbv is a program which can display, edit, export, and do other manipulation
of file formats used in PCB design (RS274X, Excellon drill, and
pick-and-place). The core library (libgerbv) is available as a separate
library, allowing other software to easily incorporate advanced Gerber
functionality.

This code documentation is mainly intended to help explain the libgerbv API to
developers wishing to use libgerbv in his/her own projects. The easiest way to
learn to use libgerbv is by reading through and compiling the example source
files (click on "Examples" in the navigation tree in the left pane, or look in
the doc/example-code/ directory in CVS).

For help with using the standalone Gerbv software, please refer to the man page
(using the command "man gerbv") or go to the Gerbv homepage for documentation
(https://gerbv.github.io/).

*/

#ifndef __GERBV_H__
#define __GERBV_H__

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <cstdint>
#include <cairo.h>
#include "gerbv_log.h"
#include <numbers>
#include <string>
#include <vector>
#include <deque>
#include <span>
#include <memory>
#include <array>
#include <optional>
#include <variant>
#include <string_view>

/* 1/pi, replacing the old M_1_PI macro; std::numbers::pi covers the
   former M_PI and M_PI_2 macros. */
inline constexpr double kInvPi = 0.31830988618379067154;


inline constexpr int APERTURE_MIN = 10;
inline constexpr int APERTURE_MAX = 9999;

/*
 * Maximum number of aperture parameters is set by the outline aperture macro.
 * There (p. 62) is defined up to 5000 points in outline. So 5000 points with x
 * and y plus outline shape code, exposure, # of vertices, and duplication of
 * start/end point gives
 */
inline constexpr int APERTURE_PARAMETERS_MAX = 10006;
inline constexpr int GERBV_SCALE_MIN = 10;
inline constexpr int GERBV_SCALE_MAX = 40000;

/*
 * Files only have a limited precision in their data, so when interpreting
 * layer rotations or linear size that have been read from a project file, we
 * have to tolerate a certain amount of error.
 */
inline constexpr double GERBV_PRECISION_ANGLE_RAD = 1e-6;
inline constexpr double GERBV_PRECISION_LINEAR_INCH = 1e-6;

/* Functions to convert between unscaled gerber coordinates and other units */
/* XXX NOTE: Currently unscaled units are assumed as inch, this is not
   XXX necessarily true for all files */
inline constexpr double COORD2INS(double c) { return c; }
inline constexpr double COORD2MILS(double c) { return c * 1000.0; }
inline constexpr double COORD2MMS(double c) { return c * 25.4; }

inline constexpr double DEG2RAD(double d) { return d * std::numbers::pi / 180.0; }
inline constexpr double RAD2DEG(double r) { return r * 180.0 * kInvPi; }


/* Log severity policy: the "fatal: " prefix (CRITICAL) is reserved for
   conditions that end the program; everything recoverable - parse errors
   on bad files, skipped operations - logs "error: " via GERB_ERROR.
   GERB_COMPILE_ERROR/GERB_COMPILE_WARNING were renamed to
   GERB_ERROR/GERB_WARNING in 2026-12 (their names suggested build-time
   failures); before that rename the two macros' levels were also
   crossed, so ordinary parse errors printed "fatal:". */
#define GERB_FATAL_ERROR(...)  gerbv_log_write(GERBV_LOG_CRITICAL, __VA_ARGS__)
#define GERB_ERROR(...)  gerbv_log_write(GERBV_LOG_ERROR, __VA_ARGS__)
#define GERB_WARNING(...)  gerbv_log_write(GERBV_LOG_WARNING, __VA_ARGS__)
#define GERB_MESSAGE(...)  gerbv_log_write(GERBV_LOG_MESSAGE, __VA_ARGS__)
#define GERB_NOTE(...)  gerbv_log_write(GERBV_LOG_INFO, __VA_ARGS__)

/*! The aperture macro commands */  
enum gerbv_opcodes_t {GERBV_OPCODE_NOP, /*!< no operation */
	      GERBV_OPCODE_PUSH, /*!< push the instruction onto the stack */
	      GERBV_OPCODE_PPUSH, /*!< push parameter onto stack */ 
	      GERBV_OPCODE_PPOP, /*!< pop parameter from stack */ 
	      GERBV_OPCODE_ADD, /*!< mathmatical add operation */
	      GERBV_OPCODE_SUB, /*!< mathmatical subtract operation */
	      GERBV_OPCODE_MUL, /*!< mathmatical multiply operation */
	      GERBV_OPCODE_DIV, /*!< mathmatical divide operation */
	      GERBV_OPCODE_PRIM /*!< draw macro primative */
};

/*! The different message types used in libgerbv */   
enum gerbv_message_type_t {GERBV_MESSAGE_FATAL, /*!< processing cannot continue */
		GERBV_MESSAGE_ERROR, /*!< something went wrong, but processing can still continue */
		GERBV_MESSAGE_WARNING, /*!< something was encountered that may provide the wrong output */
		GERBV_MESSAGE_NOTE /*!< an irregularity was encountered, but needs no intervention */
};

/*! The different aperture types available.
 *  Please keep these in sync with the aperture names defined in
 *  gerbv_aperture_type_name() in gerbv.c */
enum gerbv_aperture_type_t {
		GERBV_APTYPE_NONE, /*!< no aperture used */
		GERBV_APTYPE_CIRCLE, /*!< a round aperture */
		GERBV_APTYPE_RECTANGLE, /*!< a rectangular aperture */
		GERBV_APTYPE_OVAL, /*!< an ovular (obround) aperture */
		GERBV_APTYPE_POLYGON, /*!< a polygon aperture */
		GERBV_APTYPE_MACRO, /*!< a RS274X macro */
			GERBV_APTYPE_MACRO_CIRCLE, /*!< a RS274X circle macro */
			GERBV_APTYPE_MACRO_OUTLINE, /*!< a RS274X outline macro */
			GERBV_APTYPE_MACRO_POLYGON, /*!< a RS274X polygon macro */
			GERBV_APTYPE_MACRO_MOIRE, /*!< a RS274X moire macro */
			GERBV_APTYPE_MACRO_THERMAL, /*!< a RS274X thermal macro */
			GERBV_APTYPE_MACRO_LINE20, /*!< a RS274X vector line (code 20) macro */
			GERBV_APTYPE_MACRO_LINE21, /*!< a RS274X centered line (code 21) macro */
			GERBV_APTYPE_MACRO_LINE22, /*!< a RS274X lower left line (code 22) macro */
			GERBV_APTYPE_BLOCK /*!< a block aperture (AB command) */
};

const char *gerbv_aperture_type_name(gerbv_aperture_type_t type);

/*! The current state of the aperture drawing tool */
enum gerbv_aperture_state_t {GERBV_APERTURE_STATE_OFF, /*!< tool drawing is off, and nothing will be drawn */
		GERBV_APERTURE_STATE_ON, /*!< tool drawing is on, and something will be drawn */
		GERBV_APERTURE_STATE_FLASH /*!< tool is flashing, and will draw a single aperture */
};

const char *gerbv_aperture_state_name(gerbv_aperture_state_t state);

/*! The circle aperture macro parameter indexes */
enum gerbv_aptype_macro_circle_index_t {
		CIRCLE_EXPOSURE,
		CIRCLE_DIAMETER,
		CIRCLE_CENTER_X,
		CIRCLE_CENTER_Y,
		CIRCLE_ROTATION,
};

enum gerbv_aptype_macro_outline_index_t {
		OUTLINE_EXPOSURE,
		OUTLINE_NUMBER_OF_POINTS,
		OUTLINE_FIRST_X, /* x0 */
		OUTLINE_FIRST_Y, /* y0 */
		/* x1, y1, x2, y2, ..., rotation */
		OUTLINE_ROTATION, /* Rotation index is correct if outline has
				     no point except first */
};

/* Point number is from 0 (first) to (including) OUTLINE_NUMBER_OF_POINTS */
#define OUTLINE_X_IDX_OF_POINT(number) (2*(number) + OUTLINE_FIRST_X)
#define OUTLINE_Y_IDX_OF_POINT(number) (2*(number) + OUTLINE_FIRST_Y)
#define	OUTLINE_ROTATION_IDX(param_array) \
			(static_cast<int>(param_array[OUTLINE_NUMBER_OF_POINTS])*2 + \
			OUTLINE_ROTATION)

enum gerbv_aptype_macro_polygon_index_t {
		POLYGON_EXPOSURE,
		POLYGON_NUMBER_OF_POINTS,
		POLYGON_CENTER_X,
		POLYGON_CENTER_Y,
		POLYGON_DIAMETER,
		POLYGON_ROTATION,
};

enum gerbv_aptype_macro_moire_index_t {
		MOIRE_CENTER_X,
		MOIRE_CENTER_Y,
		MOIRE_OUTSIDE_DIAMETER,
		MOIRE_CIRCLE_THICKNESS,
		MOIRE_GAP_WIDTH,
		MOIRE_NUMBER_OF_CIRCLES,
		MOIRE_CROSSHAIR_THICKNESS,
		MOIRE_CROSSHAIR_LENGTH,
		MOIRE_ROTATION,
};

enum gerbv_aptype_macro_thermal_index_t {
		THERMAL_CENTER_X,
		THERMAL_CENTER_Y,
		THERMAL_OUTSIDE_DIAMETER,
		THERMAL_INSIDE_DIAMETER,
		THERMAL_CROSSHAIR_THICKNESS,
		THERMAL_ROTATION,
};

/*! The vector line aperture macro parameter indexes */
enum gerbv_aptype_macro_line20_index_t {
		LINE20_EXPOSURE,
		LINE20_LINE_WIDTH,
		LINE20_WIDTH = LINE20_LINE_WIDTH,	/* Unification alias */
		LINE20_START_X,
		LINE20_START_Y,
		LINE20_END_X,
		LINE20_END_Y,
		LINE20_ROTATION,
};

/*! The centered line aperture macro parameter indexes */
enum gerbv_aptype_macro_line21_index_t {
		LINE21_EXPOSURE,
		LINE21_WIDTH,
		LINE21_HEIGHT,
		LINE21_CENTER_X,
		LINE21_CENTER_Y,
		LINE21_ROTATION,
};

/*! The lower left line aperture macro parameter indexes */
enum gerbv_aptype_macro_line22_index_t {
		LINE22_EXPOSURE,
		LINE22_WIDTH,
		LINE22_HEIGHT,
		LINE22_LOWER_LEFT_X,
		LINE22_LOWER_LEFT_Y,
		LINE22_ROTATION,
};


/*! The current unit used */
enum gerbv_unit_t {GERBV_UNIT_INCH, /*!< inches */
		GERBV_UNIT_MM, /*!< mm */
		GERBV_UNIT_UNSPECIFIED /*!< use default units */
};

/*! The different drawing polarities available */
enum gerbv_polarity_t {GERBV_POLARITY_POSITIVE, /*!< draw "positive", using the current layer's polarity */
		GERBV_POLARITY_NEGATIVE, /*!< draw "negative", reversing the current layer's polarity */
		GERBV_POLARITY_DARK, /*!< add to the current rendering */
		GERBV_POLARITY_CLEAR /*!< subtract from the current rendering */
};

/*! The decimal point parsing style used */
enum class gerbv_omit_zeros_t : int {GERBV_OMIT_ZEROS_LEADING, /*!< omit extra zeros before the decimal point */
		GERBV_OMIT_ZEROS_TRAILING, /*!< omit extra zeros after the decimal point */
		GERBV_OMIT_ZEROS_EXPLICIT, /*!< explicitly specify how many decimal places are used */
		GERBV_OMIT_ZEROS_UNSPECIFIED /*!< use the default parsing style */
};

/*! The coordinate system used */
enum class gerbv_coordinate_t : int {GERBV_COORDINATE_ABSOLUTE, /*!< all coordinates are absolute from a common origin */
		GERBV_COORDINATE_INCREMENTAL /*!< all coordinates are relative to the previous coordinate */
};

/*! The interpolation methods available.
 *  Please keep these in sync with the interpolation names defined in
 *  gerbv_interpolation_name() in gerbv.c */
enum gerbv_interpolation_t {GERBV_INTERPOLATION_LINEARx1, /*!< draw a line */
		GERBV_INTERPOLATION_LINEARx10, /*!< draw a line */
		GERBV_INTERPOLATION_LINEARx01, /*!< draw a line */
		GERBV_INTERPOLATION_LINEARx001, /*!< draw a line */
		GERBV_INTERPOLATION_CW_CIRCULAR, /*!< draw an arc in the clockwise direction */
		GERBV_INTERPOLATION_CCW_CIRCULAR, /*!< draw an arc in the counter-clockwise direction */
		GERBV_INTERPOLATION_PAREA_START, /*!< start a polygon draw */
		GERBV_INTERPOLATION_PAREA_END, /*!< end a polygon draw */
		GERBV_INTERPOLATION_DELETED /*!< the net has been deleted by the user, and will not be drawn */
};

const char *gerbv_interpolation_name(gerbv_interpolation_t interp);

enum class gerbv_encoding_t : int {GERBV_ENCODING_NONE,
		GERBV_ENCODING_ASCII,
		GERBV_ENCODING_EBCDIC,
		GERBV_ENCODING_BCD,
		GERBV_ENCODING_ISO_ASCII,
		GERBV_ENCODING_EIA
};

/*! The different layer types used */
enum class gerbv_layertype_t : int {
		GERBV_LAYERTYPE_RS274X, /*!< the file is a RS274X file */
		GERBV_LAYERTYPE_DRILL, /*!< the file is an Excellon drill file */
		GERBV_LAYERTYPE_PICKANDPLACE_TOP, /*!< the file is a CSV pick and place file, top side */
		GERBV_LAYERTYPE_PICKANDPLACE_BOT, /*!< the file is a CSV pick and place file, bottom side */
};

enum class gerbv_knockout_type_t : int {GERBV_KNOCKOUT_TYPE_NOKNOCKOUT,
		GERBV_KNOCKOUT_TYPE_FIXEDKNOCK,
		GERBV_KNOCKOUT_TYPE_BORDER
};

enum class gerbv_mirror_state_t : int {GERBV_MIRROR_STATE_NOMIRROR,
		GERBV_MIRROR_STATE_FLIPA,
		GERBV_MIRROR_STATE_FLIPB,
		GERBV_MIRROR_STATE_FLIPAB
};

enum class gerbv_axis_select_t : int {GERBV_AXIS_SELECT_NOSELECT,
		GERBV_AXIS_SELECT_SWAPAB
};

enum class gerbv_image_justify_type_t : int {GERBV_JUSTIFY_NOJUSTIFY,
		GERBV_JUSTIFY_LOWERLEFT,
		GERBV_JUSTIFY_CENTERJUSTIFY
};

/*! The different selection modes available */
enum class gerbv_selection_t : int {	GERBV_SELECTION_POINT_CLICK = 1, /*!< the user clicked on a single point */
		GERBV_SELECTION_DRAG_BOX /*!< the user dragged a box to encompass one or more objects */
};

enum class draw_mode : int {
	DRAW_IMAGE = 0,
	DRAW_SELECTIONS,
	FIND_SELECTIONS,
	FIND_SELECTIONS_TOGGLE,
	/*! Like FIND_SELECTIONS, but hits are appended to
	    gerbv_selection_info_t::hitCollector (draw order) instead of the
	    selection buffer — used by the point-click cycling hit test. */
	FIND_SELECTIONS_COLLECT,
};

/*! The different rendering modes available to libgerbv */
enum class gerbv_render_types_t : int {GERBV_RENDER_TYPE_CAIRO_NORMAL, /*!< use the cairo library */
		GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY, /*!< use the cairo library with the smoothest edges */
		GERBV_RENDER_TYPE_MAX /*!< End-of-enum indicator */
};

/* 
 * The following typedef's are taken directly from src/hid.h in the
 * pcb project.  The names are kept the same to make it easier to
 * compare to pcb's sources.
 */
    
/* Used for HID attributes (exporting and printing, mostly).
   HA_boolean uses int_value, HA_enum sets int_value to the index and
   str_value to the enumeration string.  HID_Label just shows the
   default str_value.  HID_Mixed is a real_value followed by an enum,
   like 0.5in or 100mm. 
*/
struct gerbv_HID_Attr_Val {
    int int_value;
    std::string str_value;
    double real_value;
};

enum gerbv_HID_Attribute_type_t {
    HID_Label, HID_Integer, HID_Real, HID_String,
    HID_Boolean, HID_Enum, HID_Mixed, HID_Path
};
struct gerbv_HID_Attribute {
    std::string name;
    std::string help_text;
    gerbv_HID_Attribute_type_t type;
    int min_val, max_val;	/* for integer and real */
    gerbv_HID_Attr_Val default_val;	/* Also actual value for global attributes.  */
    std::vector<std::string> enumerations;
    int hash; /* for detecting changes. */
};
/* end of HID attributes from PCB */

/*! A list of errors found in the files */
struct error_list {
    int layer;
    std::string error_text;
    gerbv_message_type_t type;
};
using gerbv_error_list_t = error_list;

struct instruction {
    gerbv_opcodes_t opcode;
    std::variant<int, float> data;
};
using gerbv_instruction_t = instruction;

struct amacro {
    std::string name;
    std::vector<gerbv_instruction_t> program;
    unsigned int nuf_push;  /* Nuf pushes in program to estimate stack size */
};
using gerbv_amacro_t = amacro;

struct gerbv_simplified_amacro {
    gerbv_aperture_type_t type;
    std::vector<double> parameter;
};
using gerbv_simplified_amacro_t = gerbv_simplified_amacro;

/*! Forward declaration so the block net list can be a vector of nets
    before gerbv_net_t itself is defined below. */
struct gerbv_net;
using gerbv_net_t = gerbv_net;

struct gerbv_aperture {
    gerbv_aperture_type_t type;
    gerbv_amacro_t *amacro; /*!< borrowed: owned by gerbv_image::amacro
	(may be null; set at aperture-add time) */
    std::vector<gerbv_simplified_amacro_t> simplified;
    std::vector<double> parameter;
    int nuf_parameters;
    gerbv_unit_t unit;
    std::vector<gerbv_net_t> block_netlist; /*!< net list for block apertures (AB command) */
  ~gerbv_aperture();
};
using gerbv_aperture_t = gerbv_aperture;

/* Minimum parameter[] slots that consumers index for each aperture type:
   hole dimensions (draw.cpp flashes, gerb_image.cpp transforms), the macro
   exposure at [0], and the type-agnostic parameter[0] line-width reads
   (draw.cpp). The old fixed array was zero past nuf_parameters; the
   dynamically sized vector must cover at least these reads to preserve
   that behavior. */
inline constexpr int
gerbv_aperture_parameter_min_slots(gerbv_aperture_type_t type)
{
    switch (type) {
    case GERBV_APTYPE_CIRCLE:
        return 3;     /* diameter + hole width/height */
    case GERBV_APTYPE_RECTANGLE:
    case GERBV_APTYPE_OVAL:
        return 4;     /* width, height + hole width/height */
    case GERBV_APTYPE_POLYGON:
        return 5;     /* sides, center, diameter + hole width/height */
    default:
        return 1;     /* macro exposure; generic [0] line-width reads */
    }
}

/* the gerb_aperture_list is used to keep track of
 * apertures used in stats reporting */
struct gerbv_aperture_list {
    int number;
    int layer;
    int count;
    gerbv_aperture_type_t type;
    double parameter[5];
};
using gerbv_aperture_list_t = gerbv_aperture_list;

/*! Contains statistics on the various codes used in a RS274X file */
struct gerbv_stats {
    std::vector<gerbv_error_list_t> error_list;
    std::vector<gerbv_aperture_list_t> aperture_list;
    std::vector<gerbv_aperture_list_t> D_code_list;

    int layer_count = 0;
    int G0 = 0;
    int G1 = 0;
    int G2 = 0;
    int G3 = 0;
    int G4 = 0;
    int G10 = 0;
    int G11 = 0;
    int G12 = 0;
    int G36 = 0;
    int G37 = 0;
    int G54 = 0;
    int G55 = 0;
    int G70 = 0;
    int G71 = 0;
    int G74 = 0;
    int G75 = 0;
    int G90 = 0;
    int G91 = 0;
    int G_unknown = 0;

    int D1 = 0;
    int D2 = 0;
    int D3 = 0;
/*    GHashTable *D_user_defined; */
    int D_unknown = 0;
    int D_error = 0;

    int M0 = 0;
    int M1 = 0;
    int M2 = 0;
    int M_unknown = 0;

    int X = 0;
    int Y = 0;
    int I = 0;
    int J = 0;

    /* Must include % RS-274 codes */
    int star = 0;
    int unknown = 0;

  void add_layer(struct gerbv_stats *input_stats, int this_layer);
};
using gerbv_stats_t = gerbv_stats;

/*! List of drills found in active layers.  Used in reporting statistics */
struct drill_list {
    int drill_num;
    double drill_size;
    std::string drill_unit;
    int drill_count;
};
using gerbv_drill_list_t = drill_list;

/*! Struct holding statistics of drill commands used.  Used in reporting statistics */
struct gerbv_drill_stats {
    int layer_count = 0;

    std::vector<gerbv_error_list_t> error_list;
    std::vector<gerbv_drill_list_t> drill_list;
    int comment = 0;
    int F = 0;

    int G00 = 0;
    int G01 = 0;
    int G02 = 0;
    int G03 = 0;
    int G04 = 0;
    int G05 = 0;
    int G32 = 0;
    int G33 = 0;
    int G85 = 0;
    int G87 = 0;
    int G90 = 0;
    int G91 = 0;
    int G93 = 0;
    int G_machine_only = 0;
    int G_unknown = 0;

    int M00 = 0;
    int M01 = 0;
    int M02 = 0;
    int M18 = 0;
    int M25 = 0;
    int M30 = 0;
    int M31 = 0;
    int M45 = 0;
    int M47 = 0;
    int M48 = 0;
    int M70 = 0;
    int M71 = 0;
    int M72 = 0;
    int M80 = 0;
    int M90 = 0;
    int M95 = 0;
    int M97 = 0;
    int M98 = 0;
    int M_machine_only = 0;
    int M_unknown = 0;

    int R = 0;

    int unknown = 0;

    /* used to total up the drill count across all layers/sizes */
    int total_count = 0;

    std::string detect;

  void add_layer(struct gerbv_drill_stats *input_stats, int this_layer);
};
using gerbv_drill_stats_t = gerbv_drill_stats;

/*! Forward declaration and alias; the complete gerbv_image type is
    defined below. */
struct gerbv_image;
using gerbv_image_t = gerbv_image;

/*! One selected object, identified by index instead of by pointer, so the
    item survives project mutations or reports staleness instead of going
    silently dead:
    - @a layerIndex: index of the project->file slot holding the image.
    - @a netIndex: index of the net inside the containing netlist.
    - @a blockIndex: negative when the net is
      @c image->netlist[netIndex]; non-negative when it is
      @c image->aperture[blockIndex]->block_netlist[netIndex].

    Never dereference the indices directly: resolve items with
    gerbv_selection_resolve() / gerbv_selection_locate() (selection.h),
    which report staleness (layer unloaded, image reloaded with fewer
    nets, ...).

    Index maintenance: layer removal and reordering must keep items in
    sync — the GUI calls selection_remove_layer() / selection_rotate_layers()
    next to gerbv_project::unload_layer() / change_layer_order().  Swapping
    a layer's image in place (revert, re-open) needs no maintenance: the
    indices keep pointing at the same slot, and items resolve against the
    reloaded image or self-heal as stale (with the old raw-pointer items
    such a swap left silently dead entries behind). */
struct gerbv_selection_item_t {
	int layerIndex;
	size_t netIndex;
	int blockIndex;
};

/*! Struct holding info about the last selection */
struct gerbv_selection_info_t {
	gerbv_selection_t type;
	double lowerLeftX;
	double lowerLeftY;
	double upperRightX;
	double upperRightY;
	std::vector<gerbv_selection_item_t> selectedNodeArray;
	/*! Optional hit collector for the FIND_SELECTIONS_COLLECT draw mode:
	    when non-null, every hit-test result is appended here as a
	    gerbv_selection_item_t triple (deduplicated, in draw order) instead
	    of being added to selectedNodeArray.  Caller-owned; must outlive the
	    draw call (same borrow contract as the selectionInfo pointer). */
	std::vector<gerbv_selection_item_t> *hitCollector = nullptr;
};

/*!  Stores image transformation information, used to modify the rendered
position/scale/etc of an image. */
struct gerbv_user_transformation_t {
    double translateX; /*!< the X translation (in inches) */
    double translateY; /*!< the Y translation (in inches) */
    double scaleX; /*!< the X scale factor (1.0 is default) */
    double scaleY; /*!< the Y scale factor (1.0 is default) */
    double rotation; /*!< the rotation of the layer around the origin (in radians) */
    bool mirrorAroundX;  /*!< true if the layer is mirrored around the X axis (vertical flip) */
    bool mirrorAroundY;  /*!< true if the layer is mirrored around the Y axis (vertical flip) */
    bool inverted; /*!< true if the image should be rendered "inverted" (light is dark and vice versa) */
};

/*!  This defines a box location and size (used to rendering logic) */
struct gerbv_render_size_t {
    double left; /*!< the X coordinate of the left side */
    double right; /*!< the X coordinate of the right side */
    double bottom; /*!< the Y coordinate of the bottom side */
    double top; /*!< the Y coordinate of the top side */
};

struct gerbv_cirseg {
    double cp_x;   /* center point x */
    double cp_y;   /* center point y */
    double width;  /* used as diameter */
    double height; /* */
    double angle1; /* in degrees */
    double angle2; /* in degrees */
};
using gerbv_cirseg_t = gerbv_cirseg;

struct gerbv_step_and_repeat { /* SR parameters */
    int X;
    int Y;
    double dist_X;
    double dist_Y;
};
using gerbv_step_and_repeat_t = gerbv_step_and_repeat;
 
struct gerbv_knockout_t {
    bool firstInstance;
    gerbv_knockout_type_t type;
    gerbv_polarity_t polarity;
    double lowerLeftX;
    double lowerLeftY;
    double width;
    double height;
    double border;
};
 
/*!  The structure used to keep track of RS274X layer groups */
struct gerbv_layer {
    gerbv_step_and_repeat_t stepAndRepeat; /*!< the current step and repeat group (refer to RS274X spec) */
    gerbv_knockout_t knockout; /*!< the current knockout group (refer to RS274X spec) */
    double rotation; /*!< the current rotation around the origin */
    gerbv_polarity_t polarity; /*!< the polarity of this layer */
    std::string name; /*!< the layer name (empty for none) */
};
using gerbv_layer_t = gerbv_layer;

/*!  The structure used to keep track of RS274X state groups */
struct gerbv_netstate {
    gerbv_axis_select_t axisSelect; /*!< the AB to XY coordinate mapping (refer to RS274X spec) */
    gerbv_mirror_state_t mirrorState; /*!< any mirroring around the X or Y axis */
    gerbv_unit_t unit; /*!< the current length unit */
    double offsetA; /*!< the offset along the A axis (usually this is the X axis) */
    double offsetB; /*!< the offset along the B axis (usually this is the Y axis) */
    double scaleA; /*!< the scale factor in the A axis (usually this is the X axis) */
    double scaleB; /*!< the scale factor in the B axis (usually this is the Y axis) */
    double rotation; /*!< per-object rotation in radians (LR command) */
};
using gerbv_netstate_t = gerbv_netstate;

/*!  The structure used to hold a geometric entity (line/polygon/etc)*/
struct gerbv_net {
    double start_x; /*!< the X coordinate of the start point */
    double start_y; /*!< the Y coordinate of the start point */
    double stop_x; /*!< the X coordinate of the end point */
    double stop_y; /*!< the Y coordinate of the end point */
    gerbv_render_size_t boundingBox; /*!< the bounding box containing this net (used for rendering optimizations) */
    int aperture; /*!< the index of the aperture used for this entity */
    gerbv_aperture_state_t aperture_state; /*!< the state of the aperture tool (on/off/etc) */
    gerbv_interpolation_t interpolation; /*!< the path interpolation method (linear/etc) */
    std::optional<gerbv_cirseg_t> cirseg; /*!< information for arc nets */
    std::string label; /*!< a label string for this net */
    gerbv_layer_t *layer; /*!< the RS274X layer this net belongs to */
    gerbv_netstate_t *state; /*!< the RS274X state this net belongs to */
};

/*! Struct holding info about interpreting the Gerber files read
 *  e.g. leading zeros, etc.  */
struct gerbv_format {
    gerbv_omit_zeros_t omit_zeros;
    gerbv_coordinate_t coordinate;
    int x_int;
    int x_dec;
    int y_int;
    int y_dec;
    int lim_seqno; /* Length limit for codes of sequence number */
    int lim_gf;    /* Length limit for codes of general function */
    int lim_pf;    /* Length limit for codes of plot function */
    int lim_mf;    /* Length limit for codes of miscellaneous function */
};
using gerbv_format_t = struct gerbv_format;
	

/*! Struct holding info about a particular image */
struct gerbv_image_info {
    std::string name;
    gerbv_polarity_t polarity;
    double min_x; /* Always in inches */
    double min_y;
    double max_x;
    double max_y;
    double offsetA;
    double offsetB;
    gerbv_encoding_t encoding;
    double imageRotation;
    gerbv_image_justify_type_t imageJustifyTypeA;
    gerbv_image_justify_type_t imageJustifyTypeB;
    double imageJustifyOffsetA;
    double imageJustifyOffsetB;
    double imageJustifyOffsetActualA;
    double imageJustifyOffsetActualB;
    std::string plotterFilm;

    /* Descriptive string for the type of file (rs274-x, drill, etc)
     * that this is
     */
    std::string type;

    /* Attribute list that is used to hold all sorts of information
     * about how the layer is to be parsed.  Value semantics: copying
     * the struct deep-copies the list.
     */
    std::vector<gerbv_HID_Attribute> attr_list;
};
using gerbv_image_info_t = gerbv_image_info;

/*!  The structure used to hold a layer (RS274X, drill, or pick-and-place data) */
struct gerbv_image {
  gerbv_layertype_t layertype; /*!< the type of layer (RS274X, drill, or pick-and-place) */
  std::array<std::unique_ptr<gerbv_aperture_t>, APERTURE_MAX> aperture; /*!< an array with all apertures used */
  /* Deques (not vectors) of the RS274X layer/state nodes: gerbv_net::layer
     and ::state are raw borrows into these nodes, and deque growth keeps
     existing element addresses stable.  Element 0 is the seed node the
     parser borrows until the first layer/state command replaces it. */
  std::deque<std::unique_ptr<gerbv_layer_t>> layers; /*!< all RS274X layers used (only used in RS274X types) */
  std::deque<std::unique_ptr<gerbv_netstate_t>> states; /*!< all RS274X states used (only used in RS274X types) */
  std::vector<std::unique_ptr<gerbv_amacro_t>> amacro; /*!< an array of all macros used (only used in RS274X types) */
  std::unique_ptr<gerbv_format_t> format; /*!< formatting info */
  gerbv_image_info_t info; /*!< miscellaneous info regarding the layer such as overall size, etc */
  std::vector<gerbv_net_t> netlist; /*!< an array of all geometric entities in the layer */
  gerbv_stats_t gerbv_stats{}; /*!< RS-274X statistics for the layer (value member, filled by the parser) */
  gerbv_drill_stats_t drill_stats{};  /*!< Excellon drill statistics for the layer (value member, filled by the parser) */
  ~gerbv_image(); /*!< RAII: releases apertures, macros, format, layers, states */
  void create_line_object(double startX, double startY, double endX,
		double endY, double lineWidth);
  void create_arc_object(double centerX, double centerY, double radius,
		double startAngle, double endAngle, double lineWidth);
  void create_rectangle_object(double coordinateX, double coordinateY,
		double width, double height);
  void create_dummy_apertures();
  std::unique_ptr<gerbv_image_t> duplicate_image(
		const gerbv_user_transformation_t &transform) const;
  void copy_image(const gerbv_user_transformation_t &transform,
		gerbv_image_t &destination) const;
};

/*! Append a new net to the end of a netlist.  When layer/state are NULL the
    new net inherits them from the previous net — or, while the list is
    still empty, from the fallback pair (this mirrors the old sentinel-node
    design, whose layer/state seeded the first net).
    \return the newly appended net */
gerbv_net_t &gerbv_netlist_append(std::vector<gerbv_net_t> &netlist,
		gerbv_layer_t *layer, gerbv_netstate_t *state,
		gerbv_layer_t *fallbackLayer, gerbv_netstate_t *fallbackState);

/*! Index of the next renderable net following netlist[index]: a PAREA_START
    net skips its whole polygon and yields the index after its PAREA_END,
    any other net yields index+1.  Returns netlist.size() when there is no
    next renderable net. */
size_t gerbv_next_renderable_object(const std::vector<gerbv_net_t> &netlist,
		size_t index);

/*! Mark netlist[index] deleted (user object deletion): zeroes its
    aperture/aperture_state and, for a polygon start, does the same for all
    nets up to and including its PAREA_END. */
void gerbv_net_mark_deleted(std::vector<gerbv_net_t> &netlist, size_t index);

/*!  An RGB color with 16-bit-per-component values, used throughout libgerbv.
    Replaces GdkColor so the core library does not depend on GTK/GDK. */
struct gerbv_color_t {
  uint16_t red;   /*!< red component (0-65535) */
  uint16_t green; /*!< green component (0-65535) */
  uint16_t blue;  /*!< blue component (0-65535) */
};

/*!  Holds information related to an individual layer that is part of a project */
struct gerbv_fileinfo {
  std::unique_ptr<gerbv_image_t> image; /*!< the image holding all the geometry of the layer */
  gerbv_color_t color; /*!< the color to render this layer with */
  uint16_t alpha; /*!< the transparency to render this layer with */
  bool isVisible; /*!< true if this layer should be rendered with the project */
  std::string fullPathname; /*!< this full pathname to the file */
  std::string name; /*!< the name used when referring to this layer (e.g. in a layer selection menu) */
  gerbv_user_transformation_t transform; /*!< user-specified transformation for this layer (mirroring, translating, etc) */
  bool layer_dirty;  /*!< True if layer has been modified since last save */
  ~gerbv_fileinfo(); /*!< RAII: releases the image and the render surface */
};
using gerbv_fileinfo_t = gerbv_fileinfo;

/*!  The top-level structure used in libgerbv.  A gerbv_project_t groups together
any number of layers, while keeping track of other basic paramters needed for rendering */
struct gerbv_render_info;
using gerbv_render_info_t = gerbv_render_info;

/*! Table of drill tool diameters, loaded from a tool file (the --tools
    file).  Owned by the project and passed to the drill parser; nothing is
    kept in process-wide state. */
struct ToolTable {
  static constexpr int kMinToolNumber = 1; /*!< T01 */
  static constexpr int kMaxToolNumber = 99; /*!< T99 */

  bool loaded = false; /*!< true once a tool file has been parsed successfully */
  std::array<double, kMaxToolNumber + 1> diameters{}; /*!< diameters in inches, indexed by tool number */

  /*! Diameter of tool `toolNumber` in inches.  Mirrors the historical
      global-table reader: returns 0 when no table is loaded or the tool
      number is outside [kMinToolNumber, kMaxToolNumber]. */
  double get_diameter(int toolNumber) const
  {
    if (!loaded)
      return 0;
    if (toolNumber < kMinToolNumber || toolNumber > kMaxToolNumber)
      return 0;
    return diameters[toolNumber];
  }
};

struct gerbv_project {
  gerbv_color_t background; /*!< the background color used for rendering */
  /* Invariant: size() >= last_loaded + 1; slots [0, last_loaded] are
     non-null (unload_layer erases; open_image may grow in pairs for PNP
     files, leaving a null tail above last_loaded). */
  std::vector<std::unique_ptr<gerbv_fileinfo_t>> file; /*!< the vector holding the child fileinfos */
  int last_loaded = -1; /*!< the (number-1) of fileinfos currently in the project;
			    matches the value gerbv_create_project() installs, so a
			    default-constructed project never carries a garbage index */
  int renderType; /*!< the type of renderer to use */
  bool check_before_delete;  /*!< true to ask before deleting objects */
  bool show_invisible_selection; /*!< true to show selected objects on invisible files */
  std::string path; /*!< the default path to load new files from */
  std::string execpath;    /*!< the path to executed version of Gerbv */
  std::string execname;    /*!< the path plus executible name for Gerbv */
  std::string project;     /*!< the default name for the private project file */
  bool use_cairo_svg; /*!< true to use Cairo's SVG surface instead of the optimized writer */
  ToolTable tool_table; /*!< drill tool diameter table loaded from the --tools file */
  int defaultColorIndex = 0; /*!< cycles defaultColors/defaultTransformations as layers are added */
  void open_layer_from_filename(std::string_view filename);
  void open_layer_from_filename_with_color(std::string_view filename, uint16_t red,
		uint16_t green, uint16_t blue, uint16_t alpha);
  bool save_layer_from_index(int index, std::string_view filename);
  int revert_file(int idx);
  void revert_all_files();
  void unload_layer(int index);
  void unload_all_layers();
  void change_layer_order(int oldPosition, int newPosition);
  int add_parsed_image(std::unique_ptr<gerbv_image_t> parsed_image, std::string_view filename,
		std::string_view baseName, int idx, int reload);
  int open_image(std::string_view filename, int idx, int reload,
		gerbv_HID_Attribute *fattr, int n_fattr, bool forceLoadFile);
  void get_boundingbox(gerbv_render_size_t *boundingbox);
  void zoom_to_fit_display(gerbv_render_info_t &renderInfo);
  void translate_to_fit_display(gerbv_render_info_t &renderInfo);
  void render_all_layers_to_cairo_target(cairo_t *cr,
		const gerbv_render_info_t &renderInfo) const;
  void render_all_layers_to_cairo_target_for_vector_output(cairo_t *cr,
		const gerbv_render_info_t &renderInfo) const;
  gerbv_stats_t analyze_stats();
  gerbv_drill_stats_t analyze_drill_stats();
  gerbv_render_info_t autoscale();
  void export_png_autoscaled(int widthInPixels, int heightInPixels,
		std::string_view filename);
  void export_png(const gerbv_render_info_t &renderInfo, std::string_view filename);
  void export_pdf_autoscaled(std::string_view filename);
  void export_pdf(const gerbv_render_info_t &renderInfo, std::string_view filename);
  void export_postscript_autoscaled(std::string_view filename);
  void export_postscript(const gerbv_render_info_t &renderInfo, std::string_view filename);
  void export_svg_autoscaled(std::string_view filename);
  void export_svg_autoscaled_with_options(std::string_view filename,
		bool exportLayersAsSvgLayers);
  void export_svg(const gerbv_render_info_t &renderInfo, std::string_view filename);
  void export_svg_with_options(const gerbv_render_info_t &renderInfo,
		std::string_view filename, bool exportLayersAsSvgLayers);
};
using gerbv_project_t = gerbv_project;

/*! Color of layer */
struct gerbv_layer_color {
    unsigned char red;
    unsigned char green;
    unsigned char blue;
    unsigned char alpha;
};

/*!  This contains the rendering info for a scene */
struct gerbv_render_info {
	double scaleFactorX; /*!< the X direction scale factor */
	double scaleFactorY; /*!< the Y direction scale factor */
	double lowerLeftX; /*!< the X coordinate of the lower left corner (in real world coordinates, in inches) */
	double lowerLeftY; /*!< the Y coordinate of the lower left corner (in real world coordinates, in inches) */
	gerbv_render_types_t renderType; /*!< the type of rendering to use */
	int displayWidth; /*!< the width of the scene (in pixels, or points depending on the surface type) */
	int displayHeight; /*!< the height of the scene (in pixels, or points depending on the surface type) */
	bool show_cross_on_drill_holes; /*!< true to show cross on drill holes */
};

//! Create a new gerbv_image structure
//! \return the newly created image
std::unique_ptr<gerbv_image_t> gerbv_create_image(const char *type /*!< the type of image to create */
);





//! Create a new project structure and initialize some important variables
std::unique_ptr<gerbv_project_t>
gerbv_create_project (void);


		

//! Render a layer to a cairo context
void
gerbv_render_layer_to_cairo_target (cairo_t *cr, /*!< the cairo context */
		const gerbv_fileinfo_t &fileInfo, /*!< the layer fileinfo */
		int layerIndex, /*!< index of the layer in project->file;
			only meaningful for selection hit-testing */
		const gerbv_render_info_t &renderInfo /*!< the scene render info */
);
						
void
gerbv_render_cairo_set_scale_and_translation(cairo_t *cr, const gerbv_render_info_t &renderInfo);

void
gerbv_render_layer_to_cairo_target_without_transforming(cairo_t *cr, const gerbv_fileinfo_t &fileInfo, int layerIndex, const gerbv_render_info_t &renderInfo, bool pixelOutput );

/*! Parse a tool table file (the file given to --tools).  Returns the parsed
    table, or an empty optional if the file cannot be read or contains a
    duplicate tool definition; the error is logged and the caller decides
    what to do (e.g. continue without a tool table). */
std::optional<ToolTable>
gerbv_process_tools_file(const char *toolFileName
);


//! Export an image to a new file in DXF format
//! \return true if successful, or false if not
bool
gerbv_export_dxf_file_from_image (std::string_view filename, /*!< the filename for the new file */
		const gerbv_image_t &image, /*!< the image to export */
		const gerbv_user_transformation_t &transform /*!< the transformation to apply before exporting */
);

//! Parse an Excellon drill file and return the parsed image
//! \return the new image, or a null unique_ptr if not successful
std::unique_ptr<gerbv_image_t>
gerbv_create_excellon_image_from_filename (std::string_view filename /*!< the filename of the file to be parsed*/
);

//! Parse a RS274X file and return the parsed image
//! \return the new image, or a null unique_ptr if not successful
std::unique_ptr<gerbv_image_t>
gerbv_create_rs274x_image_from_filename (std::string_view filename /*!< the filename of the file to be parsed*/
);

//! Export an image to a new file in RS274X format
//! \return true if successful, or false if not
bool
gerbv_export_rs274x_file_from_image (std::string_view filename, /*!< the filename for the new file */
		const gerbv_image_t &image, /*!< the image to export */
		const gerbv_user_transformation_t &transform /*!< the transformation to apply before exporting */
);

//! Export an image to a new file in Excellon drill format
//! \return true if successful, or false if not
bool
gerbv_export_drill_file_from_image (std::string_view filename, /*!< the filename for the new file */
		const gerbv_image_t &image, /*!< the image to export */
		const gerbv_user_transformation_t &transform /*!< the transformation to apply before exporting */
);

//! Export an image to a new file in ISEL NCP drill format
//! \return true if successful, or false if not
bool
gerbv_export_isel_drill_file_from_image (std::string_view filename, /*!< the filename for the new file */
		const gerbv_image_t &image, /*!< the image to export */
		const gerbv_user_transformation_t &transform /*!< the transformation to apply before exporting */
);



		

		
/*! Deep-copy an attribute list; the result owns its strings */
std::vector<gerbv_HID_Attribute>
gerbv_attribute_dup(std::span<const gerbv_HID_Attribute> attributeList);

/*! Return found fileinfo for image, or NULL */
gerbv_fileinfo_t *
gerbv_get_fileinfo_for_image(const gerbv_image_t *image,
				const gerbv_project_t *project);

/*! Transform coordinate x and y for image in project */
int
gerbv_transform_coord_for_image(double *x, double *y,
		const gerbv_image_t *image, const gerbv_project_t *project);

/*! See if 'path' ends with the filename extension 'ext' */
bool
gerbv_endswith(std::string_view path, std::string_view ext);

/*! Check if a file is a loadable gerber, drill, or pick-and-place file */
bool
gerbv_is_loadable_file(std::string_view filename);

/*! Transform coordinate x and y */
void
gerbv_transform_coord(double *x, double *y,
		const gerbv_user_transformation_t *trans);

/*! Rotate coordinate x and y buy angle in radians */
void
gerbv_rotate_coord(double *x, double *y, double rad);

#endif /* __GERBV_H__ */
