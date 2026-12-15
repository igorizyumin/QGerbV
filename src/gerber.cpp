/*
 * This is a part of gerbv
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

/** \file gerber.c
    \brief RS274X parsing functions
    \ingroup libgerbv
*/

#include "gerbv.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <algorithm>
#include <numbers>
#include <limits.h>
#include <math.h>  /* pow() */
#include <cfloat>  /* DBL_EPSILON */
#include <errno.h>
#include <ctype.h>

#include <filesystem>

#include "common.h"
#include "gerb_image.h"
#include "gerber.h"
#include "gerb_stats.h"
#include "amacro.h"
using enum gerbv_axis_select_t;
using enum gerbv_coordinate_t;
using enum gerbv_encoding_t;
using enum gerbv_image_justify_type_t;
using enum gerbv_knockout_type_t;
using enum gerbv_mirror_state_t;
using enum gerbv_omit_zeros_t;
using enum gerbv_layertype_t;


#undef AMACRO_DEBUG

/* Two-character code assembler (the old A2I macro): case labels need a
   compile-time constant, so this is a constexpr function. */
constexpr int a2i(char a, char b)
{
    return ((a & 0xff) << 8) + (b & 0xff);
}

/* Local function prototypes */
static void parse_G_code(gerb_file_t *fd, gerb_state_t *state, 
			 gerbv_image_t *image, long int *line_num_p);
static void parse_D_code(gerb_file_t *fd, gerb_state_t *state, 
			 gerbv_image_t *image, long int *line_num_p);
static int parse_M_code(gerb_file_t *fd, gerbv_image_t *image,
			long int *line_num_p);
static void parse_rs274x(int levelOfRecursion, gerb_file_t *fd, 
			 gerbv_image_t *image, gerb_state_t *state, 
			 std::vector<gerbv_net_t> *curr_net_list, gerbv_stats_t *stats, 
			 const char *directoryPath, long int *line_num_p);
static int parse_aperture_definition(gerb_file_t *fd, 
				     gerbv_aperture_t *aperture,
				     gerbv_image_t *image, double scale,
				     long int *line_num_p);
static void calc_cirseg_sq(struct gerbv_net *net, int cw, 
			   double delta_cp_x, double delta_cp_y);
void calc_cirseg_mq(struct gerbv_net *net, int cw,
		    double delta_cp_x, double delta_cp_y);
static void calc_cirseg_bbox(const gerbv_cirseg_t *cirseg,
			double apert_size_x, double apert_size_y,
			gerbv_render_size_t *bbox);

static void gerber_update_any_running_knockout_measurements(void);

static void gerber_calculate_final_justify_effects (gerbv_image_t *image);

static bool add_trailing_zeros_if_omitted(int *coord, int omitted_num,
						gerbv_format_t *format);

bool knockoutMeasure = false;
double knockoutLimitXmin, knockoutLimitYmin,
	knockoutLimitXmax, knockoutLimitYmax;
gerbv_layer_t *knockoutLayer = nullptr;
cairo_matrix_t currentMatrix;

/* --------------------------------------------------------- */
/* gerbv_stats_add_aperture() still takes the fixed 5-slot snapshot the
   stats aperture list stores; copy the (now dynamically sized) aperture
   parameters into it, zero-padding past the end exactly like the old
   fixed array did. */
static void
stats_aperture_parameter_snapshot(const std::vector<double> &parameter,
		double snapshot[5])
{
	snapshot[0] = snapshot[1] = snapshot[2] = snapshot[3] = snapshot[4] = 0.0;
	const size_t n = std::min<size_t>(5, parameter.size());
	for (size_t k = 0; k < n; k++) {
		snapshot[k] = parameter[k];
	}
}

/* --------------------------------------------------------- */
bool
gerber_create_new_aperture (gerbv_image_t *image, int *indexNumber,
		gerbv_aperture_type_t apertureType, double parameter1, double parameter2){
	int i;
	
	/* search for an available aperture spot */
	for (i = 0; i < APERTURE_MAX; i++) {
		if (image->aperture[i] == nullptr) {
			image->aperture[i] = std::make_unique<gerbv_aperture_t>();
			image->aperture[i]->type = apertureType;
			image->aperture[i]->parameter.resize(std::max(2, gerbv_aperture_parameter_min_slots(apertureType)));
			image->aperture[i]->parameter[0] = parameter1;
			image->aperture[i]->parameter[1] = parameter2;
			*indexNumber = i;
			return true;
		}
	}
	return false;
}

/* --------------------------------------------------------- */
/*! This function reads the Gerber file char by char, looking
 *  for various Gerber codes (e.g. G, D, etc).  Once it reads 
 *  a code, it then dispatches control to one or another 
 *  bits of code which parse the individual code.
 *  It also updates the state struct, which holds info about
 *  the current state of the hypothetical photoplotter
 *  (i.e. updates whether the aperture is on or off, updates
 *  any other parameters, like units, offsets, apertures, etc.)
 */
