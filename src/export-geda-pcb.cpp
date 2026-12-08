/*
 * gEDA - GNU Electronic Design Automation
 * This file is a part of Gerbv.
 *
 *   Copyright (C) 2014 Sergey Alyoshin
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

/** \file export-geda-pcb.c
    \brief Functions for exporting Gerbv images to gEDA PCB files
    \ingroup libgerbv
*/

#include "gerbv.h"
#include "common.h"

#include <format>
#include <fstream>


static void
write_line(std::ostream &fd, gerbv_net_t *net, double thick,
		double dx_p, double dy_m, const char *sflags)
{
	dx_p = COORD2MILS(dx_p);
	dy_m = COORD2MILS(dy_m);

	fd << std::format("\tLine[{:.2f}mil {:.2f}mil {:.2f}mil {:.2f}mil "
			"{:.2f}mil {:.2f}mil \"{}\"]\n",
			dx_p + COORD2MILS(net->stop_x),
			dy_m - COORD2MILS(net->stop_y),
			dx_p + COORD2MILS(net->start_x),
			dy_m - COORD2MILS(net->start_y),
			COORD2MILS(thick), 100.0, sflags);
}

static void
write_element_with_pad(std::ostream &fd, gerbv_net_t *net, double thick,
		double dx_p, double dy_m, const char *sflags)
{
	double xc, yc;
	static unsigned int element_num = 1;

	dx_p = COORD2MILS(dx_p);
	dy_m = COORD2MILS(dy_m);

	xc = COORD2MILS(net->stop_x + net->start_x)/2;
	yc = COORD2MILS(net->stop_y + net->start_y)/2;

	fd << std::format("Element[\"\" \"\" \"pad{}\" \"\" "
			"{:.2f}mil {:.2f}mil 0mil 0mil 0 100 \"\"]\n(\n",
			element_num++, dx_p + xc, dy_m - yc);
	fd << std::format("\tPad[{:.2f}mil {:.2f}mil {:.2f}mil {:.2f}mil "
			"{:.2f}mil 0mil {:.2f}mil "
			"\"{}\" \"{}\" \"{}\"]\n)\n",
			xc - COORD2MILS(net->stop_x),
			yc - COORD2MILS(net->stop_y),
			xc - COORD2MILS(net->start_x),
			yc - COORD2MILS(net->start_y),
			COORD2MILS(thick),	/* Thickness */
			COORD2MILS(thick),	/* Mask */
			"1",			/* Name */
			"1",			/* Number */
			sflags);		/* String flags */
}

static size_t
write_polygon(std::ostream &fd, const std::vector<gerbv_net_t> &nets,
		size_t startIndex, double dx_p, double dy_m, const char *sflags)
{
	dx_p = COORD2MILS(dx_p);
	dy_m = COORD2MILS(dy_m);

	fd << std::format("\tPolygon(\"{}\")\n\t(", sflags);

	unsigned int i = 0;
	size_t k = startIndex + 1;
	for (; k < nets.size()
		&& nets[k].interpolation != GERBV_INTERPOLATION_PAREA_END;
		k++) {
		const gerbv_net_t &net = nets[k];
		if (net.aperture_state == GERBV_APERTURE_STATE_ON) {
			fd << std::format("{}[{:.2f}mil {:.2f}mil] ",
				!(i%5)? "\n\t\t": "",
				dx_p + COORD2MILS(net.stop_x),
				dy_m - COORD2MILS(net.stop_y));
				i++;
		}
	}

	fd << "\n\t)\n";
	return k;	/* index of PAREA_END, or nets.size() if unterminated */
}

