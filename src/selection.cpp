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

void
selection_remove_items_of_image (gerbv_selection_info_t *sel_info,
				 gerbv_image_t *image)
{
	auto &items = sel_info->selectedNodeArray;
	for (unsigned int i = 0; i < items.size();) {
		if (image == static_cast<gerbv_image_t *>(items[i].image)) {
			items.erase(items.begin() + i);
		} else {
			i++;
		}
	}
}

void selection_clear (gerbv_selection_info_t *sel_info)
{
	sel_info->selectedNodeArray.clear();
}

void selection_add_item (gerbv_selection_info_t *sel_info,
			 gerbv_selection_item_t *item)
{
	sel_info->selectedNodeArray.push_back(*item);
}