bool
gerber_parse_file_segment (int levelOfRecursion, gerbv_image_t *image, 
			   gerb_state_t *state,	std::vector<gerbv_net_t> *curr_net_list, 
			   gerbv_stats_t *stats, gerb_file_t *fd, 
			   const char *directoryPath)
{
    int read, coord, polygonPoints=0;
    std::size_t len = 0;
    gerbv_net_t *curr_net = nullptr;	/* cursor: last net appended to *curr_net_list */
    double x_scale = 0.0, y_scale = 0.0;
    double delta_cp_x = 0.0, delta_cp_y = 0.0;
    double aperture_sizeX, aperture_sizeY;
    double scale;
    bool foundEOF = false;
    gerbv_render_size_t boundingBoxNew = {HUGE_VAL,-HUGE_VAL,HUGE_VAL,-HUGE_VAL},
			boundingBox = boundingBoxNew;
    std::vector<gerbv_error_list_t> &error_list = stats->error_list;
    long int line_num = 1;

    while ((read = fd->get()) != EOF) {
        /* figure out the scale, since we need to normalize 
	   all dimensions to inches */
        if (state->state->unit == GERBV_UNIT_MM)
            scale = 25.4;
        else
            scale = 1.0;
	switch (static_cast<char>(read & 0xff)) {
	case 'G':
	    DPRINTF("... Found G code at line {}", line_num);
	    parse_G_code(fd, state, image, &line_num);
	    break;
	case 'D':
	    DPRINTF("... Found D code at line {}", line_num);
	    parse_D_code(fd, state, image, &line_num);
	    break;
	case 'M':
	    DPRINTF("... Found M code at line {}", line_num);

	    switch(parse_M_code(fd, image, &line_num)) {
	    case 1 :
	    case 2 :
	    case 3 :
		foundEOF = true;
		break;
	    default:
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Unknown M code found at line %ld in file \"%s\""),
			line_num, fd->name().c_str());
	    } /* switch(parse_M_code) */
	    break;
	case 'X':
	    stats->X++;
	    coord = fd->read_int(&len);
	    if (image->format)
		    add_trailing_zeros_if_omitted(&coord,
			    image->format->x_int + image->format->x_dec - static_cast<int>(len),
			    image->format.get());
	    DPRINTF("... Found X code {} at line {}", coord, line_num);
	    if (image->format
	    &&  image->format->coordinate==GERBV_COORDINATE_INCREMENTAL)
	        state->curr_x += coord;
	    else
	        state->curr_x = coord;

	    state->changed = 1;
	    break;

	case 'Y':
	    stats->Y++;
	    coord = fd->read_int(&len);
	    if (image->format)
		    add_trailing_zeros_if_omitted(&coord,
			    image->format->y_int + image->format->y_dec - static_cast<int>(len),
			    image->format.get());
	    DPRINTF("... Found Y code {} at line {}", coord, line_num);
	    if (image->format
	    &&  image->format->coordinate==GERBV_COORDINATE_INCREMENTAL)
	        state->curr_y += coord;
	    else
	        state->curr_y = coord;

	    state->changed = 1;
	    break;

	case 'I':
	    stats->I++;
	    coord = fd->read_int(&len);
	    if (image->format)
		    add_trailing_zeros_if_omitted(&coord,
			    image->format->x_int + image->format->x_dec - static_cast<int>(len),
			    image->format.get());
	    DPRINTF("... Found I code {} at line {}", coord, line_num);
	    state->delta_cp_x = coord;
	    state->changed = 1;
	    break;

	case 'J':
	    stats->J++;
	    coord = fd->read_int(&len);
	    if (image->format)
		    add_trailing_zeros_if_omitted(&coord,
			    image->format->y_int + image->format->y_dec - static_cast<int>(len),
			    image->format.get());
	    DPRINTF("... Found J code {} at line {}", coord, line_num);
	    state->delta_cp_y = coord;
	    state->changed = 1;
	    break;

	case '%':
	    DPRINTF("... Found % code at line {}", line_num);
	    while (1) {
	    	parse_rs274x(levelOfRecursion, fd, image, state, curr_net_list,
				stats, directoryPath, &line_num);

		/* Handle aperture block open/close transitions */
		if ((state->in_block) && (state->saved_curr_net_list == nullptr)) {
		    /* Just entered a block — redirect to the block net list */
		    state->saved_curr_net_list = curr_net_list;
		    curr_net_list = &state->block_netlist;
		} else if ((!state->in_block) && (state->saved_curr_net_list != nullptr)) {
		    /* Just closed a block — restore the main net list */
		    curr_net_list = state->saved_curr_net_list;
		    state->saved_curr_net_list = nullptr;
		}

	    	/* advance past any whitespace here */
		int c;
		while (1) {
		    c = fd->get();

		    switch (c) {
		    case '\0': case '\t': case ' ':

			continue;

		    case '\n':
			line_num++;

			/* Get <CR> char, if any, from <LF><CR> pair */
			read = fd->get();
			if (read != '\r' && read != EOF)
			    fd->unget();

			continue;

		    case '\r':
			line_num++;

			/* Get <LF> char, if any, from <CR><LF> pair */
			read = fd->get();
			if (read != '\n' && read != EOF)
			    fd->unget();

			continue;
		    }

		    break; /* break while(1) */
		};

		if(c == EOF || c == '%')
		    break;

		/* Loop again to catch multiple blocks on the same line
		 * (separated by * char) */
		fd->unget();
	    }
	    break;
	case '*':  
	    DPRINTF("... Found * code at line {}", line_num);
	    stats->star++;
	    if (state->changed == 0) break;
	    state->changed = 0;
	    
	    /* don't even bother saving the net if the aperture state is GERBV_APERTURE_STATE_OFF and we
	       aren't starting a polygon fill (where we need it to get to the start point) */
	    if ((state->aperture_state == GERBV_APERTURE_STATE_OFF)&&(!state->in_parea_fill)&&
	    		(state->interpolation != GERBV_INTERPOLATION_PAREA_START)) {
		/* save the coordinate so the next net can use it for a start point */
		state->prev_x = state->curr_x;
		state->prev_y = state->curr_y;
		break;
	    }
	    curr_net = &gerbv_netlist_append (*curr_net_list, state->layer,
		    state->state, image->layers.front().get(), image->states.front().get());
	    /*
	     * Scale to given coordinate format
	     * XXX only "omit leading zeros".
	     */
	    if (image && image->format ){
		x_scale = pow(10.0, static_cast<double>(image->format->x_dec));
		y_scale = pow(10.0, static_cast<double>(image->format->y_dec));
	    }
	    x_scale *= scale;
	    y_scale *= scale;
	    curr_net->start_x = static_cast<double>(state->prev_x) / x_scale;
	    curr_net->start_y = static_cast<double>(state->prev_y) / y_scale;
	    curr_net->stop_x = static_cast<double>(state->curr_x) / x_scale;
	    curr_net->stop_y = static_cast<double>(state->curr_y) / y_scale;
	    delta_cp_x = static_cast<double>(state->delta_cp_x) / x_scale;
	    delta_cp_y = static_cast<double>(state->delta_cp_y) / y_scale;

	    switch (state->interpolation) {
	    case GERBV_INTERPOLATION_CW_CIRCULAR :
	    case GERBV_INTERPOLATION_CCW_CIRCULAR : {
		int cw = (state->interpolation == GERBV_INTERPOLATION_CW_CIRCULAR);

		curr_net->cirseg = gerbv_cirseg_t{};
		if (state->mq_on) {
		    calc_cirseg_mq(curr_net, cw, delta_cp_x, delta_cp_y);
		} else {
		    calc_cirseg_sq(curr_net, cw, delta_cp_x, delta_cp_y);

		    /*
		     * In single quadrant circular interpolation Ix and Jy
		     * incremental distance must be unsigned.
		     */
		    if (delta_cp_x < 0 || delta_cp_y < 0) {
			gerbv_stats_printf(error_list,
				GERBV_MESSAGE_ERROR, -1, 
				_("Signed incremental distance IxJy "
				    "in single quadrant %s circular "
				    "interpolation %s at line %ld "
				    "in file \"%s\""),
				cw? _("CW"): _("CCW"), cw? "G02": "G03",
				line_num, fd->name().c_str());
		    }

		}
		break;
	    }
	    case GERBV_INTERPOLATION_PAREA_START :
		/* 
		 * To be able to get back and fill in number of polygon corners
		 */
		state->parea_start_list = curr_net_list;
		state->parea_start_index = curr_net_list->size() - 1;
		state->in_parea_fill = 1;
		polygonPoints = 0;
		boundingBox = boundingBoxNew;
		break;
	    case GERBV_INTERPOLATION_PAREA_END :
		/* save the calculated bounding box to the master node */
		if (state->parea_start_list != nullptr) {
		    (*state->parea_start_list)[state->parea_start_index].boundingBox = boundingBox;
		} else {
		    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			    _("End of polygon without start "
			"at line %ld in file \"%s\""),
			    line_num, fd->name().c_str());
		}

		/* close out the polygon */
		state->parea_start_list = nullptr;
		state->in_parea_fill = 0;
		polygonPoints = 0;
		break;
	    default :
		break;
	    }  /* switch(state->interpolation) */

	    /* 
	     * Count number of points in Polygon Area 
	     */
	    if (state->in_parea_fill && state->parea_start_list) {
		/* 
		 * "...all lines drawn with D01 are considered edges of the
		 * polygon. D02 closes and fills the polygon."
		 * p.49 rs274xrevd_e.pdf
		 * D02 -> state->aperture_state == GERBV_APERTURE_STATE_OFF
		 */
		 
		 /* UPDATE: only end the polygon during a D02 call if we've already
		    drawn a polygon edge (with D01) */
		   
		if (state->aperture_state == GERBV_APERTURE_STATE_OFF
		&&  state->interpolation  != GERBV_INTERPOLATION_PAREA_START
		&&  polygonPoints > 0) {
		    curr_net->interpolation = GERBV_INTERPOLATION_PAREA_END;
		    curr_net = &gerbv_netlist_append (*curr_net_list, state->layer,
			    state->state, image->layers.front().get(), image->states.front().get());
		    curr_net->interpolation = GERBV_INTERPOLATION_PAREA_START;
		    (*state->parea_start_list)[state->parea_start_index].boundingBox = boundingBox;
		    state->parea_start_list = curr_net_list;
		    state->parea_start_index = curr_net_list->size() - 1;
		    polygonPoints = 0;
		    curr_net = &gerbv_netlist_append (*curr_net_list, state->layer,
			    state->state, image->layers.front().get(), image->states.front().get());
		    curr_net->start_x = static_cast<double>(state->prev_x) / x_scale;
		    curr_net->start_y = static_cast<double>(state->prev_y) / y_scale;
		    curr_net->stop_x = static_cast<double>(state->curr_x) / x_scale;
		    curr_net->stop_y = static_cast<double>(state->curr_y) / y_scale;
		    boundingBox = boundingBoxNew;
		}
		else if (state->interpolation != GERBV_INTERPOLATION_PAREA_START)
		    polygonPoints++;
		
	    }  /* if (state->in_parea_fill && state->parea_start_list) */
	    
	    curr_net->interpolation = state->interpolation;

	    /* 
	     * Override circular interpolation if no center was given.
	     * This should be a safe hack, since a good file should always 
	     * include I or J.  And even if the radius is zero, the endpoint 
	     * should be the same as the start point, creating no line 
	     */
	    if (((state->interpolation == GERBV_INTERPOLATION_CW_CIRCULAR) || 
		 (state->interpolation == GERBV_INTERPOLATION_CCW_CIRCULAR)) && 
		((state->delta_cp_x == 0.0) && (state->delta_cp_y == 0.0)))
		curr_net->interpolation = GERBV_INTERPOLATION_LINEARx1;
	    
	    /*
	     * If we detected the end of Polygon Area Fill we go back to
	     * the interpolation we had before that.
	     * Also if we detected any of the quadrant flags, since some
	     * gerbers don't reset the interpolation (EagleCad again).
	     */
	    if ((state->interpolation == GERBV_INTERPOLATION_PAREA_START
	    ||   state->interpolation == GERBV_INTERPOLATION_PAREA_END)
	    && state->prev_interpolation != GERBV_INTERPOLATION_PAREA_END) {
		state->interpolation = state->prev_interpolation;
	    }

	    /*
	     * Save layer polarity and unit
	     */
	    curr_net->layer = state->layer;  
	    
	    state->delta_cp_x = 0.0;
	    state->delta_cp_y = 0.0;
	    curr_net->aperture = state->curr_aperture;
	    curr_net->aperture_state = state->aperture_state;

	    /*
	     * For next round we save the current position as
	     * the previous position
	     */
	    state->prev_x = state->curr_x;
	    state->prev_y = state->curr_y;

	    /*
	     * If we have an aperture defined at the moment we find 
	     * min and max of image with compensation for mm.
	     */
	    if ((curr_net->aperture == 0) && !state->in_parea_fill) 
		break;
	    
	    /* only update the min/max values and aperture stats if we are drawing */
	    if ((curr_net->aperture_state != GERBV_APERTURE_STATE_OFF)&&
	    		(curr_net->interpolation != GERBV_INTERPOLATION_PAREA_START)){
		double repeat_off_X = 0.0, repeat_off_Y = 0.0;

		/* Update stats with current aperture number if not in polygon */
		if (!state->in_parea_fill) {
			DPRINTF("     In {}, adding 1 to D_list ...",
					__func__);
			int retcode = gerbv_stats_increment_D_list_count(
				stats->D_code_list, curr_net->aperture,
				1, error_list);
			if (retcode == -1) {
			    gerbv_stats_printf(error_list,
				    GERBV_MESSAGE_ERROR, -1,
				    _("Found undefined D code D%02d "
					"at line %ld in file \"%s\""),
				    curr_net->aperture, line_num, fd->name().c_str());
			    stats->D_unknown++;
			}
		}

		/*
		 * If step_and_repeat (%SR%) is used, check min_x,max_y etc for
		 * the ends of the step_and_repeat lattice. This goes wrong in 
		 * the case of negative dist_X or dist_Y, in which case we 
		 * should compare against the startpoints of the lines, not 
		 * the stoppoints, but that seems an uncommon case (and the 
		 * error isn't very big any way).
		 */
		repeat_off_X = (state->layer->stepAndRepeat.X - 1) *
		    state->layer->stepAndRepeat.dist_X;
		repeat_off_Y = (state->layer->stepAndRepeat.Y - 1) *
		    state->layer->stepAndRepeat.dist_Y;
		
		cairo_matrix_init (&currentMatrix, 1, 0, 0, 1, 0, 0);
		/* offset image */
		cairo_matrix_translate (&currentMatrix, image->info.offsetA, 
					image->info.offsetB);
		/* do image rotation */
		cairo_matrix_rotate (&currentMatrix, image->info.imageRotation);
		/* it's a new layer, so recalculate the new transformation 
		 * matrix for it */
		/* do any rotations */
		cairo_matrix_rotate (&currentMatrix, state->layer->rotation);
			
		/* calculate current layer and state transformation matrices */
		/* apply scale factor */
		cairo_matrix_scale (&currentMatrix, state->state->scaleA, 
				    state->state->scaleB);
		/* apply offset */
		cairo_matrix_translate (&currentMatrix, state->state->offsetA,
					state->state->offsetB);
		/* apply mirror */
		switch (state->state->mirrorState) {
		case GERBV_MIRROR_STATE_FLIPA:
		    cairo_matrix_scale (&currentMatrix, -1, 1);
		    break;
		case GERBV_MIRROR_STATE_FLIPB:
		    cairo_matrix_scale (&currentMatrix, 1, -1);
		    break;
		case GERBV_MIRROR_STATE_FLIPAB:
		    cairo_matrix_scale (&currentMatrix, -1, -1);
		    break;
		default:
		    break;
		}
		/* finally, apply axis select */
		if (state->state->axisSelect == GERBV_AXIS_SELECT_SWAPAB) {
		    /* we do this by rotating 270 (counterclockwise, then 
		     *  mirroring the Y axis 
		     */
		    cairo_matrix_rotate (&currentMatrix, std::numbers::pi + (std::numbers::pi/2));
		    cairo_matrix_scale (&currentMatrix, 1, -1);
		}
		/* if it's a macro, step through all the primitive components
		   and calculate the true bounding box */
		if ((image->aperture[curr_net->aperture] != nullptr) &&
		    (image->aperture[curr_net->aperture]->type == GERBV_APTYPE_MACRO)) {
		    for (const gerbv_simplified_amacro_t &ls :
			    image->aperture[curr_net->aperture]->simplified) {
			double offsetx = 0, offsety = 0, widthx = 0, widthy = 0;
			bool calculatedAlready = false;
			
			if (ls.type == GERBV_APTYPE_MACRO_CIRCLE) {
			    offsetx=ls.parameter[CIRCLE_CENTER_X];
			    offsety=ls.parameter[CIRCLE_CENTER_Y];
			    gerbv_rotate_coord(&offsetx, &offsety,
				DEG2RAD(ls.parameter[CIRCLE_ROTATION]));
			    widthx=widthy=ls.parameter[CIRCLE_DIAMETER];
			} else if (ls.type == GERBV_APTYPE_MACRO_OUTLINE) {
			    int pointCounter,numberOfPoints;
			    double rotation = DEG2RAD(ls.parameter[
				OUTLINE_ROTATION_IDX(ls.parameter)]);
			    numberOfPoints = ls.parameter[OUTLINE_NUMBER_OF_POINTS] + 1;

			    for (pointCounter = 0; pointCounter < numberOfPoints; pointCounter++) {
				double px = ls.parameter[OUTLINE_X_IDX_OF_POINT(pointCounter)];
				double py = ls.parameter[OUTLINE_Y_IDX_OF_POINT(pointCounter)];
				gerbv_rotate_coord(&px, &py, rotation);
				gerber_update_min_and_max (&boundingBox,
							   curr_net->stop_x + px,
							   curr_net->stop_y + py,
							   0,0,0,0);
			    }
			    calculatedAlready = true;
			} else if (ls.type == GERBV_APTYPE_MACRO_POLYGON) {
			    offsetx = ls.parameter[POLYGON_CENTER_X];
			    offsety = ls.parameter[POLYGON_CENTER_Y];
			    gerbv_rotate_coord(&offsetx, &offsety,
				DEG2RAD(ls.parameter[POLYGON_ROTATION]));
			    widthx = widthy = ls.parameter[POLYGON_DIAMETER];
			} else if (ls.type == GERBV_APTYPE_MACRO_MOIRE) {
			    offsetx = ls.parameter[MOIRE_CENTER_X];
			    offsety = ls.parameter[MOIRE_CENTER_Y];
			    gerbv_rotate_coord(&offsetx, &offsety,
				DEG2RAD(ls.parameter[MOIRE_ROTATION]));
			    widthx = widthy = ls.parameter[MOIRE_OUTSIDE_DIAMETER];
			} else if (ls.type == GERBV_APTYPE_MACRO_THERMAL) {
			    offsetx = ls.parameter[THERMAL_CENTER_X];
			    offsety = ls.parameter[THERMAL_CENTER_Y];
			    gerbv_rotate_coord(&offsetx, &offsety,
				DEG2RAD(ls.parameter[THERMAL_ROTATION]));
			    widthx = widthy = ls.parameter[THERMAL_OUTSIDE_DIAMETER];
			} else if (ls.type == GERBV_APTYPE_MACRO_LINE20) {
			    double rotation = DEG2RAD(ls.parameter[LINE20_ROTATION]);
			    double sx = ls.parameter[LINE20_START_X];
			    double sy = ls.parameter[LINE20_START_Y];
			    double ex = ls.parameter[LINE20_END_X];
			    double ey = ls.parameter[LINE20_END_Y];
			    gerbv_rotate_coord(&sx, &sy, rotation);
			    gerbv_rotate_coord(&ex, &ey, rotation);
			    widthx = widthy = ls.parameter[LINE20_LINE_WIDTH];
			    gerber_update_min_and_max (&boundingBox,
						       curr_net->stop_x + sx,
						       curr_net->stop_y + sy,
						       widthx/2,widthx/2,widthy/2,widthy/2);
			    gerber_update_min_and_max (&boundingBox,
						       curr_net->stop_x + ex,
						       curr_net->stop_y + ey,
						       widthx/2,widthx/2,widthy/2,widthy/2);
			    calculatedAlready = true;
			} else if (ls.type == GERBV_APTYPE_MACRO_LINE21) {
			    double largestDimension = hypot(ls.parameter[LINE21_WIDTH],
							     ls.parameter[LINE21_HEIGHT]);
			    offsetx = ls.parameter[LINE21_CENTER_X];
			    offsety = ls.parameter[LINE21_CENTER_Y];
			    gerbv_rotate_coord(&offsetx, &offsety,
				DEG2RAD(ls.parameter[LINE21_ROTATION]));
			    widthx = widthy = largestDimension;
			} else if (ls.type == GERBV_APTYPE_MACRO_LINE22) {
			    double largestDimension = hypot(ls.parameter[LINE22_WIDTH],
							     ls.parameter[LINE22_HEIGHT]);

			    offsetx = ls.parameter[LINE22_LOWER_LEFT_X] +
	      			ls.parameter[LINE22_WIDTH]/2;
			    offsety = ls.parameter[LINE22_LOWER_LEFT_Y] +
	      			ls.parameter[LINE22_HEIGHT]/2;
			    gerbv_rotate_coord(&offsetx, &offsety,
				DEG2RAD(ls.parameter[LINE22_ROTATION]));
			    widthx = widthy=largestDimension;
			}
	      	
			if (!calculatedAlready) {
			    gerber_update_min_and_max (&boundingBox,
						       curr_net->stop_x + offsetx,
						       curr_net->stop_y + offsety, 
						       widthx/2,widthx/2,widthy/2,widthy/2);
			}
		    }
		} else {
		    if (image->aperture[curr_net->aperture] != nullptr) {
			aperture_sizeX = image->aperture[curr_net->aperture]->parameter[0];
			if ((image->aperture[curr_net->aperture]->type == GERBV_APTYPE_RECTANGLE) || (image->aperture[curr_net->aperture]->type == GERBV_APTYPE_OVAL)) {
				aperture_sizeY = image->aperture[curr_net->aperture]->parameter[1];
			}
			else
				aperture_sizeY = aperture_sizeX;
		    } else {
			/* this is usually for polygon fills, where the aperture width
			   is "zero" */
			aperture_sizeX = aperture_sizeY = 0;
		    }

		    /* if it's an arc path, use a special calc */

		    if ((curr_net->interpolation ==
					GERBV_INTERPOLATION_CW_CIRCULAR) ||
			(curr_net->interpolation ==
					GERBV_INTERPOLATION_CCW_CIRCULAR)) {
				calc_cirseg_bbox(&*curr_net->cirseg,
						aperture_sizeX, aperture_sizeY,
						&boundingBox);
		    } else {
			    /* check both the start and stop of the aperture points against
			       a running min/max counter */
			    /* Note: only check start coordinate if this isn't a flash, 
			       since the start point may be bogus if it is a flash */
			    if (curr_net->aperture_state != GERBV_APERTURE_STATE_FLASH) {
				gerber_update_min_and_max (&boundingBox,
							   curr_net->start_x, curr_net->start_y, 
							   aperture_sizeX/2,aperture_sizeX/2,
							   aperture_sizeY/2,aperture_sizeY/2);
			    }
			    gerber_update_min_and_max (&boundingBox,
						       curr_net->stop_x, curr_net->stop_y, 
						       aperture_sizeX/2,aperture_sizeX/2,
						       aperture_sizeY/2,aperture_sizeY/2);
		    }
					     
		}
		/* update the info bounding box with this latest bounding box */
		/* don't change the bounding box if the polarity is clear */
		if (state->layer->polarity != GERBV_POLARITY_CLEAR){
			gerber_update_image_min_max(&boundingBox, repeat_off_X, repeat_off_Y, image);
		}
		/* optionally update the knockout measurement box */
		if (knockoutMeasure) {
			if (boundingBox.left < knockoutLimitXmin)
				knockoutLimitXmin = boundingBox.left;
			if (boundingBox.right+repeat_off_X > knockoutLimitXmax)
				knockoutLimitXmax = boundingBox.right+repeat_off_X;
			if (boundingBox.bottom < knockoutLimitYmin)
				knockoutLimitYmin = boundingBox.bottom;
			if (boundingBox.top+repeat_off_Y > knockoutLimitYmax)
				knockoutLimitYmax = boundingBox.top+repeat_off_Y;
		}
		/* if we're not in a polygon fill, then update the object bounding box */
		if (!state->in_parea_fill) {
			curr_net->boundingBox = boundingBox;
			boundingBox = boundingBoxNew;
		}
	    }
	    break;

	case '\0': case '\t': case ' ':
	    break;

	case '\n':
	    line_num++;

	    /* Get <CR> char, if any, from <LF><CR> pair */
	    read = fd->get();
	    if (read != '\r' && read != EOF)
		    fd->unget();
	    break;

	case '\r':
	    line_num++;

	    /* Get <LF> char, if any, from <CR><LF> pair */
	    read = fd->get();
	    if (read != '\n' && read != EOF)
		    fd->unget();
	    break;

	default:
	    stats->unknown++;
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Found unknown character '%s' (0x%x) "
			"at line %ld in file \"%s\""),
		    gerbv_escape_char(read), read,
		    line_num, fd->name().c_str());
	}  /* switch((char) (read & 0xff)) */
    }
    return foundEOF;
}


