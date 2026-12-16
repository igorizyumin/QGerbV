/*
 *   gerbv_stats.c -- a part of gerbv.
 *
 *   Copyright (C) Stuart Brorson (sdb@cloud9.net)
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

/** \file gerb_stats.c
    \brief Statistics generating functions for RS274X files
    \ingroup libgerbv
*/

#include "gerbv.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <stdarg.h>

#include "common.h"
#include "gerb_stats.h"
using enum gerbv_layertype_t;


/* ------------------------------------------------------- */
/*! This fcn is called with a two gerbv_stats_t structs:
 * accum_stats and input_stats.  Accum_stats holds 
 * a list of stats accumulated for
 * all layers.  This will be reported in the report window.
 * Input_stats holds a list of the stats for one particular layer
 * to be added to the accumulated list.  */
void
gerbv_stats_t::add_layer(gerbv_stats_t *input_stats,
		     int this_layer) {
    gerbv_stats_t *const accum_stats = this;
    
    DPRINTF("---> Entering gerbv_stats_add_layer ... ");

    accum_stats->layer_count++;
    accum_stats->G0 += input_stats->G0;
    accum_stats->G1 += input_stats->G1;
    accum_stats->G2 += input_stats->G2;
    accum_stats->G3 += input_stats->G3;
    accum_stats->G4 += input_stats->G4;
    accum_stats->G10 += input_stats->G10;
    accum_stats->G11 += input_stats->G11;
    accum_stats->G12 += input_stats->G12;
    accum_stats->G36 += input_stats->G36;
    accum_stats->G37 += input_stats->G37;
    accum_stats->G54 += input_stats->G54;
    accum_stats->G55 += input_stats->G55;
    accum_stats->G70 += input_stats->G70;
    accum_stats->G71 += input_stats->G71;
    accum_stats->G74 += input_stats->G74;
    accum_stats->G75 += input_stats->G75;
    accum_stats->G90 += input_stats->G90;
    accum_stats->G91 += input_stats->G91;
    accum_stats->G_unknown += input_stats->G_unknown;

    accum_stats->D1 += input_stats->D1;
    accum_stats->D2 += input_stats->D2;
    accum_stats->D3 += input_stats->D3;
    /* Create list of user-defined D codes from aperture list */
    for (const auto &D_code : input_stats->D_code_list) {
	  DPRINTF("     .... In gerbv_stats_add_layer, D code section, adding number = {} to accum_stats D list ...",
		  D_code.number);
	  gerbv_stats_add_to_D_list(accum_stats->D_code_list,
				   D_code.number);
	  DPRINTF("     .... In gerbv_stats_add_layer, D code section, calling increment_D_count with count {} ...", 
		  D_code.count);
	  gerbv_stats_increment_D_list_count(accum_stats->D_code_list,
					    D_code.number,
					    D_code.count,
					    accum_stats->error_list);
    }
    accum_stats->D_unknown += input_stats->D_unknown;
    accum_stats->D_error += input_stats->D_error;

    accum_stats->M0 += input_stats->M0;
    accum_stats->M1 += input_stats->M1;
    accum_stats->M2 += input_stats->M2;
    accum_stats->M_unknown += input_stats->M_unknown;

    accum_stats->X += input_stats->X;
    accum_stats->Y += input_stats->Y;
    accum_stats->I += input_stats->I;
    accum_stats->J += input_stats->J;

    accum_stats->star += input_stats->star;
    accum_stats->unknown += input_stats->unknown;

    /* ==== Now deal with the error list ==== */
    for (const auto &error : input_stats->error_list) {
        gerbv_stats_add_error(accum_stats->error_list,
                              this_layer,
                              error.error_text.c_str(),
                              error.type);
    }

    /* ==== Now deal with the aperture list ==== */
    for (auto &aperture : input_stats->aperture_list) {
        gerbv_stats_add_aperture(accum_stats->aperture_list,
				    this_layer,
				    aperture.number,
				    aperture.type,
				    aperture.parameter);
    }

    DPRINTF("<---- .... Leaving gerbv_stats_add_layer. ");

    return;
}

