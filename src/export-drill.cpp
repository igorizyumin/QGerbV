/*
 * gEDA - GNU Electronic Design Automation
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2008 Julian Lamb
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

/** \file export-drill.c
    \brief Functions for exporting gerbv images to Excellon drill files
    \ingroup libgerbv
*/

#include "gerbv.h"
#include "rounding.h"

#include <math.h>

#include <format>
#include <fstream>

#include "common.h"

bool
gerbv_export_drill_file_from_image (std::string_view filename, gerbv_image_t *inputImage,
		gerbv_user_transformation_t *transform) {
	const std::string filenameStr(filename);
	std::ofstream fd(filenameStr);
	std::vector<int> apertureTable;
	
	/* force gerbv to output decimals as dots (not commas for other locales) */
	setlocale(LC_NUMERIC, "C");
	
	if (!fd) {
		GERB_COMPILE_ERROR( _("Can't open file for writing: %s"),
				filenameStr.c_str());
		return false;
	}
	
	/* duplicate the image, cleaning it in the process */
	gerbv_image_t *image = inputImage->duplicate_image(transform);
	
	/* write header info */
	fd << "M48\n";
	fd << "INCH,TZ\n";

	/* define all apertures */
	gerbv_aperture_t *aperture;

	/* the image should already have been cleaned by a duplicate_image call, so we can safely
	   assume the aperture range is correct */
	for (int i = APERTURE_MIN; i < APERTURE_MAX; i++) {
		aperture = image->aperture[i].get();
		
		if (!aperture)
			continue;

		switch (aperture->type) {
		case GERBV_APTYPE_CIRCLE:
			fd << std::format("T{}C{:.3f}\n", i, aperture->parameter[0]);
			/* add the "approved" aperture to our valid list */
			apertureTable.push_back(i);
			break;
		default:
			break;
		}
	}
	
	fd << "%\n";
	/* write rest of image */
	
	for (unsigned int i = 0; i < apertureTable.size(); i++) {
		int aperture_idx = apertureTable[i];
		
		/* write tool change */
		fd << std::format("T{}\n", aperture_idx);
		
		/* run through all nets and look for drills using this aperture */
		for (const gerbv_net_t &net : image->netlist) {
			if (net.aperture != aperture_idx)
				continue;

			switch (net.aperture_state) {
			case GERBV_APERTURE_STATE_FLASH:
				fd << std::format("X{:06}Y{:06}\n",
					static_cast<long>(round_half_up(net.stop_x * 10000.0)),
					static_cast<long>(round_half_up(net.stop_y * 10000.0)));
				break;
			case GERBV_APERTURE_STATE_ON:	/* Cut slot */
				fd << std::format("X{:06}Y{:06}G85X{:06}Y{:06}\n",
					static_cast<long>(round_half_up(net.start_x * 10000.0)),
					static_cast<long>(round_half_up(net.start_y * 10000.0)),
					static_cast<long>(round_half_up(net.stop_x * 10000.0)),
					static_cast<long>(round_half_up(net.stop_y * 10000.0)));
				break;
			default:
				break;
			}
		}
	}

	/* write footer */
	fd << "M30\n\n";
	gerbv_destroy_image(image);
	
	/* return to the default locale */
	setlocale(LC_NUMERIC, "");
	return true;
}