/* ------------------------------------------------------------------ */
/*! This is a wrapper which gets called from top level.  It 
 *  does some initialization and pre-processing, and 
 *  then calls gerber_parse_file_segment
 *  which processes the actual file.  Then it does final 
 *  modifications to the image created.
 */
std::unique_ptr<gerbv_image_t>
parse_gerb(gerb_file_t &fd, const char *directoryPath)
{
    gerb_state_t *state = nullptr;
    gerbv_stats_t *stats;
    bool foundEOF = false;
    
    /* added by t.motylewski@bfad.de
     * many locales redefine "." as "," and so on,
     * so sscanf and strtod has problems when
     * reading files using %f format.
     * The guard restores the caller's LC_NUMERIC on return, so parsing
     * does not leave process-wide locale state mutated for the host. */
    const CLocaleGuard cLocaleGuard;

    /* 
     * Create new state.  This is used locally to keep track
     * of the photoplotter's state as the Gerber is read in.
     */
    state = new gerb_state_t{};

    /* 
     * Create new image.  This will be returned.
     */
    std::unique_ptr<gerbv_image_t> image = gerbv_create_image("RS274-X (Gerber) File");
    image->layertype = GERBV_LAYERTYPE_RS274X;

    stats = &image->gerbv_stats;

    /* set active layer and netstate to point to first default one created */
    state->layer = image->layers.front().get();
    state->state = image->states.front().get();

    /*
     * Start parsing
     */
    DPRINTF("In {}, starting to parse file...", __func__);
    foundEOF = gerber_parse_file_segment (1, image.get(), state, &image->netlist,
					  stats, &fd, directoryPath);

    if (!foundEOF) {
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("Missing Gerber EOF code in file \"%s\""), fd.name().c_str());
    }
    delete state;
    
    DPRINTF("               ... done parsing Gerber file");
    gerber_update_any_running_knockout_measurements ();
    gerber_calculate_final_justify_effects(image.get());

    return image;
} /* parse_gerb */


/* ------------------------------------------------------------------- */
/*! Read the next line of the file for file-type sniffing.
 *  Returns false at end of data.  The line is returned without its
 *  trailing '\n' (if any); a final line without a terminator is
 *  returned as-is, and an empty line is returned empty.
 */
static bool
read_sniff_line(gerb_file_t *fd, std::string &line)
{
    if (fd->pos() >= fd->datalen())
	return false;

    std::size_t start = fd->pos();
    line = fd->get_string('\n');
    if (fd->pos() > start) {
	fd->get();   /* consume the '\n' */
	return true;
    }

    /* No '\n' ahead: either an empty line ("\n"), or the last line of
     * the file runs to EOF without a terminator. */
    int c = fd->get();
    if (c == '\n')
	return true;
    fd->unget();
    while (fd->pos() < fd->datalen())
	line += static_cast<char>(fd->get());
    return true;
} /* read_sniff_line */


/* ------------------------------------------------------------------- */
/*! Checks for signs that this is a RS-274X file
 *  Returns true if it is, false if not.
 */
bool
gerber_is_rs274x_p(gerb_file_t *fd, bool *returnFoundBinary) 
{
    bool found_binary = false;
    bool found_ADD = false;
    bool found_percent_cmd = false;
    bool found_D0 = false;
    bool found_D2 = false;
    bool found_M0 = false;
    bool found_M2 = false;
    bool found_star = false;
    bool found_X = false;
    bool found_Y = false;
    std::string line;
    std::size_t pos;

    DPRINTF("{}({}, {})", __func__,
	    static_cast<const void *>(fd),
	    static_cast<const void *>(returnFoundBinary));
    fd->rewind();
    while (read_sniff_line(fd, line)) {
	DPRINTF("buf = \"{}\"", line.c_str());

	/* First look through the file for indications of its type by
	 * checking that file is not binary (non-printing chars and white
	 * spaces)
	 */
	for (char c : line) {
	    if (!isprint(static_cast<int>(c)) && (c != '\r') &&
		(c != '\n') && (c != '\t')) {
		found_binary = true;
		DPRINTF("found_binary ({})", static_cast<int>(c));
	    }
	}
	if (line.find("%ADD") != std::string::npos) {
	    found_ADD = true;
	    DPRINTF("found_ADD");
	}
	if (line.find("%FS") != std::string::npos ||
	    line.find("%MO") != std::string::npos ||
	    line.find("%LP") != std::string::npos ||
	    line.find("%AM") != std::string::npos) {
	    found_percent_cmd = true;
	    DPRINTF("found_percent_cmd");
	}
	if (line.find("D00") != std::string::npos || line.find("D0") != std::string::npos) {
	    found_D0 = true;
	    DPRINTF("found_D0");
	}
	if (line.find("D02") != std::string::npos || line.find("D2") != std::string::npos) {
	    found_D2 = true;
	    DPRINTF("found_D2");
	}
	if (line.find("M00") != std::string::npos || line.find("M0") != std::string::npos) {
	    found_M0 = true;
	    DPRINTF("found_M0");
	}
	if (line.find("M02") != std::string::npos || line.find("M2") != std::string::npos) {
	    found_M2 = true;
	    DPRINTF("found_M2");
	}
	if (line.find("*") != std::string::npos) {
	    found_star = true;
	    DPRINTF("found_star");
	}
	/* look for X<number> or Y<number> */
	pos = line.find('X');
	if (pos != std::string::npos) {
	    if (isdigit(static_cast<int>(line[pos + 1]))) { /* grab char after X */
		found_X = true;
		DPRINTF("found_X");
	    }
	}
	pos = line.find('Y');
	if (pos != std::string::npos) {
	    if (isdigit(static_cast<int>(line[pos + 1]))) { /* grab char after Y */
		found_Y = true;
		DPRINTF("found_Y");
	    }
	}
    }
    fd->rewind();
   
    *returnFoundBinary = found_binary;

    /* Now form logical expression determining if the file is RS-274X */
    if ((found_D0 || found_D2 || found_M0 || found_M2) &&
	(found_ADD || found_percent_cmd) && found_star && (found_X || found_Y))
	return true;

    
    return false;

} /* gerber_is_rs274x */


/* ------------------------------------------------------------------- */
/*! Checks for signs that this is a RS-274D file
 *  Returns true if it is, false if not.
 */
bool
gerber_is_rs274d_p(gerb_file_t *fd) 
{
    bool found_binary = false;
    bool found_ADD = false;
    bool found_D0 = false;
    bool found_D2 = false;
    bool found_M0 = false;
    bool found_M2 = false;
    bool found_star = false;
    bool found_X = false;
    bool found_Y = false;
    std::string line;
    std::size_t pos;

    fd->rewind();
    while (read_sniff_line(fd, line)) {
	/* First look through the file for indications of its type */

	/* check that file is not binary (non-printing chars */
	for (char c : line) {
	    if (!isprint(static_cast<int>(c)) && (c != '\r') &&
		(c != '\n') && (c != '\t')) {
		found_binary = true;
	    }
	}

	if (line.find("%ADD") != std::string::npos) {
	    found_ADD = true;
	}
	if (line.find("D00") != std::string::npos || line.find("D0") != std::string::npos) {
	    found_D0 = true;
	}
	if (line.find("D02") != std::string::npos || line.find("D2") != std::string::npos) {
	    found_D2 = true;
	}
	if (line.find("M00") != std::string::npos || line.find("M0") != std::string::npos) {
	    found_M0 = true;
	}
	if (line.find("M02") != std::string::npos || line.find("M2") != std::string::npos) {
	    found_M2 = true;
	}
	if (line.find("*") != std::string::npos) {
	    found_star = true;
	}
	/* look for X<number> or Y<number> */
	pos = line.find('X');
	if (pos != std::string::npos) {
	    /* grab char after X */
	    if (isdigit(static_cast<int>(line[pos + 1]))) {
		found_X = true;
	    }
	}
	pos = line.find('Y');
	if (pos != std::string::npos) {
	    /* grab char after Y */
	    if (isdigit(static_cast<int>(line[pos + 1]))) {
		found_Y = true;
	    }
	}
    }
    fd->rewind();

    /* Now form logical expression determining if the file is RS-274D */
    if ((found_D0 || found_D2 || found_M0 || found_M2) && 
	!found_ADD && found_star && (found_X || found_Y) && 
	!found_binary) 
	return true;

    return false;

} /* gerber_is_rs274d */


/* ------------------------------------------------------------------- */
/*! This function reads a G number and updates the current
 *  state.  It also updates the G stats counters
 */
static void 
parse_G_code(gerb_file_t *fd, gerb_state_t *state,
		gerbv_image_t *image, long int *line_num_p)
{
    int  op_int;
    gerbv_format_t *format = image->format.get();
    gerbv_stats_t *stats = &image->gerbv_stats;
    std::vector<gerbv_error_list_t> &error_list = stats->error_list;
    int c;

    op_int=fd->read_int(nullptr);

    /* Emphasize text with new line '\n' in the beginning */
    DPRINTF("\n     Found G{:02} at line {} ({})",
		    op_int, *line_num_p, gerber_g_code_name(op_int));
    
    switch(op_int) {
    case 0:  /* Move */
	/* Is this doing anything really? */
	stats->G0++;
	break;
    case 1:  /* Linear Interpolation (1X scale) */
	state->interpolation = GERBV_INTERPOLATION_LINEARx1;
	stats->G1++;
	break;
    case 2:  /* Clockwise Linear Interpolation */
	state->interpolation = GERBV_INTERPOLATION_CW_CIRCULAR;
	stats->G2++;
	break;
    case 3:  /* Counter Clockwise Linear Interpolation */
	state->interpolation = GERBV_INTERPOLATION_CCW_CIRCULAR;
	stats->G3++;
	break;
    case 4:  /* Ignore Data Block */
	/* Don't do anything, just read 'til * */
	do {
	    c = fd->get();
            if (c == '\r' || c == '\n') {
                gerbv_stats_printf(error_list, GERBV_MESSAGE_WARNING, -1,
                                   _("Found newline while parsing "
                                     "G04 code at line %ld in file \"%s\", "
                                     "maybe you forgot a \"*\"?"),
                                   *line_num_p, fd->name().c_str());
            }
	}
	while (c != EOF && c != '*');

	stats->G4++;
	break;
    case 10: /* Linear Interpolation (10X scale) */
	state->interpolation = GERBV_INTERPOLATION_LINEARx10;
	stats->G10++;
	break;
    case 11: /* Linear Interpolation (0.1X scale) */
	state->interpolation = GERBV_INTERPOLATION_LINEARx01;
	stats->G11++;
	break;
    case 12: /* Linear Interpolation (0.01X scale) */
	state->interpolation = GERBV_INTERPOLATION_LINEARx001;
	stats->G12++;
	break;
    case 36: /* Turn on Polygon Area Fill */
	state->prev_interpolation = state->interpolation;
	state->interpolation = GERBV_INTERPOLATION_PAREA_START;
	state->changed = 1;
	stats->G36++;
	break;
    case 37: /* Turn off Polygon Area Fill */
	state->interpolation = GERBV_INTERPOLATION_PAREA_END;
	state->changed = 1;
	stats->G37++;
	break;
    case 54: /* Tool prepare */
	/* XXX Maybe uneccesary??? */
	if (fd->get() == 'D') {
	    int a = fd->read_int(nullptr);
	    if ((a >= 0) && (a < APERTURE_MAX)) {
		state->curr_aperture = a;
	    } else { 
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1, 
			_("Found aperture D%02d out of bounds while parsing "
			    "G code at line %ld in file \"%s\""),
			a, *line_num_p, fd->name().c_str());
	    }
	} else {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Found unexpected code after G54 "
			"at line %ld in file \"%s\""),
		    *line_num_p, fd->name().c_str());