/* ------------------------------------------------------- */
void
gerbv_stats_printf(std::vector<gerbv_error_list_t> &list, gerbv_message_type_t type,
			int layer, const char *text, ...)
{
    std::string str;

    va_list args;
    va_start(args, text);
    va_list args_copy;
    va_copy(args_copy, args);
    const int len = std::vsnprintf(nullptr, 0, text, args_copy);
    va_end(args_copy);
    if (len > 0) {
        str.resize(static_cast<size_t>(len));
        std::vsnprintf(&str[0], static_cast<size_t>(len) + 1, text, args);
    }
    va_end(args);

    gerbv_stats_add_error(list, layer, str.c_str(), type);
}

/* Upper bound for the number of distinct errors kept in one error list.
   Entries cost ~150-200 bytes each, so without a cap a corrupt or hostile
   file could grow the list to millions of entries (a 10 MB junk file
   yields ~10^7 distinct errors -> gigabytes) and make the linear
   duplicate scan below quadratic in that size.  Beyond the cap, unique
   errors are folded into a single trailing summary entry; every one of
   them is still logged through the GERB_* channel at the top of
   gerbv_stats_add_error(), so no message is lost from the log. */
static constexpr size_t GERBV_STATS_ERROR_LIST_MAX = 10000;

/* Text of the trailing entry that stands in for further unique errors
   once the cap is reached.  It is compared verbatim against list
   entries, so it must stay a fixed, untranslated literal. */
static constexpr const char GERBV_STATS_SUPPRESSED_TEXT[] =
	"Further errors suppressed (error list full)";

/* ------------------------------------------------------- */
void
gerbv_stats_add_error(std::vector<gerbv_error_list_t> &error_list_in,
                      int layer, const char *error_text,
                      gerbv_message_type_t type) {

    /* Replace embedded error messages.  No stats type means the process
       is dying, so none logs at "fatal:" level; GERB_FATAL_ERROR is
       reserved for conditions that end the program. */
    switch (type) {
        case GERBV_MESSAGE_FATAL:
        case GERBV_MESSAGE_ERROR:
            GERB_ERROR("%s",error_text);
            break;
        case GERBV_MESSAGE_WARNING:
            GERB_WARNING("%s",error_text);
            break;
        case GERBV_MESSAGE_NOTE:
            GERB_NOTE("%s", error_text);
            break;
        default:
            break;
    }

    /* Cap the list before the duplicate scan: once it is full, unique
       errors are summarized by one trailing entry and the scan is
       skipped entirely, so both the memory use and the scan stay
       bounded (the scan is linear, but never longer than the cap). */
    if (error_list_in.size() >= GERBV_STATS_ERROR_LIST_MAX) {
        if (error_list_in.empty()
        ||  error_list_in.back().error_text != GERBV_STATS_SUPPRESSED_TEXT) {
            error_list_in.push_back(gerbv_error_list_t{layer,
                    GERBV_STATS_SUPPRESSED_TEXT, type});
        }
        return;
    }

    /* Next check to see if this error is already in the list */
    for (const auto &error : error_list_in) {
        if ((error.error_text == error_text) &&
            (error.layer == layer)) {
            return;  /* This error text is already in the error list */
        }
    }

    /* This error text is unique.  Therefore, add it to the list */
    error_list_in.push_back(gerbv_error_list_t{layer, error_text, type});

    return;
}

