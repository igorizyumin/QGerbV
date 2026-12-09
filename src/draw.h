/*
 * gEDA - GNU Electronic Design Automation
 * This file is a part of gerbv.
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

/** \file draw.h
    \brief Header info for the cairo rendering functions and the related
    selection calculating functions
    \ingroup gerbv
*/

#ifndef DRAW_H
#define DRAW_H


#include <cairo.h>
#include <cairo-ps.h>
#include <cairo-svg.h>
#include <cairo-pdf.h>
#include "gerbv.h"

/*
 * Render a gerber image onto a cairo target (all primitives, with the
 * given view transform, polarity and user transformation applied).
 * layerIndex is the image's index in the project's file vector; it is
 * only meaningful for selection hit-testing and highlight rendering
 * (FIND_SELECTIONS / FIND_SELECTIONS_TOGGLE / DRAW_SELECTIONS with a
 * non-null selectionInfo), which record and match gerbv_selection_item_t
 * layer indices.
 * Borrow contract: cairoTarget, image and selectionInfo are caller-owned and must outlive the call.
 */
int
draw_image_to_cairo_target (cairo_t *cairoTarget, const gerbv_image_t *image,
		double pixelWidth, draw_mode drawMode, int layerIndex,
		gerbv_selection_info_t *selectionInfo,
		const gerbv_render_info_t &renderInfo, bool allowOptimization,
		gerbv_user_transformation_t transform, bool pixelOutput);


#endif /* DRAW_H */
