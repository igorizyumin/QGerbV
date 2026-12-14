/*
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2008 Julian Lamb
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

/** \file export-rs274x.c
    \brief Functions to export an image to a RS274X file
    \ingroup libgerbv
*/


#include "gerbv.h"
#include "rounding.h"

#include <math.h>

#include <format>
#include <fstream>

#include "common.h"
using enum gerbv_image_justify_type_t;
using enum gerbv_mirror_state_t;
using enum gerbv_axis_select_t;


void
export_rs274x_write_macro (std::ostream &fd, gerbv_aperture_t *currentAperture,
			int apertureNumber) {

	/* write the macro portion first */
	fd << std::format("%AMMACRO{}*\n",apertureNumber);
	for (const gerbv_simplified_amacro_t &ls : currentAperture->simplified) {
		if (ls.type == GERBV_APTYPE_MACRO_CIRCLE) {
			fd << std::format("1,{},{:.6f},{:.6f},{:.6f},{:.6f}*\n",static_cast<int>(ls.parameter[CIRCLE_EXPOSURE]),
				ls.parameter[CIRCLE_DIAMETER],ls.parameter[CIRCLE_CENTER_X],
				ls.parameter[CIRCLE_CENTER_Y],
				ls.parameter[CIRCLE_ROTATION]);
		}
		else if (ls.type == GERBV_APTYPE_MACRO_OUTLINE) {
			int pointCounter;
			int numberOfPoints = static_cast<int>(ls.parameter[OUTLINE_NUMBER_OF_POINTS]);
			
			/* for Flatcam no new line after this 3 digits */
			fd << std::format("4,{},{},",static_cast<int>(ls.parameter[OUTLINE_EXPOSURE]),
				numberOfPoints);
			/* add 1 point for the starting point here */
			for (pointCounter=0; pointCounter <= numberOfPoints; pointCounter++) {
			    fd << std::format("{:.6f},{:.6f},",ls.parameter[pointCounter * 2 + OUTLINE_FIRST_X],
					   ls.parameter[pointCounter * 2 + OUTLINE_FIRST_Y]);
			}
			fd << std::format("{:.6f}*\n",ls.parameter[pointCounter * 2 + OUTLINE_FIRST_X]);
		}
		else if (ls.type == GERBV_APTYPE_MACRO_POLYGON) {
			fd << std::format("5,{},{},{:.6f},{:.6f},{:.6f},{:.6f}*\n",static_cast<int>(ls.parameter[POLYGON_EXPOSURE]),
				static_cast<int>(ls.parameter[POLYGON_NUMBER_OF_POINTS]),
				ls.parameter[POLYGON_CENTER_X],ls.parameter[POLYGON_CENTER_Y],
				ls.parameter[POLYGON_DIAMETER],ls.parameter[POLYGON_ROTATION]);
		}
		else if (ls.type == GERBV_APTYPE_MACRO_MOIRE) {
			fd << std::format("6,{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{}," "{:.6f},{:.6f},{:.6f}*\n",ls.parameter[MOIRE_CENTER_X],
				ls.parameter[MOIRE_CENTER_Y],ls.parameter[MOIRE_OUTSIDE_DIAMETER],
				ls.parameter[MOIRE_CIRCLE_THICKNESS],ls.parameter[MOIRE_GAP_WIDTH],
				static_cast<int>(ls.parameter[MOIRE_NUMBER_OF_CIRCLES]),ls.parameter[MOIRE_CROSSHAIR_THICKNESS],
				ls.parameter[MOIRE_CROSSHAIR_LENGTH],ls.parameter[MOIRE_ROTATION]);
		}
		else if (ls.type == GERBV_APTYPE_MACRO_THERMAL) {
			fd << std::format("7,{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f}*\n",ls.parameter[THERMAL_CENTER_X],
				ls.parameter[THERMAL_CENTER_Y],ls.parameter[THERMAL_OUTSIDE_DIAMETER],
				ls.parameter[THERMAL_INSIDE_DIAMETER],ls.parameter[THERMAL_CROSSHAIR_THICKNESS],
				ls.parameter[THERMAL_ROTATION]);
		}
		else if (ls.type == GERBV_APTYPE_MACRO_LINE20) {
			fd << std::format("20,{}," "{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f}*\n",static_cast<int>(ls.parameter[LINE20_EXPOSURE]),
				ls.parameter[LINE20_LINE_WIDTH],ls.parameter[LINE20_START_X],
				ls.parameter[LINE20_START_Y],ls.parameter[LINE20_END_X],
				ls.parameter[LINE20_END_Y],ls.parameter[LINE20_ROTATION]);
		}
		else if (ls.type == GERBV_APTYPE_MACRO_LINE21) {
			fd << std::format("21,{}," "{:.6f},{:.6f},{:.6f},{:.6f},{:.6f}*\n",static_cast<int>(ls.parameter[LINE21_EXPOSURE]),
				ls.parameter[LINE21_WIDTH],ls.parameter[LINE21_HEIGHT],
				ls.parameter[LINE21_CENTER_X],ls.parameter[LINE21_CENTER_Y],
				ls.parameter[LINE21_ROTATION]);
		}
		else if (ls.type == GERBV_APTYPE_MACRO_LINE22) {
			fd << std::format("22,{}," "{:.6f},{:.6f},{:.6f},{:.6f},{:.6f}*\n",static_cast<int>(ls.parameter[LINE22_EXPOSURE]),
				ls.parameter[LINE22_WIDTH],ls.parameter[LINE22_HEIGHT],
				ls.parameter[LINE22_LOWER_LEFT_X],ls.parameter[LINE22_LOWER_LEFT_Y],
				ls.parameter[LINE22_ROTATION]);
		}
	}
	fd << "%\n";
	/* and finally create an aperture definition to use the macro */
	fd << std::format("%ADD{}MACRO{}*%\n",apertureNumber,apertureNumber);
}