/* TODO: insert error count here */
	}
	stats->G54++;
	break;
    case 55: /* Prepare for flash */
	stats->G55++;
	break;
    case 70: /* Specify inches */
	state->state = gerbv_image_return_new_netstate (image->states, state->state);
	state->state->unit = GERBV_UNIT_INCH;
	stats->G70++;
	break;
    case 71: /* Specify millimeters */
	state->state = gerbv_image_return_new_netstate (image->states, state->state);
	state->state->unit = GERBV_UNIT_MM;
	stats->G71++;
	break;
    case 74: /* Disable 360 circular interpolation */
	state->mq_on = 0;
	stats->G74++;
	break;
    case 75: /* Enable 360 circular interpolation */
	state->mq_on = 1;
	stats->G75++;
	break;
    case 90: /* Specify absolut format */
	if (format) format->coordinate = GERBV_COORDINATE_ABSOLUTE;
	stats->G90++;
	break;
    case 91: /* Specify incremental format */
	if (format) format->coordinate = GERBV_COORDINATE_INCREMENTAL;
	stats->G91++;
	break;
    default:
	gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		_("Encountered unknown G code G%02d "
		    "at line %ld in file \"%s\""),
		op_int, *line_num_p, fd->name().c_str());
	gerbv_stats_printf(error_list, GERBV_MESSAGE_WARNING, -1,
		_("Ignoring unknown G code G%02d"), op_int);
	stats->G_unknown++;
/* TODO: insert error count here */

	break;
    }
    
    return;
} /* parse_G_code */


/* ------------------------------------------------------------------ */
/*! This function reads the numeric value of a D code and updates the 
 *  state.  It also updates the D stats counters
 */
static void 
parse_D_code(gerb_file_t *fd, gerb_state_t *state,
		gerbv_image_t *image, long int *line_num_p)
{
    int a;
    gerbv_stats_t *stats = &image->gerbv_stats;
    std::vector<gerbv_error_list_t> &error_list = stats->error_list;

    a = fd->read_int(nullptr);
    DPRINTF("     Found D{:02} code at line {}", a, *line_num_p);

    switch(a) {
    case 0 : /* Invalid code */
        gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		_("Found invalid D00 code at line %ld in file \"%s\""),
		*line_num_p, fd->name().c_str());
        stats->D_error++;
	break;
    case 1 : /* Exposure on */
	state->aperture_state = GERBV_APERTURE_STATE_ON;
	state->changed = 1;
	stats->D1++;
	break;
    case 2 : /* Exposure off */
	state->aperture_state = GERBV_APERTURE_STATE_OFF;
	state->changed = 1;
	stats->D2++;
	break;
    case 3 : /* Flash aperture */
	state->aperture_state = GERBV_APERTURE_STATE_FLASH;
	state->changed = 1;
	stats->D3++;
	break;
    default: /* Aperture in use */
	if ((a >= 0) && (a < APERTURE_MAX)) {
	    state->curr_aperture = a;
	    
	} else {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Found out of bounds aperture D%02d "
			"at line %ld in file \"%s\""),
		    a, *line_num_p, fd->name().c_str());
	    stats->D_error++;
	}
	state->changed = 0;
	break;
    }
    
    return;
} /* parse_D_code */


/* ------------------------------------------------------------------ */
static int
parse_M_code(gerb_file_t *fd, gerbv_image_t *image, long int *line_num_p)
{
    int op_int;
    gerbv_stats_t *stats = &image->gerbv_stats;
    
    op_int=fd->read_int(nullptr);
    
    switch (op_int) {
    case 0:  /* Program stop */
	stats->M0++;
	return 1;
    case 1:  /* Optional stop */
	stats->M1++;
	return 2;
    case 2:  /* End of program */
	stats->M2++;
	return 3;
    default:
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_ERROR, -1,
		_("Encountered unknown M%02d code at line %ld in file \"%s\""),
		op_int, *line_num_p, fd->name().c_str());
	gerbv_stats_printf(stats->error_list, GERBV_MESSAGE_WARNING, -1,
		_("Ignoring unknown M%02d code"), op_int);
	stats->M_unknown++;
    }
    return 0;
} /* parse_M_code */

