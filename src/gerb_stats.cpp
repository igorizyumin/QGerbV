/*
 * gEDA - GNU Electronic Design Automation
 *   gerbv_stats.c -- a part of gerbv.
 *
 *   Copyright (C) Stuart Brorson (sdb@cloud9.net)
 *
 * $Id$
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111 USA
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

#include "common.h"
#include "gerb_stats.h"

#undef DPRINTF
#define DPRINTF(...) do { if (DEBUG) printf(__VA_ARGS__); } while (0)

/* ------------------------------------------------------- */
/** Allocates a new gerbv_stats structure
   @return gerbv_stats pointer on success, NULL on ERROR */
gerbv_stats_t *
gerbv_stats_new(void) {

    return new gerbv_stats_t{};
}

void
gerbv_stats_destroy(gerbv_stats_t *stats)
{
	delete stats;
}	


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
    
    DPRINTF("---> Entering gerbv_stats_add_layer ... \n");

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
	  DPRINTF("     .... In gerbv_stats_add_layer, D code section, adding number = %d to accum_stats D list ...\n",
		  D_code.number);
	  gerbv_stats_add_to_D_list(accum_stats->D_code_list,
				   D_code.number);
	  DPRINTF("     .... In gerbv_stats_add_layer, D code section, calling increment_D_count with count %d ...\n", 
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

    DPRINTF("<---- .... Leaving gerbv_stats_add_layer. \n");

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

/** Escape special ASCII char ('\n', '\0'). Return C string with escaped
 * special char or original char in integer. Use gerbv_escape_char(char) macro
 * instead of this function.
 */
/* ------------------------------------------------------- */
int
gerbv_escape_char_return_int(char c)
{
	int i = 0;
	char *ec = (char *)&i;

	ec[0] = '\\';

	switch (c) {
	case '\0':
		ec[1] = '0';
		break;
	case '\a':
		ec[1] = 'a';
		break;
	case '\b':
		ec[1] = 'b';
		break;
	case '\f':
		ec[1] = 'f';
		break;
	case '\n':
		ec[1] = 'n';
		break;
	case '\r':
		ec[1] = 'r';
		break;
	case '\t':
		ec[1] = 't';
		break;
	case '\v':
		ec[1] = 'v';
		break;
	case '\\':
		ec[1] = '\\';
		break;
	case '"':
		ec[1] = '"';
		break;
	default:
		ec[0] = c;
	}

	return i;
}

/* ------------------------------------------------------- */
void
gerbv_stats_add_error(std::vector<gerbv_error_list_t> &error_list_in,
                      int layer, const char *error_text,
                      gerbv_message_type_t type) {

    /* Replace embedded error messages */
    switch (type) {
        case GERBV_MESSAGE_FATAL:
            GERB_FATAL_ERROR("%s",error_text);
            break;
        case GERBV_MESSAGE_ERROR:
            GERB_COMPILE_ERROR("%s",error_text);
            break;
        case GERBV_MESSAGE_WARNING:
            GERB_COMPILE_WARNING("%s",error_text);
            break;
        case GERBV_MESSAGE_NOTE:
            GERB_NOTE("%s", error_text);
            break;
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

    DPRINTF("   --->  Entering gerbv_stats_add_aperture ....\n"); 

    /* Next check to see if this aperture is already in the list */
    for (const auto &aperture : aperture_list_in) {
        if ((aperture.number == number) &&
            (aperture.layer == layer)) {
	  DPRINTF("     .... This aperture is already in the list ... \n"); 
	    DPRINTF("   <---  .... Leaving gerbv_stats_add_aperture.\n"); 
            return;  
        }
    }
    /* This aperture number is unique.  Therefore, add it to the list */
    DPRINTF("     .... Adding another aperture to list ... \n"); 
    DPRINTF("     .... Aperture type = %d ... \n", type); 
	
    /* Set member elements */
    gerbv_aperture_list_t aperture_list_new = {};
    aperture_list_new.layer = layer;
    aperture_list_new.number = number;
    aperture_list_new.type = type;
    for(int i=0; i<5; i++) { 
	aperture_list_new.parameter[i] = parameter[i];
    }
    aperture_list_in.push_back(aperture_list_new);

    DPRINTF("   <---  .... Leaving gerbv_stats_add_aperture.\n"); 

    return;
}

/* ------------------------------------------------------- */
void
gerbv_stats_add_to_D_list(std::vector<gerbv_aperture_list_t> &D_list_in,
			 int number) {

    DPRINTF("   ----> Entering add_to_D_list, numbr = %d\n", number);

    /* Look to see if this is already in list */
    for (const auto &D_list : D_list_in) {
        if (D_list.number == number) {
  	    DPRINTF("    .... Found in D list .... \n");
	    DPRINTF("   <---  .... Leaving add_to_D_list.\n"); 
            return;  
        }
    }

    /* This aperture number is unique.  Therefore, add it to the list */
    DPRINTF("     .... Adding another D code to D code list ... \n"); 
	
    /* Set member elements */
    gerbv_aperture_list_t D_list_new = {};
    D_list_new.number = number;
    D_list_new.count = 0;
    D_list_in.push_back(D_list_new);

    DPRINTF("   <---  .... Leaving add_to_D_list.\n"); 

    return;
}

/* ------------------------------------------------------- */
int 
gerbv_stats_increment_D_list_count(std::vector<gerbv_aperture_list_t> &D_list_in,
				    int number, 
				    int count,
				    std::vector<gerbv_error_list_t> &error) {  

    DPRINTF("   Entering inc_D_list_count, code = D%d, input count to add = %d\n", number, count);

    /* Find D code in list and increment it */
    for (auto &D_list : D_list_in) {
        if (D_list.number == number) {
	    DPRINTF("    old count = %d\n", D_list.count);
	    D_list.count += count;  /* Add to this aperture count, then return */
	    DPRINTF("    updated count = %d\n", D_list.count);
            return 0;  /* Return 0 for success */  
        }
    }

    /* This D number is not defined.  Therefore, flag error */
    DPRINTF("    .... Didn't find this D code in defined list .... \n");
    DPRINTF("   <---  .... Leaving inc_D_list_count.\n"); 

    gerbv_stats_printf(error, GERBV_MESSAGE_ERROR, -1,
	    _("Undefined aperture number called out in D code"));

    return -1;  /* Return -1 for failure */
}


/* ------------------------------------------------------------------ */
/*! Accumulate the Gerber statistics of all visible RS-274X layers. */
gerbv_stats_t *
gerbv_project::analyze_stats()
{
	gerbv_project_t *const project = this;
    gerbv_stats_t *stats = gerbv_stats_new ();

    for (int i = 0; i <= project->last_loaded; i++) {
        if (project->file[i] && project->file[i]->isVisible
            && project->file[i]->image
            && project->file[i]->image->layertype == GERBV_LAYERTYPE_RS274X) {
            stats->add_layer(project->file[i]->image->gerbv_stats.get(), i + 1);
        }
    }
    return stats;
}

/* ------------------------------------------------------------------ */
/*! Accumulate the drill statistics of all visible drill layers. */
gerbv_drill_stats_t *
gerbv_project::analyze_drill_stats()
{
	gerbv_project_t *const project = this;
    gerbv_drill_stats_t *stats = gerbv_drill_stats_new ();

    for (int i = project->last_loaded; i >= 0; i--) {
        if (project->file[i] && project->file[i]->isVisible
            && project->file[i]->image
            && project->file[i]->image->layertype == GERBV_LAYERTYPE_DRILL) {
            stats->add_layer(project->file[i]->image->drill_stats.get(), i + 1);
        }
    }
    return stats;
}