void
export_rs274x_write_apertures (std::ostream &fd, gerbv_image_t *image) {
	gerbv_aperture_t *currentAperture;
	int numberOfRequiredParameters=0,numberOfOptionalParameters=0,i,j;
	
	/* the image should already have been cleaned by a duplicate_image call, so we can safely
	   assume the aperture range is correct */
	for (i=APERTURE_MIN; i<APERTURE_MAX; i++) {
		bool writeAperture=true;
		
		currentAperture = image->aperture[i].get();
		
		if (!currentAperture)
			continue;
		
		switch (currentAperture->type) {
			case GERBV_APTYPE_CIRCLE:
				fd << std::format("%ADD{}",i);
				fd << "C,";
				numberOfRequiredParameters = 1;
				numberOfOptionalParameters = 2;
				break;
			case GERBV_APTYPE_RECTANGLE:
				fd << std::format("%ADD{}",i);
				fd << "R,";
				numberOfRequiredParameters = 2;
				numberOfOptionalParameters = 2;
				break;
			case GERBV_APTYPE_OVAL:
				fd << std::format("%ADD{}",i);
				fd << "O,";
				numberOfRequiredParameters = 2;
				numberOfOptionalParameters = 2;
				break;
			case GERBV_APTYPE_POLYGON:
				fd << std::format("%ADD{}",i);
				fd << "P,";
				numberOfRequiredParameters = 2;
				numberOfOptionalParameters = 3;
				break;
			case GERBV_APTYPE_MACRO:
				export_rs274x_write_macro (fd, currentAperture, i);
				writeAperture=false;
				break;
			default:
				writeAperture=false;
				break;
		}
		if (writeAperture) {
			/* write the parameter list */
			for (j=0; j<(numberOfRequiredParameters + numberOfOptionalParameters); j++) {
				if ((j < numberOfRequiredParameters) || (currentAperture->parameter[j] != 0)) {
					/* print the "X" character to separate the parameters */
					if (j>0)
						fd << "X";
					fd << std::format("{:.4f}",currentAperture->parameter[j]);
				}
			}
			fd << "*%\n";
		}
	}
}

void
export_rs274x_write_layer_change (gerbv_layer_t *oldLayer, gerbv_layer_t *newLayer, std::ostream &fd) {
	if (oldLayer->polarity != newLayer->polarity) {
		/* polarity changed */
		if (newLayer->polarity == GERBV_POLARITY_CLEAR) {
			fd << "%LPC*%\n";
		} else {
			fd << "%LPD*%\n";
		}
	}
	if (oldLayer->rotation != newLayer->rotation) {
		/* layer rotation changed; re-emit it in degrees, the unit
		   the parser expects (the struct stores radians) */
		fd << std::format("%RO{}*%\n", RAD2DEG(newLayer->rotation));
	}
}