/* ------------------------------------------------------------------ */
static void 
parse_rs274x(int levelOfRecursion, gerb_file_t *fd, gerbv_image_t *image, 
	     gerb_state_t *state, std::vector<gerbv_net_t> *curr_net_list, gerbv_stats_t *stats, 
	     const char *directoryPath, long int *line_num_p)
{
    int op[2];
    char str[3];
    int tmp;
    int ano;
    double scale = 1.0;
    std::vector<gerbv_error_list_t> &error_list = stats->error_list;
    
    if (state->state->unit == GERBV_UNIT_MM)
    	scale = 25.4;
    
    op[0] = fd->get();
    op[1] = fd->get();
    
    if (op[0] == EOF || op[1] == EOF)
	gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		_("Unexpected EOF found in file \"%s\""), fd->name().c_str());

    switch (a2i(op[0], op[1])){

    case a2i('A','B'): /* Aperture Block */
	op[0] = fd->get();
	if (op[0] == 'D') {
	    /* %ABD<code>*% — open block definition */
	    int ap_num = 0;
	    int c;
	    while (((c = fd->get()) != EOF) && (c != '*')) {
		if ((c >= '0') && (c <= '9')) {
		    /* Guard against signed overflow on absurd digit strings;
		     * anything that large is out of range for the check below. */
		    if (ap_num > (INT_MAX - 9) / 10)
			ap_num = INT_MAX;
		    else
			ap_num = ap_num * 10 + (c - '0');
		}
	    }
	    if (state->in_block) {
		/* Reject nested %ABD*% — the parser keeps a single
		 * (block_aperture_num, block_netlist, saved_curr_net_list)
		 * triple, not a stack. Silently overwriting it would
		 * leak the outer block's net pointer and route the
		 * inner block's flashes into the outer's net list. The
		 * Gerber X2 spec permits nesting, but real-world
		 * generators don't emit it; if a file ever needs it
		 * we'll grow this into a stack. The outer block is
		 * preserved; the inner definition is dropped (`ap_num`
		 * never gets allocated as an aperture). */
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Nested %%AB%% aperture block (D%d inside D%d) "
			    "is not supported at line %ld in file \"%s\" — "
			    "inner block dropped"),
			ap_num, state->block_aperture_num,
			*line_num_p, fd->name().c_str());
	    } else if ((ap_num < APERTURE_MIN) || (ap_num >= APERTURE_MAX)) {
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Aperture block D-code %d out of range "
			    "at line %ld in file \"%s\""),
			ap_num, *line_num_p, fd->name().c_str());
	    } else {
		state->in_block = true;
		state->block_aperture_num = ap_num;
		/* Allocate the aperture and set its type */
		image->aperture[ap_num] = std::make_unique<gerbv_aperture_t>();
		image->aperture[ap_num]->type = GERBV_APTYPE_BLOCK;
		image->aperture[ap_num]->parameter.resize(gerbv_aperture_parameter_min_slots(GERBV_APTYPE_BLOCK));
		/* Register in stats so D-code usage tracking works */
		double stats_parameter[5];
		stats_aperture_parameter_snapshot(image->aperture[ap_num]->parameter,
				stats_parameter);
		gerbv_stats_add_aperture(stats->aperture_list,
					-1, ap_num,
					GERBV_APTYPE_BLOCK,
					stats_parameter);
		gerbv_stats_add_to_D_list(stats->D_code_list, ap_num);
		/* Start with an empty block net list; the parser passes
		 * state->layer/state->state explicitly for every net, so no
		 * seed node is needed. */
		state->block_netlist.clear();
	    }
	} else {
	    /* %AB*% — close block definition */
	    fd->unget();
	    if (state->in_block) {
		image->aperture[state->block_aperture_num]->block_netlist =
			std::move(state->block_netlist);
		state->in_block = false;
		state->block_netlist.clear();
	    }
	}
	break;

	/*
	 * Directive parameters
	 */
    case a2i('A','S'): /* Axis Select */
	op[0] = fd->get();
	op[1] = fd->get();
	state->state = gerbv_image_return_new_netstate (image->states, state->state);
	
	if (op[0] == EOF || op[1] == EOF)
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Unexpected EOF found in file \"%s\""), fd->name().c_str());
	
	if (((op[0] == 'A') && (op[1] == 'Y')) ||
	    ((op[0] == 'B') && (op[1] == 'X'))) {
	    state->state->axisSelect = GERBV_AXIS_SELECT_SWAPAB;
	} else {
	    state->state->axisSelect = GERBV_AXIS_SELECT_NOSELECT;
	}

	op[0] = fd->get();
	op[1] = fd->get();
	
	if (op[0] == EOF || op[1] == EOF)
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Unexpected EOF found in file \"%s\""), fd->name().c_str());

	if (((op[0] == 'A') && (op[1] == 'Y')) ||
	    ((op[0] == 'B') && (op[1] == 'X'))) {
	    state->state->axisSelect = GERBV_AXIS_SELECT_SWAPAB;
	} else {
	    state->state->axisSelect = GERBV_AXIS_SELECT_NOSELECT;
	}
	break;

    case a2i('F','S'): /* Format Statement */
	image->format = std::make_unique<gerbv_format_t>();
	
	switch (fd->get()) {
	case 'L':
	    image->format->omit_zeros = GERBV_OMIT_ZEROS_LEADING;
	    break;
	case 'T':
	    image->format->omit_zeros = GERBV_OMIT_ZEROS_TRAILING;
	    break;
	case 'D':
	    image->format->omit_zeros = GERBV_OMIT_ZEROS_EXPLICIT;
	    break;
	default:
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("EagleCad bug detected: Undefined handling of zeros "
			"in format code at line %ld in file \"%s\""),
		    *line_num_p, fd->name().c_str());
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_WARNING, -1,
		    _("Defaulting to omitting leading zeros"));
	    fd->unget();
	    image->format->omit_zeros = GERBV_OMIT_ZEROS_LEADING;
	}
	
	switch (fd->get()) {
	case 'A':
	    image->format->coordinate = GERBV_COORDINATE_ABSOLUTE;
	    break;
	case 'I':
	    image->format->coordinate = GERBV_COORDINATE_INCREMENTAL;
	    break;
	default:
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Invalid coordinate type defined in format code "
			"at line %ld in file \"%s\""),
		    *line_num_p, fd->name().c_str());
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_WARNING, -1,
		    _("Defaulting to absolute coordinates"));
	    image->format->coordinate = GERBV_COORDINATE_ABSOLUTE;
	}
	op[0] = fd->get();
	while((op[0] != '*')&&(op[0] != EOF)) {
	    switch (op[0]) {
	    case 'N':
		op[0] = static_cast<char>(fd->get());
		image->format->lim_seqno = op[0] - '0';
		break;
	    case 'G':
		op[0] = static_cast<char>(fd->get());
		image->format->lim_gf = op[0] - '0';
		break;
	    case 'D':
		op[0] = static_cast<char>(fd->get());
		image->format->lim_pf = op[0] - '0';
		break;
	    case 'M':
		op[0] = static_cast<char>(fd->get());
		image->format->lim_mf = op[0] - '0';
		break;
	    case 'X' :
		op[0] = fd->get();
		if ((op[0] < '0') || (op[0] > '6')) {
		    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			    _("Illegal format size '%s' "
				"at line %ld in file \"%s\""),
			    gerbv_escape_char(op[0]),
			    *line_num_p, fd->name().c_str());
		}
		image->format->x_int = op[0] - '0';
		op[0] = fd->get();
		if ((op[0] < '0') || (op[0] > '6')) {
		    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			    _("Illegal format size '%s' "
				"at line %ld in file \"%s\""),
			    gerbv_escape_char(op[0]),
			    *line_num_p, fd->name().c_str());
		}
		image->format->x_dec = op[0] - '0';
		break;
	    case 'Y':
		op[0] = fd->get();
		if ((op[0] < '0') || (op[0] > '6')) {
		    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			    _("Illegal format size '%s' "
				"at line %ld in file \"%s\""),
			    gerbv_escape_char(op[0]),
			    *line_num_p, fd->name().c_str());
		}
		image->format->y_int = op[0] - '0';
		op[0] = fd->get();
		if ((op[0] < '0') || (op[0] > '6')) {
		    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			    _("Illegal format size '%s' "
			       "at line %ld in file \"%s\""),
			    gerbv_escape_char(op[0]),
			    *line_num_p, fd->name().c_str());
		}
		image->format->y_dec = op[0] - '0';
		break;
	    default :
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Illegal format statement '%s' "
			   "at line %ld in file \"%s\""),
			gerbv_escape_char(op[0]),
			*line_num_p, fd->name().c_str());
		gerbv_stats_printf(error_list, GERBV_MESSAGE_WARNING, -1,
			_("Ignoring invalid format statement"));
	    }
	    op[0] = fd->get();
	}
	break;
    case a2i('M','I'): /* Mirror Image */
	op[0] = fd->get();
	state->state = gerbv_image_return_new_netstate (image->states, state->state);
	
	while ((op[0] != '*')&&(op[0] != EOF)) {
            int readValue=0;
	    switch (op[0]) {
	    case 'A' :
		readValue = fd->read_int(nullptr);
		if (readValue == 1) {
		    if (state->state->mirrorState == GERBV_MIRROR_STATE_FLIPB)
			state->state->mirrorState=GERBV_MIRROR_STATE_FLIPAB;
		    else
			state->state->mirrorState=GERBV_MIRROR_STATE_FLIPA;
		}
		break;
	    case 'B' :
		readValue = fd->read_int(nullptr);
		if (readValue == 1) {
		    if (state->state->mirrorState == GERBV_MIRROR_STATE_FLIPA)
			state->state->mirrorState=GERBV_MIRROR_STATE_FLIPAB;
		    else
			state->state->mirrorState=GERBV_MIRROR_STATE_FLIPB;
		}
		break;
	    default :
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Wrong character '%s' in mirror "
			    "at line %ld in file \"%s\""),
			gerbv_escape_char(op[0]), *line_num_p, fd->name().c_str());
	    }
	    op[0] = fd->get();
	}
	break;  
    case a2i('M','O'): /* Mode of Units */
	op[0] = fd->get();
	op[1] = fd->get();
	
	if (op[0] == EOF || op[1] == EOF)
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Unexpected EOF found in file \"%s\""), fd->name().c_str());

	switch (a2i(op[0],op[1])) {
	case a2i('I','N'):
	    state->state = gerbv_image_return_new_netstate (image->states, state->state);
	    state->state->unit = GERBV_UNIT_INCH;
	    break;
	case a2i('M','M'):
	    state->state = gerbv_image_return_new_netstate (image->states, state->state);
	    state->state->unit = GERBV_UNIT_MM;
	    break;
	default:
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Illegal unit '%s%s' at line %ld in file \"%s\""),
		    gerbv_escape_char(op[0]), gerbv_escape_char(op[1]),
		    *line_num_p, fd->name().c_str());
	}
	break;
    case a2i('O','F'): /* Offset */
	op[0] = fd->get();
	
	while ((op[0] != '*')&&(op[0] != EOF)) {
	    switch (op[0]) {
	    case 'A' :
		state->state->offsetA = fd->read_double() / scale;
		break;
	    case 'B' :
		state->state->offsetB = fd->read_double() / scale;
		break;
	    default :
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Wrong character '%s' in offset "
			    "at line %ld in file \"%s\""),
			gerbv_escape_char(op[0]), *line_num_p, fd->name().c_str());
	    }
	    op[0] = fd->get();
	}
	break;
    case a2i('I','F'): /* Include file */
	{
	    std::string includeFilename = fd->get_string('*');
	    
	    if (!includeFilename.empty()) {
		std::string fullPath;
		if (!std::filesystem::path(includeFilename).is_absolute()) {
		    fullPath = (std::filesystem::path(directoryPath) / includeFilename).string();
		} else {
		    fullPath = includeFilename;
		}
		if (levelOfRecursion < 10) {
		    std::unique_ptr<gerb_file_t> includefd = gerb_fopen(fullPath.c_str());
		    if (includefd) {
			gerber_parse_file_segment (levelOfRecursion + 1, image, state, curr_net_list, stats, includefd.get(), directoryPath);
		    } else {
			gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
				_("Included file \"%s\" cannot be found "
				    "at line %ld in file \"%s\""),
				fullPath.c_str(), *line_num_p, fd->name().c_str());
		    }
		} else {
		    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			    _("Parser encountered more than 10 levels of "
				"include file recursion which is not allowed "
				"by the RS-274X spec"));
		}
	    }
	}
	break;
    case a2i('I','O'): /* Image offset */
	op[0] = fd->get();
	
	while ((op[0] != '*')&&(op[0] != EOF)) {
	    switch (op[0]) {
	    case 'A' :
		image->info.offsetA = fd->read_double() / scale;
		break;
	    case 'B' :
		image->info.offsetB = fd->read_double() / scale;
		break;
	    default :
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Wrong character '%s' in image offset "
			    "at line %ld in file \"%s\""),
			gerbv_escape_char(op[0]), *line_num_p, fd->name().c_str());
	    }
	    op[0] = fd->get();
	}
	break;
    case a2i('S','F'): /* Scale Factor */
     state->state = gerbv_image_return_new_netstate (image->states, state->state);
	if (fd->get() == 'A')
	    state->state->scaleA = fd->read_double();
	else 
	    fd->unget();
	if (fd->get() == 'B')
	    state->state->scaleB = fd->read_double();
	else 
	    fd->unget();
	break;
    case a2i('I','C'): /* Input Code */
	/* Thanks to Stephen Adam for providing this information. As he writes:
	 *      btw, here's a logic puzzle for you.  If you need to
	 * read the gerber file to see how it's encoded, then
	 * how can you read it?
	 */
	op[0] = fd->get();
	op[1] = fd->get();
	
	if (op[0] == EOF || op[1] == EOF)
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Unexpected EOF found in file \"%s\""), fd->name().c_str());

	switch (a2i(op[0],op[1])) {
	case a2i('A','S'):
	    image->info.encoding = GERBV_ENCODING_ASCII;
	    break;
	case a2i('E','B'):
	    image->info.encoding = GERBV_ENCODING_EBCDIC;
	    break;
	case a2i('B','C'):
	    image->info.encoding = GERBV_ENCODING_BCD;
	    break;
	case a2i('I','S'):
	    image->info.encoding = GERBV_ENCODING_ISO_ASCII;
	    break;
	case a2i('E','I'):
	    image->info.encoding = GERBV_ENCODING_EIA;
	    break;
	default:
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Unknown input code (IC) '%s%s' "
			"at line %ld in file \"%s\""),
		    gerbv_escape_char(op[0]), gerbv_escape_char(op[1]),
		    *line_num_p, fd->name().c_str());
	}
	break;
	
	/* Image parameters */
    case a2i('I','J'): /* Image Justify */
	op[0] = fd->get();
	image->info.imageJustifyTypeA = GERBV_JUSTIFY_LOWERLEFT;
	image->info.imageJustifyTypeB = GERBV_JUSTIFY_LOWERLEFT;
	image->info.imageJustifyOffsetA = 0.0;
	image->info.imageJustifyOffsetB = 0.0;
	while ((op[0] != '*')&&(op[0] != EOF)) {
	    switch (op[0]) {
	    case 'A' :
	    	op[0] = fd->get();
	    	if (op[0] == 'C') {
		    image->info.imageJustifyTypeA = GERBV_JUSTIFY_CENTERJUSTIFY;
	    	} else if (op[0] == 'L') {
		    image->info.imageJustifyTypeA = GERBV_JUSTIFY_LOWERLEFT;
	    	} else {
		    fd->unget();
		    image->info.imageJustifyOffsetA = fd->read_double() / scale;
	    	}
		break;
	    case 'B' :
		op[0] = fd->get();
	    	if (op[0] == 'C') {
		    image->info.imageJustifyTypeB = GERBV_JUSTIFY_CENTERJUSTIFY;
	    	} else if (op[0] == 'L') {
		    image->info.imageJustifyTypeB = GERBV_JUSTIFY_LOWERLEFT;
	    	} else {
		    fd->unget();
		    image->info.imageJustifyOffsetB = fd->read_double() / scale;
	    	}
		break;
	    default :
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Wrong character '%s' in image justify "
			    "at line %ld in file \"%s\""),
			gerbv_escape_char(op[0]), *line_num_p, fd->name().c_str());
	    }
	    op[0] = fd->get();
	}
	break;
    case a2i('I','N'): /* Image Name */
	image->info.name = fd->get_string('*');
	break;
    case a2i('I','P'): /* Image Polarity */
	
	for (ano = 0; ano < 3; ano++) {
	    op[0] = fd->get();
	    if (op[0] == EOF) {
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Unexpected EOF while reading image polarity (IP) "
			    "in file \"%s\""), fd->name().c_str());
	    }
	    str[ano] = static_cast<char>(op[0]);
	}
	
	if (std::string_view(str, 3) == "POS")
	    image->info.polarity = GERBV_POLARITY_POSITIVE;
	else if (std::string_view(str, 3) == "NEG")
	    image->info.polarity = GERBV_POLARITY_NEGATIVE;
	else {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Unknown polarity '%s%s%s' "
			"at line %ld in file \"%s\""),
		    gerbv_escape_char(str[0]), gerbv_escape_char(str[1]),
		    gerbv_escape_char(str[2]), *line_num_p, fd->name().c_str());
	}
	break;
    case a2i('I','R'): /* Image Rotation */
	tmp = fd->read_int(nullptr) % 360;
	if (tmp == 0)
	    image->info.imageRotation = 0.0;
	else if (tmp == 90)
	    image->info.imageRotation = (std::numbers::pi/2);
	else if (tmp == 180)
	    image->info.imageRotation = std::numbers::pi;
	else if (tmp == 270)
	    image->info.imageRotation = std::numbers::pi + (std::numbers::pi/2);
	else {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Image rotation must be 0, 90, 180 or 270 "
			"(is actually %d) at line %ld in file \"%s\""),
		    tmp, *line_num_p, fd->name().c_str());
	}
	break;
    case a2i('P','F'): /* Plotter Film */
	image->info.plotterFilm = fd->get_string('*');
	break;
	
	/* Aperture parameters */
    case a2i('A','D'): { /* Aperture Description */
	std::unique_ptr<gerbv_aperture_t> a = std::make_unique<gerbv_aperture_t>();

	ano = parse_aperture_definition(fd, a.get(), image, scale, line_num_p);
	if (ano == -1) {
		/* error with line parse, so just quietly ignore */
	}
	else if ((ano >= 0) && (ano < APERTURE_MAX)) {
	    a->unit = state->state->unit;
	    DPRINTF("     In {}, adding new aperture to aperture list ...",
			__func__);
	    double stats_parameter[5];
	    stats_aperture_parameter_snapshot(a->parameter, stats_parameter);
	    gerbv_stats_add_aperture(stats->aperture_list,
				    -1, ano, 
				    a->type,
				    stats_parameter);
	    gerbv_stats_add_to_D_list(stats->D_code_list,
				     ano);
	    image->aperture[ano] = std::move(a);
	    if (ano < APERTURE_MIN) {
		    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			    _("Aperture number out of bounds %d "
				"at line %ld in file \"%s\""),
			    ano, *line_num_p, fd->name().c_str());
	    }
	} else {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Aperture number out of bounds %d "
		       "at line %ld in file \"%s\""),
		    ano, *line_num_p, fd->name().c_str());
	}
	/* Add aperture info to stats->aperture_list here */
	
	break;
    }
    case a2i('A','M'): { /* Aperture Macro */
	std::unique_ptr<gerbv_amacro_t> am(parse_aperture_macro(fd));
	if (am) {
#ifdef AMACRO_DEBUG
	    print_program(am.get());
#endif
	    image->amacro.push_back(std::move(am));
	} else {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Failed to parse aperture macro "
		       "at line %ld in file \"%s\""),
		    *line_num_p, fd->name().c_str());
	}
	// return, since we want to skip the later back-up loop
	return;
    }
	/* Layer */
    case a2i('L','N'): /* Layer Name */
	state->layer = gerbv_image_return_new_layer (image->layers, state->layer);
	state->layer->name = fd->get_string('*');
	break;
    case a2i('L','P'): /* Layer Polarity */
	state->layer = gerbv_image_return_new_layer (image->layers, state->layer);
	switch (fd->get()) {
	case 'D': /* Dark Polarity (default) */
	    state->layer->polarity = GERBV_POLARITY_DARK;
	    break;
	case 'C': /* Clear Polarity */
	    state->layer->polarity = GERBV_POLARITY_CLEAR;
	    break;
	default:
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Unknown layer polarity '%s' "
		       "at line %ld in file \"%s\""),
		    gerbv_escape_char(op[0]), *line_num_p, fd->name().c_str());
	}
	break;
    case a2i('L','R'): /* Load Rotation */
	state->state = gerbv_image_return_new_netstate(image->states, state->state);
	state->state->rotation = DEG2RAD(fd->read_double());
	break;
    case a2i('L','S'): /* Load Scaling */
	state->state = gerbv_image_return_new_netstate(image->states, state->state);
	state->state->scaleA = fd->read_double();
	state->state->scaleB = state->state->scaleA;
  break;
    case a2i('L','M'): /* Load Mirroring */
	state->state = gerbv_image_return_new_netstate(image->states, state->state);
	op[0] = fd->get();
	if (op[0] == 'N') {
	    state->state->mirrorState = GERBV_MIRROR_STATE_NOMIRROR;
	} else if (op[0] == 'X') {
	    op[1] = fd->get();
	    if (op[1] == 'Y') {
		state->state->mirrorState = GERBV_MIRROR_STATE_FLIPAB;
	    } else {
		fd->unget();
		state->state->mirrorState = GERBV_MIRROR_STATE_FLIPA;
	    }
	} else if (op[0] == 'Y') {
	    state->state->mirrorState = GERBV_MIRROR_STATE_FLIPB;
	} else {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Unknown load mirroring parameter '%s' "
		       "at line %ld in file \"%s\""),
		    gerbv_escape_char(op[0]), *line_num_p, fd->name().c_str());
	}
	break;
    case a2i('K','O'): /* Knock Out */
        state->layer = gerbv_image_return_new_layer (image->layers, state->layer);
        gerber_update_any_running_knockout_measurements ();
        /* reset any previous knockout measurements */
        knockoutMeasure = false;
        op[0] = fd->get();
	if (op[0] == '*') { /* Disable previous SR parameters */
	    state->layer->knockout.type = GERBV_KNOCKOUT_TYPE_NOKNOCKOUT;
	    break;
	} else if (op[0] == 'C') {
	    state->layer->knockout.polarity = GERBV_POLARITY_CLEAR;
	} else if (op[0] == 'D') {
	    state->layer->knockout.polarity = GERBV_POLARITY_DARK;
	} else {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Knockout must supply a polarity (C, D, or *) "
			"at line %ld in file \"%s\""),
		    *line_num_p, fd->name().c_str());
	}
	state->layer->knockout.lowerLeftX = 0.0;
	state->layer->knockout.lowerLeftY = 0.0;
	state->layer->knockout.width = 0.0;
	state->layer->knockout.height = 0.0;
	state->layer->knockout.border = 0.0;
	state->layer->knockout.firstInstance = true;
	op[0] = fd->get();
	while ((op[0] != '*')&&(op[0] != EOF)) { 
	    switch (op[0]) {
	    case 'X':
	        state->layer->knockout.type = GERBV_KNOCKOUT_TYPE_FIXEDKNOCK;
		state->layer->knockout.lowerLeftX = fd->read_double() / scale;
		break;
	    case 'Y':
	        state->layer->knockout.type = GERBV_KNOCKOUT_TYPE_FIXEDKNOCK;
		state->layer->knockout.lowerLeftY = fd->read_double() / scale;
		break;
	    case 'I':
	        state->layer->knockout.type = GERBV_KNOCKOUT_TYPE_FIXEDKNOCK;
		state->layer->knockout.width = fd->read_double() / scale;
		break;
	    case 'J':
	        state->layer->knockout.type = GERBV_KNOCKOUT_TYPE_FIXEDKNOCK;
		state->layer->knockout.height = fd->read_double() / scale;
		break;
	    case 'K':
	        state->layer->knockout.type = GERBV_KNOCKOUT_TYPE_BORDER;
	        state->layer->knockout.border = fd->read_double() / scale;
	        /* this is a bordered knockout, so we need to start measuring the
	           size of a square bordering all future components */
	        knockoutMeasure = true;
	        knockoutLimitXmin = HUGE_VAL;
	        knockoutLimitYmin = HUGE_VAL;
	        knockoutLimitXmax = -HUGE_VAL;
	        knockoutLimitYmax = -HUGE_VAL;
	        knockoutLayer = state->layer;
	        break;
	    default:
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Unknown variable in knockout "
			    "at line %ld in file \"%s\""),
			*line_num_p, fd->name().c_str());
	    }
	    op[0] = fd->get();
	}
	break;
    case a2i('S','R'): /* Step and Repeat */
        /* start by generating a new layer (duplicating previous layer settings */
        state->layer = gerbv_image_return_new_layer (image->layers, state->layer);
	op[0] = fd->get();
	if (op[0] == '*') { /* Disable previous SR parameters */
	    state->layer->stepAndRepeat.X = 1;
	    state->layer->stepAndRepeat.Y = 1;
	    state->layer->stepAndRepeat.dist_X = 0.0;
	    state->layer->stepAndRepeat.dist_Y = 0.0;
	    break;
	}
	while ((op[0] != '*')&&(op[0] != EOF)) {
	    switch (op[0]) {
	    case 'X':
		state->layer->stepAndRepeat.X = fd->read_int(nullptr);
		break;
	    case 'Y':
		state->layer->stepAndRepeat.Y = fd->read_int(nullptr);
		break;
	    case 'I':
		state->layer->stepAndRepeat.dist_X = fd->read_double() / scale;
		break;
	    case 'J':
		state->layer->stepAndRepeat.dist_Y = fd->read_double() / scale;
		break;
	    default:
		gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
			_("Step-and-repeat parameter error "
			   "at line %ld in file \"%s\""),
			*line_num_p, fd->name().c_str());
	    }
	    
	    /*
	     * Repeating 0 times in any direction would disable the whole plot, and
	     * is probably not intended. At least one other tool (viewmate) seems
	     * to interpret 0-time repeating as repeating just once too.
	     */
	    if(state->layer->stepAndRepeat.X == 0)
		state->layer->stepAndRepeat.X = 1;
	    if(state->layer->stepAndRepeat.Y == 0)
		state->layer->stepAndRepeat.Y = 1;
	    
	    op[0] = fd->get();
	}
	break;
	/* is this an actual RS274X command??  It isn't explainined in the spec... */
    case a2i('R','O'):
	state->layer = gerbv_image_return_new_layer (image->layers, state->layer);
	
	state->layer->rotation = DEG2RAD(fd->read_double());
	op[0] = fd->get();
	if (op[0] != '*') {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Error in layer rotation command "
		       "at line %ld in file \"%s\""),
		    *line_num_p, fd->name().c_str());
	}
	break;
    /* Gerber X2 attribute commands (TF, TA, TO, TD) — metadata only, skip silently */
    case a2i('T','F'): /* File Attribute */
    case a2i('T','A'): /* Aperture Attribute */
    case a2i('T','O'): /* Object Attribute */
    case a2i('T','D'): /* Delete Attribute */
	gerbv_stats_printf(error_list, GERBV_MESSAGE_NOTE, -1,
		_("Ignoring Gerber X2 attribute %%%s%s%% "
		    "at line %ld in file \"%s\""),
		gerbv_escape_char(op[0]), gerbv_escape_char(op[1]),
		*line_num_p, fd->name().c_str());
	break;
    default:
	gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		_("Unknown RS-274X extension found %%%s%s%% "
		    "at line %ld in file \"%s\""),
		gerbv_escape_char(op[0]), gerbv_escape_char(op[1]),
		*line_num_p, fd->name().c_str());
    }

    // make sure we read until the trailing * character
    // first, backspace once in case we already read the trailing *
    fd->unget();
    do {
    	tmp = fd->get();
    } while (tmp != EOF && tmp != '*');

    return;
} /* parse_rs274x */


