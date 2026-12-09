/*
 * gEDA - GNU Electronic Design Automation
 * This files is a part of gerbv.
 *
 *   Copyright (C) 2000-2002 Stefan Petersen (spe@stacken.kth.se)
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

/** \file gerber.h
    \brief Header info for the RS274X parsing functions
    \ingroup libgerbv
*/

#ifndef GERBER_H
#define GERBER_H

#include "gerb_file.h"
#include "gerbv.h"

#include <cstddef>
#include <memory>
#include <vector>

struct gerb_state {
    int curr_x;
    int curr_y;
    int prev_x;
    int prev_y;
    int delta_cp_x;
    int delta_cp_y;
    int curr_aperture;
    int changed;
    gerbv_aperture_state_t aperture_state;
    gerbv_interpolation_t interpolation;
    gerbv_interpolation_t prev_interpolation;
    std::vector<gerbv_net_t> *parea_start_list; /* List holding the polygon start net */
    size_t parea_start_index;		/* Index of the polygon start net in that list */
    gerbv_layer_t *layer;
    gerbv_netstate_t *state;
    int in_parea_fill;
    int mq_on;		/* Is multiquadrant circular iterpolation */
    bool in_block;			/* Recording an aperture block */
    int block_aperture_num;		/* D-code for the block */
    std::vector<gerbv_net_t> block_netlist;	/* Block net list */
    std::vector<gerbv_net_t> *saved_curr_net_list; /* Saved main netlist while recording a block */
};
using gerb_state_t = gerb_state;

/*
 * parse gerber file pointed to by fd
 */
std::unique_ptr<gerbv_image_t> parse_gerb(gerb_file_t &fd, const char *directoryPath);
bool gerber_is_rs274x_p(gerb_file_t *fd, bool *returnFoundBinary);
bool gerber_is_rs274d_p(gerb_file_t *fd);

bool
gerber_create_new_aperture (gerbv_image_t *image, int *indexNumber,
		gerbv_aperture_type_t apertureType, double parameter1, double parameter2);
		
void gerber_update_image_min_max (gerbv_render_size_t *boundingBox, double repeat_off_X,
		double repeat_off_Y, gerbv_image_t* image);
void gerber_update_min_and_max(gerbv_render_size_t *boundingBox,
			  double x, double y, double apertureSizeX1,
			  double apertureSizeX2,double apertureSizeY1,
			  double apertureSizeY2);
void calc_cirseg_mq(struct gerbv_net *net, int cw,
		    double delta_cp_x, double delta_cp_y);

const char *gerber_d_code_name(int d_code);
const char *gerber_g_code_name(int g_code);
const char *gerber_m_code_name(int m_code);

#endif /* GERBER_H */