/* Compare two netstates for the fields that actually affect the rendered
   geometry.  The unit field is deliberately ignored: the parser normalizes
   every coordinate to inches at parse time and this exporter declares
   %MOIN in the header, so a mid-file unit switch has no geometric effect -
   and re-declaring it would mis-scale the %OF offsets below when the file
   is re-imported. */
static bool
export_rs274x_netstate_geometry_equal (const gerbv_netstate_t &a,
		const gerbv_netstate_t &b) {
	return (a.offsetA == b.offsetA)
	&& (a.offsetB == b.offsetB)
	&& (a.scaleA == b.scaleA)
	&& (a.scaleB == b.scaleB)
	&& (a.mirrorState == b.mirrorState)
	&& (a.rotation == b.rotation)
	&& (a.axisSelect == b.axisSelect);
}

void
export_rs274x_write_state_change (gerbv_netstate_t *oldState, gerbv_netstate_t *newState, std::ostream &fd) {
	/* Only emit what actually differs: the states of a well-formed file
	   often differ just by pointer (e.g. a %MOIN at the top of the file
	   clones the default state), and emitting redundant mode commands
	   would churn the export without changing the geometry. */
	if (export_rs274x_netstate_geometry_equal (*oldState, *newState))
		return;

	/* scale factor (%SF): sets both axes at once, so one command covers
	   a change of either or both */
	if ((newState->scaleA != oldState->scaleA)
	||  (newState->scaleB != oldState->scaleB)) {
		fd << std::format("%SFA{}B{}*%\n", newState->scaleA, newState->scaleB);
	}

	/* offset (%OF): the parser applies %OF to the *current* state in
	   place, so emitting it where the state changes reproduces gerbv's
	   own rendering of the source file on re-import */
	if ((newState->offsetA != oldState->offsetA)
	||  (newState->offsetB != oldState->offsetB)) {
		fd << std::format("%OFA{}B{}*%\n", newState->offsetA, newState->offsetB);
	}

	/* mirror: the classic %MI command only toggles axes and cannot return
	   to NOMIRROR, so use the deterministic %LM setter instead */
	if (newState->mirrorState != oldState->mirrorState) {
		switch (newState->mirrorState) {
		case GERBV_MIRROR_STATE_NOMIRROR:
			fd << "%LMN*%\n";
			break;
		case GERBV_MIRROR_STATE_FLIPA:
			fd << "%LMX*%\n";
			break;
		case GERBV_MIRROR_STATE_FLIPB:
			fd << "%LMY*%\n";
			break;
		case GERBV_MIRROR_STATE_FLIPAB:
			fd << "%LMXY*%\n";
			break;
		}
	}

	/* per-state rotation (%LR): re-emit in degrees, the unit the parser
	   expects (the struct stores radians) */
	if (newState->rotation != oldState->rotation) {
		fd << std::format("%LR{}*%\n", RAD2DEG(newState->rotation));
	}

	/* axis select (%AS): this parser reads TWO axis pairs per command and
	   lets the second one win, so emit the wanted pair twice to land on
	   it ("%ASAYAY*%" -> SWAPAB, "%ASAXAX*%" -> NOSELECT) */
	if (newState->axisSelect != oldState->axisSelect) {
		if (newState->axisSelect == GERBV_AXIS_SELECT_SWAPAB)
			fd << "%ASAYAY*%\n";
		else
			fd << "%ASAXAX*%\n";
	}
}

