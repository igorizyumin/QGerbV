/*
 * gEDA - GNU Electronic Design Automation
 *
 * selection.h -- this file is a part of gerbv.
 *
 *   Copyright (C) 2014 Sergey Alyoshin <alyoshin.s@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation; either version 2 of the License, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program; if not, write to the Free Software Foundation, Inc., 51
 * Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/** \file selection.h
    \brief Header info for the selection support functions for libgerbv
    \ingroup libgerbv
*/

#ifndef SELECTION_H
#define SELECTION_H

#include "gerbv.h"

#include <cstddef>
#include <vector>

enum selection_action {
	SELECTION_REPLACE = 0,
	SELECTION_ADD,
	SELECTION_TOGGLE,
};
unsigned int selection_length (gerbv_selection_info_t *sel_info);
void selection_add_item (gerbv_selection_info_t *sel_info,
					gerbv_selection_item_t item);
gerbv_selection_item_t selection_get_item_by_index (
				gerbv_selection_info_t *sel_info, unsigned int idx);
void selection_clear_item_by_index (
				gerbv_selection_info_t *sel_info, unsigned int idx);
void selection_clear (gerbv_selection_info_t *sel_info);

/*! The fully resolved target of a selection item: the layer slot it lives
    in, that slot's fileinfo and image, the selected net, and the net's
    position inside the containing netlist (image->netlist or one of the
    aperture block netlists).  All pointers are project-owned and valid
    only while the project is unchanged. */
struct gerbv_selection_item_location {
	int layerIndex;                     /*!< index into project->file */
	gerbv_fileinfo_t *file;             /*!< the layer slot's fileinfo */
	gerbv_image_t *image;               /*!< the layer slot's image */
	gerbv_net_t *net;                   /*!< the selected net */
	std::vector<gerbv_net_t> *netlist;  /*!< netlist containing the net */
	size_t index;                       /*!< the net's index inside @a netlist */
};

/*! Resolve a selection item against the project, reporting where the
    net lives. \return the location, or std::nullopt when the item is
    stale (layer gone, image null, or the net/block index out of range). */
std::optional<gerbv_selection_item_location>
gerbv_selection_locate (const gerbv_project_t &project,
			const gerbv_selection_item_t &item);

/*! Drop the selection items on layer @a index and shift the items on later
    layers down by one — the selection-side mirror of
    gerbv_project::unload_layer(). */
void selection_remove_layer (gerbv_selection_info_t &sel_info, int index);

/*! Remap every item's layer index through the slot rotation that moves the
    layer at @a oldIndex to @a newIndex — the selection-side mirror of
    gerbv_project::change_layer_order(). */
void selection_rotate_layers (gerbv_selection_info_t &sel_info,
			      int oldIndex, int newIndex);

#endif /* SELECTION_H */


