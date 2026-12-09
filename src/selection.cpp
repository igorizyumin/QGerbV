/* selection.c -- this file is a part of gerbv.
 *
 *   Copyright (C) 2014 Sergey Alyoshin <alyoshin.s@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/** \file selection.c
    \brief Selection support functions for libgerbv
    \ingroup libgerbv
*/

#include "gerbv.h"
#include "selection.h"

unsigned int selection_length (gerbv_selection_info_t *sel_info)
{
	return static_cast<unsigned int>(sel_info->selectedNodeArray.size());
}

gerbv_selection_item_t selection_get_item_by_index (
			gerbv_selection_info_t *sel_info, unsigned int idx)
{
	return sel_info->selectedNodeArray[idx];
}

void selection_clear_item_by_index (
			gerbv_selection_info_t *sel_info, unsigned int idx)
{
	sel_info->selectedNodeArray.erase(sel_info->selectedNodeArray.begin()
					  + idx);
}

void selection_clear (gerbv_selection_info_t *sel_info)
{
	sel_info->selectedNodeArray.clear();
}

std::optional<gerbv_selection_item_location>
gerbv_selection_locate (const gerbv_project_t &project,
			const gerbv_selection_item_t &item)
{
	if (item.layerIndex < 0 || item.layerIndex > project.last_loaded) {
		return std::nullopt;
	}
	gerbv_fileinfo_t *file = project.file[item.layerIndex].get();
	if (file == nullptr || file->image == nullptr) {
		return std::nullopt;
	}
	gerbv_image_t *image = file->image.get();
	std::vector<gerbv_net_t> *netlist;
	if (item.blockIndex < 0) {
		netlist = &image->netlist;
	} else {
		if (item.blockIndex >= APERTURE_MAX
				|| image->aperture[item.blockIndex] == nullptr) {
			return std::nullopt;
		}
		netlist = &image->aperture[item.blockIndex]->block_netlist;
	}
	if (item.netIndex >= netlist->size()) {
		return std::nullopt;
	}
	return gerbv_selection_item_location {
		item.layerIndex, file, image,
		&(*netlist)[item.netIndex], netlist, item.netIndex};
}

void selection_remove_layer (gerbv_selection_info_t &sel_info, int index)
{
	auto &items = sel_info.selectedNodeArray;
	for (unsigned int i = 0; i < items.size();) {
		if (items[i].layerIndex == index) {
			items.erase(items.begin() + i);
		} else {
			if (items[i].layerIndex > index) {
				items[i].layerIndex--;
			}
			i++;
		}
	}
}

void selection_rotate_layers (gerbv_selection_info_t &sel_info,
			      int oldIndex, int newIndex)
{
	if (oldIndex == newIndex) {
		return;
	}
	for (gerbv_selection_item_t &item : sel_info.selectedNodeArray) {
		if (item.layerIndex == oldIndex) {
			item.layerIndex = newIndex;
		} else if (oldIndex < newIndex) {
			/* The layers between the two slots move one position
			   toward the front (std::rotate shifts them left). */
			if (item.layerIndex > oldIndex
					&& item.layerIndex <= newIndex) {
				item.layerIndex--;
			}
		} else {
			/* The layers between the two slots move one position
			   toward the back (std::rotate shifts them right). */
			if (item.layerIndex >= newIndex
					&& item.layerIndex < oldIndex) {
				item.layerIndex++;
			}
		}
	}
}

void selection_add_item (gerbv_selection_info_t *sel_info,
			 gerbv_selection_item_t item)
{
	sel_info->selectedNodeArray.push_back(item);
}