bool
gerbv_export_geda_pcb_file_from_image(std::string_view file_name,
		gerbv_image_t *input_img,
		gerbv_user_transformation_t *trans)
{
	gerbv_aperture_t *apert;
	gerbv_image_t *img;
	double dx_p, dy_m;
	double thick, len;
	const std::string file_nameStr(file_name);
	std::ofstream fd(file_nameStr);

	if (!fd) {
		GERB_MESSAGE(_("Can't open file for writing: %s"), file_nameStr.c_str());
		return false;
	}

	/* Output decimals as dots for all locales */
	setlocale(LC_NUMERIC, "C");

	/* Duplicate the image, cleaning it in the process */
	img = input_img->duplicate_image(trans);

	/* Header */
	fd << "# Generated with gerbv\n\n";
	fd << "FileVersion[20091103]\n";

	dx_p = (img->info->max_x - img->info->min_x) - img->info->min_x;
	dy_m = 2*(img->info->max_y - img->info->min_y) + img->info->min_y;

	/* Make board size is 3 times more than Gerber size */
	fd << std::format("PCB[\"{}\" {:.2f}mil {:.2f}mil]\n",
			img->info->name.c_str(),
			3*COORD2MILS(img->info->max_x - img->info->min_x),
			3*COORD2MILS(img->info->max_y - img->info->min_y));

	fd << "Grid[1000.000000 0.0000 0.0000 0]\n";

	/* Write all apertures as elements with single pad, before layer
	 * definition */
	for (size_t i = 0; i < img->netlist.size(); i++) {
		gerbv_net_t *net = &img->netlist[i];
		apert = img->aperture[net->aperture].get();
		if (!apert)
			continue;

		/* Skip polygon, it will be written in layer section */
		if (net->interpolation == GERBV_INTERPOLATION_PAREA_START) {
			/* Skip to the end for polygon */
			size_t j = i + 1;
			while (j < img->netlist.size() && img->netlist[j].interpolation !=
					GERBV_INTERPOLATION_PAREA_END)
				j++;
			if (j >= img->netlist.size())
				break;	/* unterminated polygon */
			i = j;	/* the loop increment moves past PAREA_END */
			continue;
		}

		switch (net->aperture_state) {
		case GERBV_APERTURE_STATE_FLASH:
			switch (apert->type) {
			case GERBV_APTYPE_CIRCLE:
				/* Set start to stop coords for Circle flash */
				net->start_x = net->stop_x;
				net->start_y = net->stop_y;
				write_element_with_pad(fd, net,
						apert->parameter[0],
						dx_p, dy_m, "");
				break;
			case GERBV_APTYPE_OVAL:
			case GERBV_APTYPE_RECTANGLE:

				if (apert->parameter[0] > apert->parameter[1]) {
					/* Horizontal */
					len = apert->parameter[0];
					thick = apert->parameter[1];

					net->start_x = net->stop_x - len/2 +
								thick/2;
					net->stop_x += len/2 - thick/2;
					net->start_y = net->stop_y;
				} else {
					/* Vertical */
					len = apert->parameter[1];
					thick = apert->parameter[0];

					net->start_x = net->stop_x;
					net->start_y = net->stop_y - len/2 +
								thick/2;
					net->stop_y += len/2 - thick/2;
				}

				write_element_with_pad(fd, net, thick,
					dx_p, dy_m,
					(apert->type == GERBV_APTYPE_RECTANGLE)?
						"square": "");
				break;
			default:
/* TODO */
				GERB_COMPILE_WARNING(
					"%s:%d: aperture type %d is "
					"not yet supported",
					__func__, __LINE__,
					apert->type);
				break;
			}
			break;
		case GERBV_APERTURE_STATE_ON:
			/* Will be done in layer section */
			break;
		default:
/* TODO */
			GERB_COMPILE_WARNING(
					"%s:%d: aperture type %d is "
					"not yet supported",
					__func__, __LINE__,
					apert->type);
			break;
		}
	}

	/* Write all lines in layer definition */
	fd << "Layer(1 \"top\")\n(\n";

	for (size_t i = 0; i < img->netlist.size(); i++) {
		gerbv_net_t *net = &img->netlist[i];
		apert = img->aperture[net->aperture].get();
		if (!apert)
			continue;

		if (net->interpolation == GERBV_INTERPOLATION_PAREA_START) {
			size_t j = write_polygon(fd, img->netlist, i,
				dx_p, dy_m, "clearpoly");

			/* Skip to the end for polygon */
			if (j >= img->netlist.size())
				break;	/* unterminated polygon */
			i = j + 1;	/* the loop increment moves past the next net */
			continue;
		}

		switch (net->aperture_state) {
		case GERBV_APERTURE_STATE_FLASH:
			/* Already done in elements section */
			break;

		case GERBV_APERTURE_STATE_ON:
			/* Trace (or cut slot in drill file) */
			switch (apert->type) {
			case GERBV_APTYPE_CIRCLE:
				write_line(fd, net, apert->parameter[0],
						dx_p, dy_m, "clearline");
				break;
			default:
				GERB_COMPILE_WARNING(
						"%s:%d: aperture type %d is "
						"not yet supported",
						__func__, __LINE__,
						apert->type);
				break;
			}
			break;
		default:
			GERB_COMPILE_WARNING(
					"%s:%d: aperture state %d type %d is "
					"not yet supported",
					__func__, __LINE__,
					net->aperture_state, apert->type);
			break;
		}
	}

	fd << ")\n";	/* End of Layer 1 */

	/* Necessary layer */
	fd << "Layer(7 \"outline\")\n(\n)\n";

	gerbv_destroy_image (img);

	setlocale(LC_NUMERIC, "");	/* Return to the default locale */

	return true;
}