/*
 * Stack declarations and operations to be used by the simple engine that
 * executes the parsed aperture macros.
 */
struct macro_stack_t {
    std::vector<double> stack;
    size_t sp;
};


static void
push(macro_stack_t &s, double val)
{
    if (s.sp >= s.stack.size()) {
        GERB_FATAL_ERROR(_("push will overflow stack capacity"));
        return;
    }
    s.stack[s.sp++] = val;
    return;
} /* push */


static int
pop(macro_stack_t &s, double *value)
{
    /* Check if we try to pop an empty stack */
    if (s.sp == 0) {
	return -1;
    }
    
    *value = s.stack[--s.sp];
    return 0;
} /* pop */


/*
 * Upper bounds for the point/side/circle counts the VM stores into
 * parameter[] (OUTLINE_NUMBER_OF_POINTS, POLYGON_NUMBER_OF_POINTS,
 * MOIRE_NUMBER_OF_CIRCLES). Consumers (draw.cpp, gerb_image.cpp,
 * export-rs274x.cpp, export-svg.cpp) cast them to int and index or loop
 * parameter[] with them. An outline count additionally addresses points
 * 0..count and the rotation at index 2*count + OUTLINE_ROTATION, so it
 * must satisfy 2*count + OUTLINE_ROTATION <= APERTURE_PARAMETERS_MAX-1.
 * Polygon sides / moire circles only drive consumer loops; 1e6 is a sane
 * ceiling for those.
 */
static constexpr int OUTLINE_MAX_POINTS =
	(APERTURE_PARAMETERS_MAX - 1 - OUTLINE_ROTATION) / 2;
static constexpr double MACRO_COUNT_MAX = 1000000.0;