/* ------------------------------------------------------- */
void
gerbv_stats_add_aperture(std::vector<gerbv_aperture_list_t> &aperture_list_in,
			int layer, int number, gerbv_aperture_type_t type,
			double parameter[5]) {

    DPRINTF("   --->  Entering gerbv_stats_add_aperture ...."); 

    /* Next check to see if this aperture is already in the list */
    for (const auto &aperture : aperture_list_in) {
        if ((aperture.number == number) &&
            (aperture.layer == layer)) {
	  DPRINTF("     .... This aperture is already in the list ... "); 
	    DPRINTF("   <---  .... Leaving gerbv_stats_add_aperture."); 
            return;  
        }
    }
    /* This aperture number is unique.  Therefore, add it to the list */
    DPRINTF("     .... Adding another aperture to list ... "); 
    DPRINTF("     .... Aperture type = {} ... ", static_cast<int>(type)); 
	
    /* Set member elements */
    gerbv_aperture_list_t aperture_list_new = {};
    aperture_list_new.layer = layer;
    aperture_list_new.number = number;
    aperture_list_new.type = type;
    for(int i=0; i<5; i++) { 
	aperture_list_new.parameter[i] = parameter[i];
    }
    aperture_list_in.push_back(aperture_list_new);

    DPRINTF("   <---  .... Leaving gerbv_stats_add_aperture."); 

    return;
}

/* ------------------------------------------------------- */
void
gerbv_stats_add_to_D_list(std::vector<gerbv_aperture_list_t> &D_list_in,
			 int number) {

    DPRINTF("   ----> Entering add_to_D_list, numbr = {}", number);

    /* Look to see if this is already in list */
    for (const auto &D_list : D_list_in) {
        if (D_list.number == number) {
  	    DPRINTF("    .... Found in D list .... ");
	    DPRINTF("   <---  .... Leaving add_to_D_list."); 
            return;  
        }
    }

    /* This aperture number is unique.  Therefore, add it to the list */
    DPRINTF("     .... Adding another D code to D code list ... "); 
	
    /* Set member elements */
    gerbv_aperture_list_t D_list_new = {};
    D_list_new.number = number;
    D_list_new.count = 0;
    D_list_in.push_back(D_list_new);

    DPRINTF("   <---  .... Leaving add_to_D_list."); 

    return;
}

/* ------------------------------------------------------- */
int 
gerbv_stats_increment_D_list_count(std::vector<gerbv_aperture_list_t> &D_list_in,
				    int number, 
				    int count,
				    std::vector<gerbv_error_list_t> &error) {  

    DPRINTF("   Entering inc_D_list_count, code = D{}, input count to add = {}", number, count);

    /* Find D code in list and increment it */
    for (auto &D_list : D_list_in) {
        if (D_list.number == number) {
	    DPRINTF("    old count = {}", D_list.count);
	    D_list.count += count;  /* Add to this aperture count, then return */
	    DPRINTF("    updated count = {}", D_list.count);
            return 0;  /* Return 0 for success */  
        }
    }

    /* This D number is not defined.  Therefore, flag error */
    DPRINTF("    .... Didn't find this D code in defined list .... ");
    DPRINTF("   <---  .... Leaving inc_D_list_count."); 

    gerbv_stats_printf(error, GERBV_MESSAGE_ERROR, -1,
	    _("Undefined aperture number called out in D code"));

    return -1;  /* Return -1 for failure */
}


/* ------------------------------------------------------------------ */
/*! Accumulate the Gerber statistics of all visible RS-274X layers. */
gerbv_stats_t
gerbv_project::analyze_stats()
{
	gerbv_project_t *const project = this;
    gerbv_stats_t stats;

    for (int i = 0; i <= project->last_loaded; i++) {
        if (project->file[i] && project->file[i]->isVisible
            && project->file[i]->image
            && project->file[i]->image->layertype == GERBV_LAYERTYPE_RS274X) {
            stats.add_layer(&project->file[i]->image->gerbv_stats, i + 1);
        }
    }
    return stats;
}

/* ------------------------------------------------------------------ */
/*! Accumulate the drill statistics of all visible drill layers. */
gerbv_drill_stats_t
gerbv_project::analyze_drill_stats()
{
	gerbv_project_t *const project = this;
    gerbv_drill_stats_t stats;

    for (int i = project->last_loaded; i >= 0; i--) {
        if (project->file[i] && project->file[i]->isVisible
            && project->file[i]->image
            && project->file[i]->image->layertype == GERBV_LAYERTYPE_DRILL) {
            stats.add_layer(&project->file[i]->image->drill_stats, i + 1);
        }
    }
    return stats;
}