bool
gerbv_export_rs274x_file_from_image (std::string_view filename, const gerbv_image_t &inputImage,
		const gerbv_user_transformation_t &transform)
{
	const double decimal_coeff = 1e6;
	const std::string filenameStr(filename);
	std::ofstream fd(filenameStr);
	gerbv_netstate_t *oldState;
	gerbv_layer_t *oldLayer;
	bool insidePolygon=false;
	const gerbv_user_transformation_t *const thisTransform = &transform;

	// force gerbv to output decimals as dots (not commas for other locales);
	// the guard restores the caller's locale on every exit path, including
	// the failed-open return below
	const CLocaleGuard cLocaleGuard;

	if (!fd) {
		GERB_COMPILE_ERROR(_("Can't open file for writing: %s"),
				filenameStr.c_str());
		return false;
	}
	
	/* duplicate the image, cleaning it in the process */
	auto image = inputImage.duplicate_image(*thisTransform);
	
	/* write header info */
	fd << "G04 This is an RS-274x file exported by *\n";
	fd << std::format("G04 gerbv version {} *\n",VERSION);
	fd << "G04 More information is available about gerbv at *\n";
	fd << "G04 https://gerbv.github.io/ *\n";
	fd << "G04 --End of header info--*\n";
	fd << "%MOIN*%\n";
	fd << "%FSLAX36Y36*%\n";
	
	/* check the image info struct for any non-default settings */
	/* image offset */
	if ((image->info.offsetA > 0.0) || (image->info.offsetB > 0.0))
		fd << std::format("%IOA{:.6f}B{:.6f}*%\n",image->info.offsetA,image->info.offsetB);
	/* image polarity */
	if (image->info.polarity == GERBV_POLARITY_CLEAR)
		fd << "%IPNEG*%\n";
	else
		fd << "%IPPOS*%\n";
	/* image name */
	if (!image->info.name.empty())
		fd << std::format("%IN{}*%\n",image->info.name.c_str());
	/* plotter film */
	if (!image->info.plotterFilm.empty())
		fd << std::format("%PF{}*%\n",image->info.plotterFilm.c_str());

	/* image rotation */
	if ((image->info.imageRotation != 0.0)
	     ||  (thisTransform->rotation != 0.0))
		fd << std::format("%IR{}*%\n",
		        static_cast<int>(round_half_up(RAD2DEG(image->info.imageRotation)))%360);

	if ((image->info.imageJustifyTypeA != GERBV_JUSTIFY_NOJUSTIFY)
	||  (image->info.imageJustifyTypeB != GERBV_JUSTIFY_NOJUSTIFY)) {
		fd << "%IJA";
		if (image->info.imageJustifyTypeA == GERBV_JUSTIFY_CENTERJUSTIFY)
			fd << "C";
		else 
			fd << std::format("{:.4f}",image->info.imageJustifyOffsetA);
		fd << "B";
		if (image->info.imageJustifyTypeB == GERBV_JUSTIFY_CENTERJUSTIFY)
			fd << "C";
		else 
			fd << std::format("{:.4f}",image->info.imageJustifyOffsetB);
		fd << "*%\n";

	}
	/* handle scale user orientation transforms */
	if (fabs(thisTransform->scaleX - 1) > GERBV_PRECISION_LINEAR_INCH
	||  fabs(thisTransform->scaleY - 1) > GERBV_PRECISION_LINEAR_INCH) {
		fd << std::format("%SFA{:.4f}B{:.4f}*%\n",thisTransform->scaleX,thisTransform->scaleY);
	}
	/* handle mirror image user orientation transform */
	if ((thisTransform->mirrorAroundX)||(thisTransform->mirrorAroundY)) {
		fd << std::format("%MIA{}B{}*%\n",static_cast<int>(thisTransform->mirrorAroundY),static_cast<int>(thisTransform->mirrorAroundX));
	}
	
	/* define all apertures */
	fd << "G04 --Define apertures--*\n";
	export_rs274x_write_apertures (fd, image.get());
	
	/* write rest of image */
	fd << "G04 --Start main section--*\n";
	int currentAperture = 0;
	
	oldLayer = image->layers.front().get();
	oldState = image->states.front().get();
	for (size_t i = 0; i < image->netlist.size(); i++) {
		gerbv_net_t *currentNet = &image->netlist[i];
		/* check for "layer" changes (RS274X commands) */
		if (currentNet->layer != oldLayer)
			export_rs274x_write_layer_change (oldLayer, currentNet->layer, fd);
		
		/* check for new "netstate" (more RS274X commands) */
		if (currentNet->state != oldState)
			export_rs274x_write_state_change (oldState, currentNet->state, fd);
		
		/* check for tool changes */
		/* also, make sure the aperture number is a valid one, since sometimes
		   the loaded file may refer to invalid apertures */
		if ((currentNet->aperture != currentAperture)&&
			(image->aperture[currentNet->aperture] != nullptr)) {
			fd << std::format("G54D{:02d}*\n",currentNet->aperture);
			currentAperture = currentNet->aperture;
		}
		
		oldLayer = currentNet->layer;
		oldState = currentNet->state;
		
		long xVal,yVal,endX,endY,centerX,centerY;
		switch (currentNet->interpolation) {
			case GERBV_INTERPOLATION_LINEARx1 :
			case GERBV_INTERPOLATION_LINEARx10 :
			case GERBV_INTERPOLATION_LINEARx01 :
			case GERBV_INTERPOLATION_LINEARx001 :
				/* see if we need to write an "aperture off" line to get
				   the pen to the right start point */
				if ((!insidePolygon) && (currentNet->aperture_state == GERBV_APERTURE_STATE_ON)) {
					xVal = static_cast<long>(round_half_up(currentNet->start_x * decimal_coeff));
					yVal = static_cast<long>(round_half_up(currentNet->start_y * decimal_coeff));
					fd << std::format("G01X{:07}Y{:07}D02*\n",xVal,yVal);
				}
				xVal = static_cast<long>(round_half_up(currentNet->stop_x * decimal_coeff));
				yVal = static_cast<long>(round_half_up(currentNet->stop_y * decimal_coeff));
				fd << std::format("G01X{:07}Y{:07}",xVal,yVal);
				/* and finally, write the esposure value */
				if (currentNet->aperture_state == GERBV_APERTURE_STATE_OFF)
					fd << "D02*\n";
				else if (currentNet->aperture_state == GERBV_APERTURE_STATE_ON)
					fd << "D01*\n";
				else
					fd << "D03*\n";
				break;
			case GERBV_INTERPOLATION_CW_CIRCULAR :
			case GERBV_INTERPOLATION_CCW_CIRCULAR :
				/* see if we need to write an "aperture off" line to get
				   the pen to the right start point */
				if ((!insidePolygon) && (currentNet->aperture_state == GERBV_APERTURE_STATE_ON)) {
					xVal = static_cast<long>(round_half_up(currentNet->start_x * decimal_coeff));
					yVal = static_cast<long>(round_half_up(currentNet->start_y * decimal_coeff));
					fd << std::format("G01X{:07}Y{:07}D02*\n",xVal,yVal);
				}
				centerX= static_cast<long>(round_half_up((currentNet->cirseg->cp_x - currentNet->start_x) * decimal_coeff));
				centerY= static_cast<long>(round_half_up((currentNet->cirseg->cp_y - currentNet->start_y) * decimal_coeff));
				endX = static_cast<long>(round_half_up(currentNet->stop_x * decimal_coeff));
				endY = static_cast<long>(round_half_up(currentNet->stop_y * decimal_coeff));
				
				/* always use multi-quadrant, since it's much easier to export */
				/*  and most all software should support it */
				fd << "G75*\n";

				if (currentNet->interpolation == GERBV_INTERPOLATION_CW_CIRCULAR)
					fd << "G02";	/* Clockwise */
				else
					fd << "G03";	/* Counter clockwise */

				/* don't write the I and J values if the exposure is off */
				if (currentNet->aperture_state == GERBV_APERTURE_STATE_ON)
					fd << std::format("X{:07}Y{:07}I{:07}J{:07}",endX,endY,centerX,centerY);
				else
					fd << std::format("X{:07}Y{:07}",endX,endY);
				/* and finally, write the esposure value */
				if (currentNet->aperture_state == GERBV_APERTURE_STATE_OFF)
					fd << "D02*\n";
				else if (currentNet->aperture_state == GERBV_APERTURE_STATE_ON)
					fd << "D01*\n";
				else
					fd << "D03*\n";
				break;
			case GERBV_INTERPOLATION_PAREA_START:
				fd << "G36*\n";
				insidePolygon = true;
				break;
			case GERBV_INTERPOLATION_PAREA_END:
				fd << "G37*\n";
				insidePolygon = false;
				break;
			default:
				break;
		}
	}
	
	fd << "M02*\n";
	
	return true;
}