/* ------------------------------------------------------------------ */
static int
simplify_aperture_macro(gerbv_aperture_t *aperture, double scale)
{
    const int extra_stack_size = 10;
    macro_stack_t s{};
    int handled = 1, nuf_parameters = 0, i, j, clearOperatorUsed = false;
    std::vector<double> lp; /* Local copy of parameters */
    double tmp[2] = {0.0, 0.0};
    gerbv_aperture_type_t type = GERBV_APTYPE_NONE;

    if (aperture == nullptr) {
	GERB_FATAL_ERROR(_("aperture NULL in simplify aperture macro"));
	return 0;
    }

    if (aperture->amacro == nullptr) {
	GERB_FATAL_ERROR(_("aperture->amacro NULL in simplify aperture macro"));
	return 0;
    }

    /* Allocate stack for VM; resize value-initializes, like the old
     * new double[stack_size]() did */
    s.stack.resize(aperture->amacro->nuf_push + extra_stack_size);

    /* Make a copy of the parameter list that we can rewrite if necessary.
     * The fixed-array era copy was zero past nuf_parameters; PPUSH/PPPOP
     * below zero-fill on demand so $n references outside the parsed range
     * read (and write-then-discard) zeros exactly as before. */
    lp = aperture->parameter;
    
    for (gerbv_instruction_t &ip : aperture->amacro->program) {
	switch(ip.opcode) {
	case GERBV_OPCODE_NOP:
	    break;
	case GERBV_OPCODE_PUSH :
	    push(s, std::get<float>(ip.data));
	    break;
        case GERBV_OPCODE_PPUSH : {
	    ssize_t const idx = std::get<int>(ip.data) - 1;
	    if ((idx < 0) || (idx >= APERTURE_PARAMETERS_MAX)) {
		/* The log call does not stop execution: skip the access. */
		GERB_FATAL_ERROR(_("Tried to access oob aperture"));
		break;
	    }
	    /* Zero-fill like the old fixed array did past the parsed range */
	    if (idx >= static_cast<ssize_t>(lp.size()))
		lp.resize(static_cast<size_t>(idx) + 1, 0.0);
	    push(s, lp[idx]);
	    break;
	}
	case GERBV_OPCODE_PPOP: {
	    ssize_t const idx = std::get<int>(ip.data) - 1;
	    if ((idx < 0) || (idx >= APERTURE_PARAMETERS_MAX)) {
		/* The log call does not stop execution: skip the access. */
		GERB_FATAL_ERROR(_("Tried to access oob aperture"));
		break;
	    }
	    if (pop(s, &tmp[0]) < 0) {
		GERB_FATAL_ERROR(_("Tried to pop an empty stack"));
		break;
	    }
	    /* Zero-fill like the old fixed array did past the parsed range */
	    if (idx >= static_cast<ssize_t>(lp.size()))
		lp.resize(static_cast<size_t>(idx) + 1, 0.0);
	    lp[idx] = tmp[0];
	    break;
	}
	case GERBV_OPCODE_ADD :
	    if ((pop(s, &tmp[0]) < 0) || (pop(s, &tmp[1]) < 0)) {
		/* The log call does not stop execution: skip the operation. */
		GERB_FATAL_ERROR(_("Tried to pop an empty stack"));
		break;
	    }
	    push(s, tmp[1] + tmp[0]);
	    break;
	case GERBV_OPCODE_SUB :
	    if ((pop(s, &tmp[0]) < 0) || (pop(s, &tmp[1]) < 0)) {
		/* The log call does not stop execution: skip the operation. */
		GERB_FATAL_ERROR(_("Tried to pop an empty stack"));
		break;
	    }
	    push(s, tmp[1] - tmp[0]);
	    break;
	case GERBV_OPCODE_MUL :
	    if ((pop(s, &tmp[0]) < 0) || (pop(s, &tmp[1]) < 0)) {
		/* The log call does not stop execution: skip the operation. */
		GERB_FATAL_ERROR(_("Tried to pop an empty stack"));
		break;
	    }
	    push(s, tmp[1] * tmp[0]);
	    break;
	case GERBV_OPCODE_DIV :
	    if ((pop(s, &tmp[0]) < 0) || (pop(s, &tmp[1]) < 0)) {
		/* The log call does not stop execution: skip the operation. */
		GERB_FATAL_ERROR(_("Tried to pop an empty stack"));
		break;
	    }
	    push(s, tmp[1] / tmp[0]);
	    break;
	case GERBV_OPCODE_PRIM : {
	    bool skip_primitive = false;
	    /* 
	     * This handles the exposure thing in the aperture macro
	     * The exposure is always the first element on stack independent
	     * of aperture macro.
	     */
	    switch(std::get<int>(ip.data)) {
	    case 1:
		if (DEBUG) std::print("  Aperture macro circle [1] (");
		type = GERBV_APTYPE_MACRO_CIRCLE;
		nuf_parameters = 5;
		break;
	    case 3:
		break;
	    case 4 :
		{
		if (DEBUG) std::print("  Aperture macro outline [4] (");
		type = GERBV_APTYPE_MACRO_OUTLINE;
		/*
		 * Number of parameters are:
		 * - number of points defined in entry 1 of the stack + 
		 *   start point. Times two since it is both X and Y.
		 * - Then three more; exposure,  nuf points and rotation.
		 *
		 * @warning Calculation must be guarded against signed integer
		 *     overflow
		 *
		 * @see CVE-2021-40394
		 */
		double const count = s.stack[1];
		/* Validate the point count at the source: consumers cast it
		 * to int and index parameter[] with it (draw.cpp,
		 * gerb_image.cpp, export-rs274x.cpp, export-svg.cpp), so a
		 * negative, non-finite or huge value is an OOB access, and
		 * static_cast<int> of those is UB. Reject the primitive
		 * instead of storing the count. */
		if (!isfinite(count) || (count < 0.0)
			|| (count > OUTLINE_MAX_POINTS)) {
			GERB_COMPILE_ERROR(_("Outline aperture macro point count %f "
				"out of range [0, %d]; skipping primitive"), count,
				OUTLINE_MAX_POINTS);
			skip_primitive = true;
		} else {
			int const sstack = static_cast<int>(count);
			if ((sstack < 0) || (sstack >= INT_MAX / 4)) {
				GERB_COMPILE_ERROR(_("Possible signed integer overflow "
						"in calculating number of parameters "
						"to aperture macro, will clamp to "
						"(%d)"), APERTURE_PARAMETERS_MAX);
				nuf_parameters = APERTURE_PARAMETERS_MAX;
			} else {
				nuf_parameters = (sstack + 1) * 2 + 3;
			}
		}
		}
		break;
	    case 5 :
		{
		if (DEBUG) std::print("  Aperture macro polygon [5] (");
		type = GERBV_APTYPE_MACRO_POLYGON;
		nuf_parameters = 6;
		/* Side count is stored raw into parameter[] and used as a
		 * loop bound by the consumers (parameter[] layout == stack
		 * layout for this primitive); reject non-finite, negative
		 * or absurd values — see OUTLINE_MAX_POINTS above. */
		double const sides = s.stack[POLYGON_NUMBER_OF_POINTS];
		if (!isfinite(sides) || (sides < 0.0) || (sides > MACRO_COUNT_MAX)) {
			GERB_COMPILE_ERROR(_("Polygon aperture macro side count %f "
				"out of range [0, %f]; skipping primitive"), sides,
				MACRO_COUNT_MAX);
			skip_primitive = true;
		}
		}
		break;
	    case 6 :
		{
		if (DEBUG) std::print("  Aperture macro moire [6] (");
		type = GERBV_APTYPE_MACRO_MOIRE;
		nuf_parameters = 9;
		/* Circle count: same reasoning as the polygon side count. */
		double const circles = s.stack[MOIRE_NUMBER_OF_CIRCLES];
		if (!isfinite(circles) || (circles < 0.0) || (circles > MACRO_COUNT_MAX)) {
			GERB_COMPILE_ERROR(_("Moire aperture macro circle count %f "
				"out of range [0, %f]; skipping primitive"), circles,
				MACRO_COUNT_MAX);
			skip_primitive = true;
		}
		}
		break;
	    case 7 :
		if (DEBUG) std::print("  Aperture macro thermal [7] (");
		type = GERBV_APTYPE_MACRO_THERMAL;
		nuf_parameters = 6;
		break;
	    case 2  :
	    case 20 :
		if (DEBUG) std::print("  Aperture macro line 20/2 (");
		type = GERBV_APTYPE_MACRO_LINE20;
		nuf_parameters = 7;
		break;
	    case 21 :
		if (DEBUG) std::print("  Aperture macro line 21 (");
		type = GERBV_APTYPE_MACRO_LINE21;
		nuf_parameters = 6;
		break;
	    case 22 :
		if (DEBUG) std::print("  Aperture macro line 22 (");
		type = GERBV_APTYPE_MACRO_LINE22;
		nuf_parameters = 6;
		break;
	    default :
		handled = 0;
	    }

	    if (!skip_primitive && (type != GERBV_APTYPE_NONE)) { 
		if (nuf_parameters > APERTURE_PARAMETERS_MAX) {
			GERB_COMPILE_ERROR(_("Number of parameters to aperture macro (%d) "
					"are more than gerbv is able to store (%d)"),
					nuf_parameters, APERTURE_PARAMETERS_MAX);
			nuf_parameters = APERTURE_PARAMETERS_MAX;
		}

		/*
		 * Create struct for simplified aperture macro and
		 * start filling in the blanks.
		 */
		aperture->simplified.emplace_back();
		gerbv_simplified_amacro_t &sam = aperture->simplified.back();
		sam.type = type;
		/* Zero-fill the primitive's nominal parameter count — the
		 * nuf_parameters value at dispatch, before the stack/sp caps
		 * below shrink it.  The caps only limit how many stack
		 * doubles get copied; slots past the copy stay 0.0 exactly
		 * like the old memset did, and every consumer (including the
		 * scale conversion below) indexes at most nominal-1. */
		sam.parameter.assign(nuf_parameters, 0.0);

		/* CVE-2021-40400
		 */
		if (static_cast<size_t>(nuf_parameters) > s.stack.size()) {
			GERB_COMPILE_ERROR(_("Number of parameters to aperture macro (%d) "
					"capped to stack capacity (%llu)"),
					nuf_parameters,
					static_cast<unsigned long long>(s.stack.size()));
			nuf_parameters = s.stack.size();
		}
		/* Don't read beyond what was actually pushed for this
		 * primitive.  The Gerber spec allows trailing optional
		 * parameters (e.g. circle rotation) to be omitted;
		 * sam.parameter is already zeroed so omitted values
		 * default to 0. */
		if (static_cast<size_t>(nuf_parameters) > s.sp)
			nuf_parameters = s.sp;
		memcpy(sam.parameter.data(), s.stack.data(),
		       sizeof(double) *  nuf_parameters);
		
		/* convert any mm values to inches */
		switch (type) {
		    case GERBV_APTYPE_MACRO_CIRCLE:
			if (fabs(sam.parameter[0]) < 0.001)
			    clearOperatorUsed = true;
			sam.parameter[1]/=scale;
			sam.parameter[2]/=scale;
			sam.parameter[3]/=scale;
			break;
		    case GERBV_APTYPE_MACRO_OUTLINE:
			if (fabs(sam.parameter[0]) < 0.001)
			    clearOperatorUsed = true;
			for (j=2; j<nuf_parameters-1; j++){
			    sam.parameter[j]/=scale;
			}
			break;
		    case GERBV_APTYPE_MACRO_POLYGON:
			if (fabs(sam.parameter[0]) < 0.001)
			    clearOperatorUsed = true;
			sam.parameter[2]/=scale;
			sam.parameter[3]/=scale;
			sam.parameter[4]/=scale;
			break;
		    case GERBV_APTYPE_MACRO_MOIRE:
			sam.parameter[0]/=scale;
			sam.parameter[1]/=scale;
			sam.parameter[2]/=scale;
			sam.parameter[3]/=scale;
			sam.parameter[4]/=scale;
			sam.parameter[6]/=scale;
			sam.parameter[7]/=scale;
			break;
		    case GERBV_APTYPE_MACRO_THERMAL:
			sam.parameter[0]/=scale;
			sam.parameter[1]/=scale;
			sam.parameter[2]/=scale;
			sam.parameter[3]/=scale;
			sam.parameter[4]/=scale;
			break;
		    case GERBV_APTYPE_MACRO_LINE20:
			if (fabs(sam.parameter[0]) < 0.001)
			    clearOperatorUsed = true;
			sam.parameter[1]/=scale;
			sam.parameter[2]/=scale;
			sam.parameter[3]/=scale;
			sam.parameter[4]/=scale;
			sam.parameter[5]/=scale;
			break;
		    case GERBV_APTYPE_MACRO_LINE21:
		    case GERBV_APTYPE_MACRO_LINE22:
			if (fabs(sam.parameter[0]) < 0.001)
			    clearOperatorUsed = true;
			sam.parameter[1]/=scale;
			sam.parameter[2]/=scale;
			sam.parameter[3]/=scale;
			sam.parameter[4]/=scale;
			break;
		    default: 
			break;			
		}

#ifdef DEBUG
		for (i = 0; i < nuf_parameters; i++) {
		    if (DEBUG) std::print("{:.6f}, ", s.stack[i]);
		}
#endif /* DEBUG */
		DPRINTF(")");
	    }

	    /* 
	     * Here we reset the stack pointer. It's not general correct
	     * correct to do this, but since I know how the compiler works
	     * I can do this. The correct way to do this should be to 
	     * subtract number of used elements in each primitive operation.
	     */
	    s.sp = 0;
	    break;
	}
	default :
	    break;
	}
    }
    /* store a flag to let the renderer know if it should expect any "clear"
       primatives */
    aperture->parameter[0]= static_cast<double>(clearOperatorUsed);
    return handled;
} /* simplify_aperture_macro */


/* ------------------------------------------------------------------ */
static int 
parse_aperture_definition(gerb_file_t *fd, gerbv_aperture_t *aperture,
			  gerbv_image_t *image, double scale,
			  long int *line_num_p)
{
    int ano, i;
    std::string ad;
    std::string_view token;
    std::string_view rest;
    std::vector<gerbv_error_list_t> &error_list = image->gerbv_stats.error_list;
    double tempHolder;
    
    if (fd->get() != 'D') {
	gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		_("Found AD code with no following 'D' "
		    "at line %ld in file \"%s\""),
		*line_num_p, fd->name().c_str());
	return -1;
    }
    
    /*
     * Get aperture no
     */
    ano = fd->read_int(nullptr);
    
    /*
     * Read in the whole aperture defintion and tokenize it
     */
    ad = fd->get_string('*');

    if (ad.empty()) {
	gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		_("Invalid aperture definition at line %ld in file \"%s\", "
		    "cannot find '*'"),
		*line_num_p, fd->name().c_str());
	return -1;
    }

    /* Tokenize the definition with strtok semantics: the first token is
       comma-delimited; the 'X' tokenization below then runs over the
       remainder after that first comma, so later commas stay inside the
       X-delimited parameter tokens (e.g. "C,1,2X3" yields "1,2" and "3"; a second
       comma, as in "C,,1,2X3", stays inside the token: ",1,2" and "3"). */
    rest = ad;

    /* strtok() skips leading and repeated delimiters and never returns
       an empty token */
    while (!rest.empty() && rest.front() == ',') {
        rest.remove_prefix(1);
    }
    if (!rest.empty()) {
        const size_t comma = rest.find(',');
        token = rest.substr(0, comma);
        if (comma != std::string_view::npos) {
            rest.remove_prefix(comma + 1);
        } else {
            rest = std::string_view();
        }
    }

    if (token.empty()) {
	gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		_("Invalid aperture definition at line %ld in file \"%s\""),
		*line_num_p, fd->name().c_str());
	return -1;
    }
    if (token.length() == 1) {
	switch (token[0]) {
	case 'C':
	    aperture->type = GERBV_APTYPE_CIRCLE;
	    break;
	case 'R' :
	    aperture->type = GERBV_APTYPE_RECTANGLE;
	    break;
	case 'O' :
	    aperture->type = GERBV_APTYPE_OVAL;
	    break;
	case 'P' :
	    aperture->type = GERBV_APTYPE_POLYGON;
	    break;
	}
	/* Here a should a T be defined, but I don't know what it represents */
    } else {
	aperture->type = GERBV_APTYPE_MACRO;
	/*
	 * In aperture definition, point to the aperture macro 
	 * used in the defintion
	 */
	bool macro_found = false;
	for (auto &am : image->amacro) {
	    if (am->name == token) {
		aperture->amacro = am.get();
		macro_found = true;
		break;
	    }
	}
	if (!macro_found) {
	    /* Nothing later can resolve this name: report and drop the
	     * aperture (the caller ignores a -1 return). */
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		_("Aperture macro \"%.*s\" used by aperture %d is not "
		    "defined at line %ld in file \"%s\""),
		    static_cast<int>(std::min(token.length(), (std::size_t) 64)),
		    token.data(), ano, *line_num_p, fd->name().c_str());
	    return -1;
	}
    }
    
    /*
     * Parse all parameters
     */
    /* strtok(nullptr, "X"): skip leading/repeated 'X' delimiters;
       a token runs from its first non-'X' char to the next 'X' or end */
    for (i = 0; ; i++) {
        const size_t start = rest.find_first_not_of('X');
        if (start == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(start);
        const size_t x = rest.find('X');
        token = rest.substr(0, x);
        if (x != std::string_view::npos) {
            rest.remove_prefix(x + 1);
        } else {
            rest = std::string_view();
        }
	if (i == APERTURE_PARAMETERS_MAX) {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_ERROR, -1,
		    _("Maximum number of allowed parameters exceeded "
			"in aperture %d at line %ld in file \"%s\""),
		    ano, *line_num_p, fd->name().c_str());
	    break;
	}
	errno = 0;

	tempHolder = strtod(std::string(token).c_str(), nullptr);
	/* convert any MM values to inches */
	/* don't scale polygon angles or side numbers, or macro parmaeters */
	if (!(((aperture->type == GERBV_APTYPE_POLYGON) && ((i==1) || (i==2)))||
		(aperture->type == GERBV_APTYPE_MACRO))) {
	    tempHolder /= scale;
	}
	
	aperture->parameter.push_back(tempHolder);
	if (errno) {
	    gerbv_stats_printf(error_list, GERBV_MESSAGE_WARNING, -1,
		    _("Failed to read all parameters exceeded in "
			"aperture %d at line %ld in file \"%s\""),
		    ano, *line_num_p, fd->name().c_str());
            aperture->parameter.back() = 0.0;
        }
    }
    
    aperture->nuf_parameters = i;
    /* Cover the type-specific maximum indexes consumers read (hole
      dimensions, macro exposure, generic line-width reads) with zeros,
      like the old fixed array did past nuf_parameters. */
    aperture->parameter.resize(std::max(i, gerbv_aperture_parameter_min_slots(aperture->type)));
    
    fd->unget();

    if (aperture->type == GERBV_APTYPE_MACRO) {
	DPRINTF("Simplifying aperture {} using aperture macro \"{}\"", ano,
		aperture->amacro->name.c_str());
	simplify_aperture_macro(aperture, scale);
	DPRINTF("Done simplifying");
    }
    
    
    return ano;
} /* parse_aperture_definition */


