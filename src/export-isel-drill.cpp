/*
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2014 Florian Hirschberg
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

/** \file export-isel-drill.c
    \brief Functions for exporting gerbv images to ISEL Automation
           NCP file format with drill commands for CNC machines
    \ingroup libgerbv
*/

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <math.h>

#include "gerbv.h"
#include "rounding.h"
#include "common.h"

#include <format>
#include <fstream>

bool
gerbv_export_isel_drill_file_from_image (std::string_view filename, const gerbv_image_t &inputImage,
		const gerbv_user_transformation_t &transform) {
	const std::string filenameStr(filename);
	// Binary mode: this writer emits explicit \r\n line endings (the IDF
	// format convention); Windows text-mode conversion would turn each
	// \n into \r\n and double the CRs (\r\r\n), corrupting the export.
	// Binary mode writes the bytes verbatim on every platform.
	std::ofstream fd(filenameStr, std::ios::out | std::ios::binary);
	std::vector<int> apertureTable;

	/* force gerbv to output decimals as dots (not commas for other locales);
	   the guard restores the caller's locale on every exit path, including
	   the failed-open return below */
	const CLocaleGuard cLocaleGuard;

	if (!fd) {
		GERB_ERROR(_("Can't open file for writing: %s"),
				filenameStr.c_str());

		return false;
	}

	/* duplicate the image, cleaning it in the process */
	auto image = inputImage.duplicate_image(transform);

	/* write header info */
	fd << "IMF_PBL_V1.0\r\n"
		"\r\n"
		"; Please change this parameters to your needs\r\n"
		"; Don't forget to change the drill depth to\r\n"
		"; your PCB thickness\r\n"
		"\r\n"
		"; The normal movement velocity in 1/1000 mm/s\r\n"
		"VEL 5000\r\n"
		"\r\n"
		"; The fast movement velocity in 1/1000 mm/s\r\n"
		"FASTVEL 10000\r\n"
		"; The safety height in mm over the PCB for movement\r\n"
		"\r\n"
		"DRILLDEF S2000\r\n"
		"\r\n"
		"; Drill velocity of downwards movement in 1/1000 mm/s\r\n"
		"\r\n"
		"DRILLDEF V1000\r\n"
		"\r\n"
		"; The drill depth in 1/1000 mm\r\n"
		"\r\n"
		"DRILLDEF D1800 ; 1.5mm material + 0.3mm break through\r\n"
		"\r\n"
		"; DO NOT CHANGE THESE PARAMETERS!!\r\n"
		"\r\n"
		"DRILLDEF C1 P0\r\n"
		"\r\n";

	/* define all apertures */
	gerbv_aperture_t *currentAperture;

	/* the image should already have been cleaned by a duplicate_image call, so we can safely
	   assume the aperture range is correct */
	for (int i=APERTURE_MIN; i<APERTURE_MAX; i++) {
		currentAperture = image->aperture[i].get();

		if (!currentAperture)
			continue;

		switch (currentAperture->type) {
		case GERBV_APTYPE_CIRCLE:
			/* add the "approved" aperture to our valid list */
			fd << std::format("; TOOL {} - Diameter {:.3f} mm\r\n",
				i + 1,
				COORD2MMS(currentAperture->parameter[0]));
			apertureTable.push_back(i);

			break;
		default:
			break;
		}
	}

	/* write rest of image */

	for (unsigned int i=0; i<apertureTable.size(); i++) {
		int currentAperture=apertureTable[i];

		/* write tool change */
		fd << std::format("GETTOOL {}\r\n",currentAperture+1);

		/* run through all nets and look for drills using this aperture */
		for (size_t i = 0; i < image->netlist.size(); i++) {
			gerbv_net_t *currentNet = &image->netlist[i];

			if (currentNet->aperture != currentAperture)
				continue;

			switch (currentNet->aperture_state) {
			case GERBV_APERTURE_STATE_FLASH: {
				long xVal,yVal;

				xVal = static_cast<long>(round_half_up(COORD2MMS(currentNet->stop_x)*1e3));
				yVal = static_cast<long>(round_half_up(COORD2MMS(currentNet->stop_y)*1e3));
				fd << std::format("DRILL X{:06} Y{:06}\r\n",
						xVal, yVal);
				break;
			}
			default:
				GERB_WARNING(
					_("Skipped to export of unsupported state %d "
					"interpolation \"%s\""),
					currentNet->aperture_state,
					gerbv_interpolation_name(
						currentNet->interpolation));
			}
		}
	}
	/* write footer */
	fd << "PROGEND\r\n";

	return true;
}