/* ------------------------------------------------------------------ */
static void 
calc_cirseg_sq(struct gerbv_net *net, int cw, 
	       double delta_cp_x, double delta_cp_y)
{
    double d1x, d1y, d2x, d2y;
    double alfa, beta;
    int quadrant = 0;

    
    /*
     * Quadrant detection (based on ccw, converted below if cw)
     *  Y ^
     *   /!\
     *    !
     *    ---->X
     */
    if (net->start_x > net->stop_x)
	/* 1st and 2nd quadrant */
	if (net->start_y < net->stop_y)
	    quadrant = 1;
	else
	    quadrant = 2;
    else
	/* 3rd and 4th quadrant */
	if (net->start_y > net->stop_y)
	    quadrant = 3;
	else
	    quadrant = 4;

    /* 
     * If clockwise, rotate quadrant
     */
    if (cw) {
	switch (quadrant) {
	case 1 : 
	    quadrant = 3;
	    break;
	case 2 : 
	    quadrant = 4;
	    break;
	case 3 : 
	    quadrant = 1;
	    break;
	case 4 : 
	    quadrant = 2;
	    break;
	default : 
	    GERB_COMPILE_ERROR(_("Unknow quadrant value while converting to cw"));
	}
    }

    /*
     * Calculate arc center point
     */
    switch (quadrant) {
    case 1 :
	net->cirseg->cp_x = net->start_x - delta_cp_x;
	net->cirseg->cp_y = net->start_y - delta_cp_y;
	break;
    case 2 :
	net->cirseg->cp_x = net->start_x + delta_cp_x;
	net->cirseg->cp_y = net->start_y - delta_cp_y;
	break;
    case 3 : 
	net->cirseg->cp_x = net->start_x + delta_cp_x;
	net->cirseg->cp_y = net->start_y + delta_cp_y;
	break;
    case 4 :
	net->cirseg->cp_x = net->start_x - delta_cp_x;
	net->cirseg->cp_y = net->start_y + delta_cp_y;
	break;
    default :
	GERB_COMPILE_ERROR(_("Strange quadrant: %d"), quadrant);
    }

    /*
     * Some good values 
     */
    d1x = fabs(net->start_x - net->cirseg->cp_x);
    d1y = fabs(net->start_y - net->cirseg->cp_y);
    d2x = fabs(net->stop_x - net->cirseg->cp_x);
    d2y = fabs(net->stop_y - net->cirseg->cp_y);

    alfa = atan2(d1y, d1x);
    beta = atan2(d2y, d2x);

    /*
     * Avoid divide by zero when sin(0) = 0 and cos(90) = 0
     */
    net->cirseg->width = alfa < beta ? 
	2 * (d1x / cos(alfa)) : 2 * (d2x / cos(beta));
    net->cirseg->height = alfa > beta ? 
	2 * (d1y / sin(alfa)) : 2 * (d2y / sin(beta));

    if (alfa < GERBV_PRECISION_ANGLE_RAD
    &&  beta < GERBV_PRECISION_ANGLE_RAD) {
	net->cirseg->height = 0;
    }

    switch (quadrant) {
    case 1 :
	net->cirseg->angle1 = RAD2DEG(alfa);
	net->cirseg->angle2 = RAD2DEG(beta);
	break;
    case 2 :
	net->cirseg->angle1 = 180.0 - RAD2DEG(alfa);
	net->cirseg->angle2 = 180.0 - RAD2DEG(beta);
	break;
    case 3 : 
	net->cirseg->angle1 = 180.0 + RAD2DEG(alfa);
	net->cirseg->angle2 = 180.0 + RAD2DEG(beta);
	break;
    case 4 :
	net->cirseg->angle1 = 360.0 - RAD2DEG(alfa);
	net->cirseg->angle2 = 360.0 - RAD2DEG(beta);
	break;
    default :
	GERB_COMPILE_ERROR(_("Strange quadrant: %d"), quadrant);
    }

    if (net->cirseg->width < 0.0)
	GERB_COMPILE_WARNING(_("Negative width [%f] in quadrant %d [%f][%f]"),
			     net->cirseg->width, quadrant, RAD2DEG(alfa), RAD2DEG(beta));
    
    if (net->cirseg->height < 0.0)
	GERB_COMPILE_WARNING(_("Negative height [%f] in quadrant %d [%f][%f]"),
			     net->cirseg->height, quadrant, RAD2DEG(alfa), RAD2DEG(beta));

    return;

} /* calc_cirseg_sq */


/* Multiquadrant circular interpolation */
void
calc_cirseg_mq(struct gerbv_net *net, int cw,
	       double delta_cp_x, double delta_cp_y)
{
    double d1x, d1y, d2x, d2y;
    double alfa, beta;

    net->cirseg->cp_x = net->start_x + delta_cp_x;
    net->cirseg->cp_y = net->start_y + delta_cp_y;

    /*
     * Some good values 
     */
    d1x = -delta_cp_x;
    d1y = -delta_cp_y;
    d2x = net->stop_x - net->cirseg->cp_x;
    d2y = net->stop_y - net->cirseg->cp_y;

    /*
     * It's possible for values to be calculated that smaller than epsilon,
     * but containing opposite signs. These values cause essentially a
     * "signed zero" effect, which makes atan2 results unpredictable.
     */
    if (fabs(d1x) < DBL_EPSILON) d1x = 0;
    if (fabs(d1y) < DBL_EPSILON) d1y = 0;
    if (fabs(d2x) < DBL_EPSILON) d2x = 0;
    if (fabs(d2y) < DBL_EPSILON) d2y = 0;

    net->cirseg->width = hypot(delta_cp_x, delta_cp_y);
    net->cirseg->width *= 2.0;
    net->cirseg->height = net->cirseg->width;

    /*
     *  Keep values in radians, convert to degrees only results
     */
    alfa = atan2(d1y, d1x);
    beta = atan2(d2y, d2x);

    /*
     * Make sure it's always positive angles
     */
    if (alfa < 0.0) {
	alfa += std::numbers::pi + std::numbers::pi;
	beta += std::numbers::pi + std::numbers::pi;
    }

    if (beta < 0.0)
	beta += std::numbers::pi + std::numbers::pi;

    /*
     * This is a sanity check for angles after the nature of atan2.
     * If cw we must make sure angle1-angle2 are always positive,
     * If ccw we must make sure angle2-angle1 are always positive.
     * We should really return one angle and the difference as GTK
     * uses them. But what the heck, it works for me.
     */
    if (cw) {
	if (alfa - beta < DBL_EPSILON)
	    beta -= std::numbers::pi + std::numbers::pi;
    } else {
	if (beta - alfa < DBL_EPSILON)
	    beta += std::numbers::pi + std::numbers::pi;
    }

    net->cirseg->angle1 = RAD2DEG(alfa);
    net->cirseg->angle2 = RAD2DEG(beta);
}

/* Calculate circular interpolation bounding box */
static void
calc_cirseg_bbox(const gerbv_cirseg_t *cirseg,
		double apert_size_x, double apert_size_y,
		gerbv_render_size_t *bbox)
{
	double x, y, ang1, ang2, step_pi_2;

	/* For bounding box calculation only half of aperture size is used */
	apert_size_x /= 2;
	apert_size_y /= 2;

	ang1 = DEG2RAD(std::min(cirseg->angle1, cirseg->angle2));
	ang2 = DEG2RAD(std::max(cirseg->angle1, cirseg->angle2));

	/* Start arc point */
	x = cirseg->cp_x + cirseg->width*cos(ang1)/2;
	y = cirseg->cp_y + cirseg->width*sin(ang1)/2;
	gerber_update_min_and_max(bbox, x, y,
				apert_size_x, apert_size_x,
				apert_size_y, apert_size_y);

	/* Middle arc points at each 90-degree axis crossing */
	for (step_pi_2 = (floor(ang1/(std::numbers::pi/2)) + 1)*(std::numbers::pi/2);
				step_pi_2 < std::min(ang2, ang1 + 2*std::numbers::pi);
				step_pi_2 += (std::numbers::pi/2)) {
		x = cirseg->cp_x + cirseg->width*cos(step_pi_2)/2;
		y = cirseg->cp_y + cirseg->width*sin(step_pi_2)/2;
		gerber_update_min_and_max(bbox, x, y,
					apert_size_x, apert_size_x,
					apert_size_y, apert_size_y);
	}

	/* Stop arc point */
	x = cirseg->cp_x + cirseg->width*cos(ang2)/2;
	y = cirseg->cp_y + cirseg->width*sin(ang2)/2;
	gerber_update_min_and_max(bbox, x, y,
				apert_size_x, apert_size_x,
				apert_size_y, apert_size_y);
}

static void
gerber_update_any_running_knockout_measurements (void)
{
    if (knockoutMeasure) {
	knockoutLayer->knockout.lowerLeftX = knockoutLimitXmin;
	knockoutLayer->knockout.lowerLeftY = knockoutLimitYmin;
	knockoutLayer->knockout.width = knockoutLimitXmax - knockoutLimitXmin;
	knockoutLayer->knockout.height = knockoutLimitYmax - knockoutLimitYmin;
	knockoutMeasure = false;
    }
}


static void
gerber_calculate_final_justify_effects(gerbv_image_t *image)
{
    double translateA = 0.0, translateB = 0.0;
    
    if (image->info.imageJustifyTypeA != GERBV_JUSTIFY_NOJUSTIFY) {
	if (image->info.imageJustifyTypeA == GERBV_JUSTIFY_CENTERJUSTIFY)
	    translateA = (image->info.max_x - image->info.min_x) / 2.0;
	else
	    translateA = -image->info.min_x;
    }
    if (image->info.imageJustifyTypeB != GERBV_JUSTIFY_NOJUSTIFY) {
	if (image->info.imageJustifyTypeB == GERBV_JUSTIFY_CENTERJUSTIFY)
	    translateB = (image->info.max_y - image->info.min_y) / 2.0;
	else
	    translateB = -image->info.min_y;
    }

    /* update the min/max values so the autoscale function can correctly
       centered a justified image */
    image->info.min_x += translateA+ image->info.imageJustifyOffsetA;
    image->info.max_x += translateA+ image->info.imageJustifyOffsetA;
    image->info.min_y += translateB+ image->info.imageJustifyOffsetB;
    image->info.max_y += translateB+ image->info.imageJustifyOffsetB;
 
    /* store the absolute offset for the justify so we can quickly offset
       the rendered picture during drawing */
    image->info.imageJustifyOffsetActualA = translateA + 
	image->info.imageJustifyOffsetA;
    image->info.imageJustifyOffsetActualB = translateB + 
	image->info.imageJustifyOffsetB;
} /* gerber_calculate_final_justify_effects */


void
gerber_update_image_min_max (gerbv_render_size_t *boundingBox,
		double repeat_off_X, double repeat_off_Y,
		gerbv_image_t* image)
{
	image->info.min_x = std::min(image->info.min_x, boundingBox->left);
	image->info.min_y = std::min(image->info.min_y, boundingBox->bottom);
	image->info.max_x = std::max(image->info.max_x,
			boundingBox->right + repeat_off_X);
	image->info.max_y = std::max(image->info.max_y,
			boundingBox->top + repeat_off_Y);
}

void
gerber_update_min_and_max(gerbv_render_size_t *boundingBox,
			  double x, double y, double apertureSizeX1,
			  double apertureSizeX2,double apertureSizeY1,
			  double apertureSizeY2)
{
    double ourX1 = x - apertureSizeX1, ourY1 = y - apertureSizeY1;
    double ourX2 = x + apertureSizeX2, ourY2 = y + apertureSizeY2;
    
    /* transform the point to the final rendered position, accounting
       for any scaling, offsets, mirroring, etc */
    /* NOTE: we need to already add/subtract in the aperture size since
       the final rendering may be scaled */
    cairo_matrix_transform_point (&currentMatrix, &ourX1, &ourY1);
    cairo_matrix_transform_point (&currentMatrix, &ourX2, &ourY2);

    /* check both points against the min/max, since depending on the rotation,
       mirroring, etc, either point could possibly be a min or max */

    boundingBox->left =   std::min(boundingBox->left,   ourX1);
    boundingBox->left =   std::min(boundingBox->left,   ourX2);
    boundingBox->right =  std::max(boundingBox->right,  ourX1);
    boundingBox->right =  std::max(boundingBox->right,  ourX2);
    boundingBox->bottom = std::min(boundingBox->bottom, ourY1);
    boundingBox->bottom = std::min(boundingBox->bottom, ourY2);
    boundingBox->top =    std::max(boundingBox->top,    ourY1);
    boundingBox->top =    std::max(boundingBox->top,    ourY2);
} /* gerber_update_min_and_max */

static bool
add_trailing_zeros_if_omitted(int *coord, int omitted_num,
		gerbv_format_t *format)
{
	if (format
	&&  format->omit_zeros == GERBV_OMIT_ZEROS_TRAILING
	&&  omitted_num > 0) {
		/* coord * 10^omitted_num can exceed int range (e.g. 6:6
		 * format with many omitted digits). Accumulate in unsigned
		 * so the arithmetic is defined; conversion back to int is
		 * modular (C++20), reproducing the legacy two's-complement
		 * wraparound for out-of-range results. In-range results are
		 * unchanged. */
		unsigned long long scaled = static_cast<unsigned long long>(*coord);
		for (int i = 0; i < omitted_num; i++)
			scaled *= 10;

		*coord = static_cast<int>(scaled);

		return true;
	}

	return false;
} /* add_trailing_zeros_if_omitted() */

/** Return Gerber D-code name by code number. */
const char *gerber_d_code_name(int d_code)
{
	switch (d_code) {
	case 1:  return N_("exposure on");
	case 2:  return N_("exposure off");
	case 3:  return N_("flash aperture");
	default: return N_("unknown D-code");
	}
} /* gerber_d_code_name() */

/** Return Gerber G-code name by code number. */
const char *gerber_g_code_name(int g_code)
{
	switch (g_code) {
	case  0: return  N_("move");
	case  1: return  N_("1X linear interpolation");
	case  2: return  N_("CW interpolation");
	case  3: return  N_("CCW interpolation");
	case  4: return  N_("comment/ignore block");
	case 10: return  N_("10X linear interpolation");
	case 11: return  N_("0.1X linear interpolation");
	case 12: return  N_("0.01X linear interpolation");
	case 36: return  N_("poly fill on");
	case 37: return  N_("poly fill off");
	case 54: return  N_("tool prepare");
	case 55: return  N_("flash prepare");
	case 70: return  N_("units = inches");
	case 71: return  N_("units = mm");
	case 74: return  N_("disable 360 circ. interpolation");
	case 75: return  N_("enable 360 circ. interpolation");
	case 90: return  N_("absolute units");
	case 91: return  N_("incremental units");
	default: return  N_("unknown G-code");
	}
} /* gerber_g_code_name() */

/** Return Gerber M-code name by code number. */
const char *gerber_m_code_name(int m_code)
{
	switch (m_code) {
	case 0:  return N_("program stop (obsolete)");
	case 1:  return N_("optional stop (obsolete)");
	case 2:  return N_("end of file");
	default: return N_("unknown M-code");
	}
} /* gerber_m_code_name() */
