/*
 * gEDA - GNU Electronic Design Automation
 * This files is a part of gerbv.
 *
 *   Copyright (C) 2000-2003 Stefan Petersen (spe@stacken.kth.se)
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

/** \file gerb_image.c
    \brief This file contains general files for handling the gerbv_image_t structure
    \ingroup libgerbv
*/

#include <cassert>

#include "gerbv.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <format>
#include <print>

#include "common.h"
#include "gerb_image.h"
#include "gerber.h"
#include "amacro.h"

struct gerb_translation_entry_t {
    int oldAperture;
    int newAperture;
};

gerbv_image_t *
gerbv_create_image(gerbv_image_t *image, const char *type)
{
    gerbv_destroy_image(image);
    
    /* Malloc space for image */
    if (nullptr == (image = new gerbv_image_t{})) {
	return nullptr;
    }

    /* Construct space for image->info; value-initialization keeps the
     * same zeroed state the old g_new0() produced (parsers rely on
     * untouched fields being zero). */
    image->info = std::make_unique<gerbv_image_info_t>();

    /* Set aside position for stats struct */
    image->gerbv_stats = nullptr;
    image->drill_stats = nullptr;

    image->info->min_x = HUGE_VAL;
    image->info->min_y = HUGE_VAL;
    image->info->max_x = -HUGE_VAL;
    image->info->max_y = -HUGE_VAL;

    /* create our first layer and fill with non-zero default values */
    image->layers = new gerbv_layer_t();
    image->layers->stepAndRepeat.X = 1;
    image->layers->stepAndRepeat.Y = 1;
    image->layers->polarity = GERBV_POLARITY_DARK;
    
    /* create our first netstate and fill with non-zero default values */
    image->states = new gerbv_netstate_t{};
    image->states->scaleA = 1;
    image->states->scaleB = 1;

    if (type == nullptr)
	image->info->type = _("unknown");
    else
	image->info->type = type;

    /* the individual file parsers will have to set this. */
    image->info->attr_list = nullptr;
    image->info->n_attr = 0;

    return image;
}


gerbv_aperture_t::~gerbv_aperture()
{
    /* The block net list and the cirseg information it holds are owned by
       vector members and free themselves. */
}

gerbv_image_t::~gerbv_image()
{
    gerbv_image_t *const image = this;
    gerbv_layer_t *layer;
    gerbv_netstate_t *state;

    if(image==nullptr)
        return;
        
    /*
     * Free format
     */
    if (image->info) {
	gerbv_attribute_destroy_HID_attribute (image->info->attr_list, image->info->n_attr);
    }
    
    for (layer = image->layers; layer != nullptr; ) {
    	gerbv_layer_t *tempLayer = layer;
    	
    	layer = layer->next;
    	delete tempLayer;
    }
    for (state = image->states; state != nullptr; ) {
    	gerbv_netstate_t *tempState = state;
    	
    	state = state->next;
    	delete tempState;
    }
}

void
gerbv_destroy_image(gerbv_image_t *image)
{
    delete image;
}


/*
 * Check that the parsed gerber image is complete.
 * Returned errorcodes are:
 * 0: No problems
 * 1: Missing netlist
 * 2: Missing format
 * 4: Missing apertures
 * 8: Missing info
 * It could be any of above or'ed together
 */
gerb_verify_error_t
gerbv_image_verify(gerbv_image_t const* image)
{
    int error = GERB_IMAGE_OK;
    int i;
    bool needs_aperture = false;
    bool in_parea = false;

    if (image->format == nullptr)  error |= GERB_IMAGE_MISSING_FORMAT;
    if (image->info == nullptr)    error |= GERB_IMAGE_MISSING_INFO;

    /* Check if any net actually requires an aperture (i.e., draws or
     * flashes outside a polygon area fill).  G36/G37 polygon fills
     * don't need apertures, so files using only polygon fills should
     * not trigger a missing-apertures warning. */
    for (const gerbv_net_t &net : image->netlist) {
	if (net.interpolation == GERBV_INTERPOLATION_PAREA_START)
	    in_parea = true;
	else if (net.interpolation == GERBV_INTERPOLATION_PAREA_END)
	    in_parea = false;
	else if (!in_parea &&
		 (net.aperture_state == GERBV_APERTURE_STATE_ON ||
		  net.aperture_state == GERBV_APERTURE_STATE_FLASH))
	    needs_aperture = true;
    }

    /* If we have nets that need apertures but none are defined, complain */
    if (needs_aperture) {
      for (i = 0; i < APERTURE_MAX && image->aperture[i] == nullptr; i++);
      if (i == APERTURE_MAX) error |= GERB_IMAGE_MISSING_APERTURES;
    }

    return static_cast<gerb_verify_error_t>(error);
} /* gerb_image_verify */

static void
gerbv_image_aperture_state(gerbv_aperture_state_t state)
{
    switch (state) {
    case GERBV_APERTURE_STATE_OFF:
	std::print("{}", _("..state off"));
	break;
    case GERBV_APERTURE_STATE_ON:
	std::print("{}", _("..state on"));
	break;
    case GERBV_APERTURE_STATE_FLASH:
	std::print("{}", _("..state flash"));
	break;
    default:
	std::print("{}", _("..state unknown"));
    }
}

/* Dumps a written version of image to stdout */
void 
gerbv_image_dump(gerbv_image_t const* image)
{
    int i, j;
    std::array<gerbv_aperture_t *, APERTURE_MAX> aperturePtrs{};

    /* Apertures */
    std::println("{}", _("Apertures:"));
    for (int k = 0; k < APERTURE_MAX; k++) {
        aperturePtrs[k] = image->aperture[k].get();
    }
    gerbv_aperture_t * const* aperture = aperturePtrs.data();
    for (i = 0; i < APERTURE_MAX; i++) {
	if (aperture[i]) {
	    std::print("{}", std::vformat(_(" Aperture no:{} is an "), std::make_format_args(i)));
	    switch(aperture[i]->type) {
	    case GERBV_APTYPE_CIRCLE:
		std::print("{}", _("circle"));
		break;
	    case GERBV_APTYPE_RECTANGLE:
		std::print("{}", _("rectangle"));
		break;
	    case GERBV_APTYPE_OVAL:
		std::print("{}", _("oval"));
		break;
	    case GERBV_APTYPE_POLYGON:
		std::print("{}", _("polygon"));
		break;
	    case GERBV_APTYPE_MACRO:
		std::print("{}", _("macro"));
		break;
	    default:
		std::print("{}", _("unknown"));
	    }
	    for (j = 0; j < aperture[i]->nuf_parameters; j++) {
		std::print(" {:.6f}", aperture[i]->parameter[j]);
	    }
	    std::println();
	}
    }

    /* Netlist */
    for (const gerbv_net_t &net : image->netlist) {
	std::print("{}", std::vformat(
		_("({:.6f},{:.6f})->({:.6f},{:.6f}) with {} ("),
		std::make_format_args(net.start_x, net.start_y, net.stop_x, net.stop_y,
				       net.aperture)));
	std::print("{}", _(gerbv_interpolation_name(net.interpolation)));
	gerbv_image_aperture_state(net.aperture_state);
	std::println(")");
    }
} /* gerbv_image_dump */


gerbv_layer_t *
gerbv_image_return_new_layer (gerbv_layer_t *previousLayer)
{
    gerbv_layer_t *newLayer = new gerbv_layer_t(*previousLayer);

    previousLayer->next = newLayer;
    /* clear this boolean so we only draw the knockout once */
    newLayer->knockout.firstInstance = false;
    newLayer->name.clear();
    newLayer->next = nullptr;
    
    return newLayer;
} /* gerbv_image_return_new_layer */


gerbv_netstate_t *
gerbv_image_return_new_netstate (gerbv_netstate_t *previousState)
{
    gerbv_netstate_t *newState = new gerbv_netstate_t{};
    
    *newState = *previousState;
    previousState->next = newState;
    /* `rotation` (LR), `mirrorState` (LM), `unit` (MO), and `axisSelect`
     * (AS) all persist across netstate boundaries per the Gerber X2
     * spec — they're set by the corresponding RS274X command and stay
     * active until the next explicit command. The struct copy above
     * propagates them correctly; do NOT reset them here.
     *
     * scaleA/scaleB (LS) carry a pre-existing reset that has the same
     * spec-violating behaviour. Left alone to keep this PR scoped to
     * the LR fix Stefan flagged — a separate change should remove the
     * scale reset too. */
    newState->next = nullptr;
    
    return newState;
} /* gerbv_image_return_new_netstate */

gerbv_layer_t *
gerbv_image_duplicate_layer (gerbv_layer_t *oldLayer) {
    gerbv_layer_t *newLayer = new gerbv_layer_t(*oldLayer);

    newLayer->next = nullptr;
    return newLayer;
}

static gerbv_netstate_t *
gerbv_image_duplicate_state (gerbv_netstate_t *oldState)
{
	gerbv_netstate_t *newState = new gerbv_netstate_t;

	*newState = *oldState;
	newState->next = nullptr;
	return newState;
}

static gerbv_aperture_t *
gerbv_image_duplicate_aperture (gerbv_aperture_t *oldAperture)
{
    gerbv_aperture_t *newAperture = new gerbv_aperture_t{};

    *newAperture = *oldAperture;

    /* delete the amacro section, since we really don't need it anymore
    now that we have the simplified section */
    newAperture->amacro = nullptr;

    return newAperture;
}

static void
gerbv_image_copy_all_nets (gerbv_image_t *sourceImage,
		gerbv_image_t *destImage, gerbv_layer_t *lastLayer,
		gerbv_netstate_t *lastState,
		gerbv_user_transformation_t *trans,
		const std::vector<gerb_translation_entry_t> &translationTable)
{
	/* NOTE: destImage already contains apertures and data,
	 * latest data is: lastLayer, lastState. */

	gerbv_net_t *newNet;
	gerbv_layer_t *srcLayer = nullptr;
	gerbv_netstate_t *srcState = nullptr;
	gerbv_aperture_type_t aper_type;
	gerbv_aperture_t *aper;
	int *trans_apers = nullptr; /* Transformed apertures */
	int aper_last_id = 0;
	unsigned int	err_scale_circle = 0,
		err_scale_line_macro = 0,
		err_scale_poly_macro = 0,
		err_scale_thermo_macro = 0,
		err_scale_moire_macro = 0,
		err_unknown_aperture = 0,
		err_unknown_macro_aperture = 0,
		err_rotate_oval = 0,
		err_rotate_rect = 0;

	if (trans && (trans->mirrorAroundX || trans->mirrorAroundY)) {
		if (sourceImage->layertype != GERBV_LAYERTYPE_DRILL) {
			GERB_COMPILE_ERROR(_("Exporting mirrored file "
						"is not supported!"));
			return;
		}
	}

	if (trans && trans->inverted) {
		GERB_COMPILE_ERROR(_("Exporting inverted file "
					"is not supported!"));
		return;
	}

	if (trans) {
		/* Find last used aperture to add transformed apertures if
		 * needed */
		for (aper_last_id = APERTURE_MAX - 1; aper_last_id > 0;
						aper_last_id--) {
			if (destImage->aperture[aper_last_id] != nullptr)
				break;
		}

		trans_apers = new int[aper_last_id + 1];
		/* Initialize trans_apers array */
		for (int i = 0; i < aper_last_id + 1; i++)
			trans_apers[i] = -1;
	}

	for (const gerbv_net_t &currentNet : sourceImage->netlist) {

		/* Check for any new layers and duplicate them if needed.
		 * Compare against the source pointer, not the duplicated
		 * pointer, to avoid creating redundant duplicates when
		 * consecutive nets share the same layer. */
		if (currentNet.layer != srcLayer) {
			srcLayer = currentNet.layer;
			lastLayer->next =
				gerbv_image_duplicate_layer (currentNet.layer);
			lastLayer = lastLayer->next;
		}

		/* Check for any new states and duplicate them if needed.
		 * Same source-pointer tracking as layers above. */
		if (currentNet.state != srcState) {
			srcState = currentNet.state;
			lastState->next =
				gerbv_image_duplicate_state (currentNet.state);
			lastState = lastState->next;
		}

		/* Create and copy the actual net over.  The struct copy
		 * deep-copies the cirseg optional and the label. */
		destImage->netlist.push_back(currentNet);
		newNet = &destImage->netlist.back();

		newNet->state = lastState;
		newNet->layer = lastLayer;

		/* Check if we need to translate the aperture number */
		for (unsigned int i = 0; i < translationTable.size(); i++) {
			gerb_translation_entry_t translationEntry;

			translationEntry = translationTable[i];

			if (translationEntry.oldAperture ==
					newNet->aperture) {
				newNet->aperture =
					translationEntry.newAperture;
				break;
			}
		}

		if (trans == nullptr)
			continue;

		/* Transforming coords */
		gerbv_transform_coord (&newNet->start_x,
				&newNet->start_y, trans);
		gerbv_transform_coord (&newNet->stop_x,
				&newNet->stop_y, trans);

		if (newNet->cirseg) {
			/* Circular interpolation only exported by start, stop
			 * end center coordinates. */
			gerbv_transform_coord (&newNet->cirseg->cp_x,
				&newNet->cirseg->cp_y, trans);
		}

		if (destImage->aperture[newNet->aperture] == nullptr)
			continue;

		if (trans->scaleX == 1.0 && trans->scaleY == 1.0
		&& fabs(trans->rotation) < GERBV_PRECISION_ANGLE_RAD)
			continue;

		/* Aperture is already transformed, use it */
		if (trans_apers[newNet->aperture] != -1) {
			newNet->aperture = trans_apers[newNet->aperture];
			continue;
		}

		/* Transforming apertures */
		aper_type = destImage->aperture[newNet->aperture]->type;
		switch (aper_type) {
		case GERBV_APTYPE_NONE:
		case GERBV_APTYPE_POLYGON:
			break;

		case GERBV_APTYPE_CIRCLE:
			if (trans->scaleX == trans->scaleY
					&& trans->scaleX == 1.0) {
				break;
			}

			if (trans->scaleX == trans->scaleY) {
				aper = gerbv_image_duplicate_aperture (
						destImage->aperture[
							newNet->aperture].get());
				aper->parameter[0] *= trans->scaleX;

				trans_apers[newNet->aperture] = ++aper_last_id;
				destImage->aperture[aper_last_id].reset(aper);
				newNet->aperture = aper_last_id;
			} else {
				err_scale_circle++;
			}
			break;

		case GERBV_APTYPE_RECTANGLE:
		case GERBV_APTYPE_OVAL:
			if (trans->scaleX == 1.0 && trans->scaleY == 1.0
			&&  fabs(fabs(trans->rotation) - M_PI)
						< GERBV_PRECISION_ANGLE_RAD)
				break;

			aper = gerbv_image_duplicate_aperture (
					destImage->aperture[newNet->aperture].get());
			aper->parameter[0] *= trans->scaleX;
			aper->parameter[1] *= trans->scaleY;

			if (fabs(fabs(trans->rotation) - M_PI_2)
						< GERBV_PRECISION_ANGLE_RAD
			||  fabs(fabs(trans->rotation) - (M_PI+M_PI_2))
						< GERBV_PRECISION_ANGLE_RAD) {
				double t = aper->parameter[0];
				aper->parameter[0] = aper->parameter[1];
				aper->parameter[1] = t;
			} else {
				if (aper_type == GERBV_APTYPE_RECTANGLE)
					err_rotate_rect++;	/* TODO: make line21 macro */
				else
					err_rotate_oval++;

				break;
			}

			trans_apers[newNet->aperture] = ++aper_last_id;
			destImage->aperture[aper_last_id].reset(aper);
			newNet->aperture = aper_last_id;

			break;

		case GERBV_APTYPE_MACRO:
			aper = gerbv_image_duplicate_aperture (
					destImage->aperture[newNet->aperture].get());
			for (gerbv_simplified_amacro_t &sam : aper->simplified) {
				switch (sam.type) {
				case GERBV_APTYPE_MACRO_CIRCLE:
					sam.parameter[CIRCLE_CENTER_X] *=
								trans->scaleX;
					sam.parameter[CIRCLE_CENTER_Y] *=
								trans->scaleY;
					sam.parameter[CIRCLE_ROTATION] +=
						RAD2DEG(trans->rotation);

					if (trans->scaleX != trans->scaleY) {
						err_scale_circle++;
						break;
					}
					sam.parameter[CIRCLE_DIAMETER] *=
								trans->scaleX;
					break;

				case GERBV_APTYPE_MACRO_LINE20:
					/* Vector line rectangle */
					if (trans->scaleX == trans->scaleY) {
						sam.parameter[LINE20_LINE_WIDTH] *=
								trans->scaleX;
					} else if (sam.parameter[LINE20_START_X] ==
							sam.parameter[LINE20_END_X]) {
						sam.parameter[LINE20_LINE_WIDTH] *=
							trans->scaleX;	/* Vertical */
					} else if (sam.parameter[LINE20_START_Y] ==
							sam.parameter[LINE20_END_Y]) {
						sam.parameter[LINE20_LINE_WIDTH] *=
							trans->scaleY;	/* Horizontal */
					} else {
						/* TODO: make outline macro */
						err_scale_line_macro++;
						break;
					}

					sam.parameter[LINE20_START_X] *=
							trans->scaleX;
					sam.parameter[LINE20_START_Y] *=
							trans->scaleY;
					sam.parameter[LINE20_END_X] *=
							trans->scaleX;
					sam.parameter[LINE20_END_Y] *=
							trans->scaleY;

					/* LINE20_START_X, LINE20_START_Y,
					 * LINE20_END_X, LINE20_END_Y are not
					 * rotated, change only rotation angle */
					sam.parameter[LINE20_ROTATION] +=
						RAD2DEG(trans->rotation);
					break;

/* Compile time check if LINE21 and LINE22 parameters indexes are equal */
#if (LINE21_WIDTH != LINE22_WIDTH) \
 || (LINE21_HEIGHT != LINE22_HEIGHT) \
 || (LINE21_ROTATION != LINE22_ROTATION) \
 || (LINE21_CENTER_X != LINE22_LOWER_LEFT_X) \
 || (LINE21_CENTER_Y != LINE22_LOWER_LEFT_Y)
# error "LINE21 and LINE22 indexes are not equal"
#endif

				case GERBV_APTYPE_MACRO_LINE21:
						/* Centered line rectangle */
				case GERBV_APTYPE_MACRO_LINE22:
						/* Lower left line rectangle */

					/* Using LINE21 parameters array
					 * indexes for LINE21 and LINE22, as
					 * they are equal */
					if (trans->scaleX == trans->scaleY) {
						sam.parameter[LINE21_WIDTH] *=
								trans->scaleX;
						sam.parameter[LINE21_HEIGHT] *=
								trans->scaleX;

					} else if (fabs(sam.parameter[LINE21_ROTATION]) == 0
					|| fabs(sam.parameter[LINE21_ROTATION]) == 180) {
						sam.parameter[LINE21_WIDTH] *=
								trans->scaleX;
						sam.parameter[LINE21_HEIGHT] *=
								trans->scaleY;

					} else if (fabs(sam.parameter[LINE21_ROTATION]) == 90
					|| fabs(sam.parameter[LINE21_ROTATION]) == 270) {
						double t;
						t = sam.parameter[LINE21_WIDTH];
						sam.parameter[LINE21_WIDTH] =
							trans->scaleY *
							sam.parameter[
								LINE21_HEIGHT];
						sam.parameter[LINE21_HEIGHT] =
							trans->scaleX * t;
					} else {
						/* TODO: make outline macro */
						err_scale_line_macro++;
						break;
					}

					sam.parameter[LINE21_CENTER_X] *=
								trans->scaleX;
					sam.parameter[LINE21_CENTER_Y] *=
								trans->scaleY;

					sam.parameter[LINE21_ROTATION] +=
						RAD2DEG(trans->rotation);
					break;

				case GERBV_APTYPE_MACRO_OUTLINE:
					for (int i = 0; i < 1 + sam.parameter[
							OUTLINE_NUMBER_OF_POINTS]; i++) {
						sam.parameter[OUTLINE_X_IDX_OF_POINT(i)] *=
								trans->scaleX;
						sam.parameter[OUTLINE_Y_IDX_OF_POINT(i)] *=
								trans->scaleY;
					}

					sam.parameter[OUTLINE_ROTATION_IDX(sam.parameter)] +=
								RAD2DEG(trans->rotation);
					break;
				case GERBV_APTYPE_MACRO_POLYGON:
					if (trans->scaleX == trans->scaleY) {
						sam.parameter[POLYGON_CENTER_X]
							*= trans->scaleX;
						sam.parameter[POLYGON_CENTER_Y]
							*= trans->scaleX;
						sam.parameter[POLYGON_DIAMETER]
							*= trans->scaleX;
					} else {
						/* TODO: make outline macro */
						err_scale_poly_macro++;
						break;
					}

					sam.parameter[POLYGON_ROTATION] +=
						RAD2DEG(trans->rotation);
					break;

				case GERBV_APTYPE_MACRO_MOIRE:
					if (trans->scaleX == trans->scaleY) {
						sam.parameter[MOIRE_CENTER_X]
							*= trans->scaleX;
						sam.parameter[MOIRE_CENTER_Y]
							*= trans->scaleX;
						sam.parameter[MOIRE_OUTSIDE_DIAMETER]
							*= trans->scaleX;
						sam.parameter[MOIRE_CIRCLE_THICKNESS]
							*= trans->scaleX;
						sam.parameter[MOIRE_GAP_WIDTH]
							*= trans->scaleX;
						sam.parameter[MOIRE_CROSSHAIR_THICKNESS]
							*= trans->scaleX;
						sam.parameter[MOIRE_CROSSHAIR_LENGTH]
							*= trans->scaleX;
					} else {
						err_scale_moire_macro++;
						break;
					}

					sam.parameter[MOIRE_ROTATION] +=
						RAD2DEG(trans->rotation);
					break;

				case GERBV_APTYPE_MACRO_THERMAL:
					if (trans->scaleX == trans->scaleY) {
						sam.parameter[THERMAL_CENTER_X]
							*= trans->scaleX;
						sam.parameter[THERMAL_CENTER_Y]
							*= trans->scaleX;
						sam.parameter[THERMAL_INSIDE_DIAMETER]
							*= trans->scaleX;
						sam.parameter[THERMAL_OUTSIDE_DIAMETER]
							*= trans->scaleX;
						sam.parameter[THERMAL_CROSSHAIR_THICKNESS]
							*= trans->scaleX;
					} else {
						err_scale_thermo_macro++;
						break;
					}

					sam.parameter[THERMAL_ROTATION] +=
						RAD2DEG(trans->rotation);
					break;

				default:
					/* TODO: free aper if it is skipped (i.e. unused)? */
					err_unknown_macro_aperture++;
				}
			}

			trans_apers[newNet->aperture] = ++aper_last_id;
			destImage->aperture[aper_last_id].reset(aper);
			newNet->aperture = aper_last_id;

			break;
		default:
			err_unknown_aperture++;
		}
	}

	if (err_rotate_rect)
		GERB_COMPILE_ERROR(ngettext(
			"Can't rotate %u rectangular aperture to %.2f "
			"degrees (non 90 multiply)!",
			"Can't rotate %u rectangular apertures to %.2f "
			"degrees (non 90 multiply)!", err_rotate_rect),
			err_rotate_rect, RAD2DEG(trans->rotation));

	if (err_scale_line_macro)
		GERB_COMPILE_ERROR(ngettext(
			"Can't scale %u line macro!",
			"Can't scale %u line macros!",
			err_scale_line_macro), err_scale_line_macro);

	if (err_scale_poly_macro)
		GERB_COMPILE_ERROR(ngettext(
			"Can't scale %u polygon macro!",
			"Can't scale %u polygon macros!",
			err_scale_poly_macro), err_scale_poly_macro);

	if (err_scale_thermo_macro)
		GERB_COMPILE_ERROR(ngettext(
			"Can't scale %u thermal macro!",
			"Can't scale %u thermal macros!",
			err_scale_poly_macro), err_scale_poly_macro);

	if (err_scale_moire_macro)
		GERB_COMPILE_ERROR(ngettext(
			"Can't scale %u moire macro!",
			"Can't scale %u moire macros!",
			err_scale_poly_macro), err_scale_poly_macro);

	if (err_rotate_oval)
		GERB_COMPILE_ERROR(ngettext(
			"Can't rotate %u oval aperture to %.2f "
			"degrees (non 90 multiply)!",
			"Can't rotate %u oval apertures to %.2f "
			"degrees (non 90 multiply)!", err_rotate_oval),
			err_rotate_oval, RAD2DEG(trans->rotation));

	if (err_scale_circle)
		GERB_COMPILE_ERROR(ngettext(
			"Can't scale %u circle aperture to ellipse!",
			"Can't scale %u circle apertures to ellipse!",
			err_scale_circle), err_scale_circle);

	if (err_unknown_aperture)
		GERB_COMPILE_ERROR(ngettext(
			"Skipped %u aperture with unknown type!",
			"Skipped %u apertures with unknown type!",
			err_unknown_aperture), err_unknown_aperture);

	if (err_unknown_macro_aperture)
		GERB_COMPILE_ERROR(ngettext(
			"Skipped %u macro aperture!",
			"Skipped %u macro apertures!",
			err_unknown_macro_aperture),
				err_unknown_macro_aperture);

	delete[] trans_apers;
}

int
gerbv_image_find_existing_aperture_match (gerbv_aperture_t *checkAperture, gerbv_image_t *imageToSearch) {
    int i,j;
    bool isMatch;
    
    for (i = 0; i < APERTURE_MAX; i++) {
	if (imageToSearch->aperture[i] != nullptr) {
	  if ((imageToSearch->aperture[i]->type == checkAperture->type) &&
	      (imageToSearch->aperture[i]->simplified.empty()) &&
	      (imageToSearch->aperture[i]->unit == checkAperture->unit)) {
	    /* check all parameters match too */
	    isMatch=true;
	    for (j=0; j<APERTURE_PARAMETERS_MAX; j++){
	      if (imageToSearch->aperture[i]->parameter[j] != checkAperture->parameter[j])
	        isMatch = false;
	    }
	    if (isMatch)
	      return i;
	  }	      
	}
    }
    return 0;
}

int
gerbv_image_find_unused_aperture_number (int startIndex, gerbv_image_t *image){
    int i;
    
    for (i = startIndex; i < APERTURE_MAX; i++) {
	if (image->aperture[i] == nullptr) {
	  return i;
	}
    }
    return -1;
}

gerbv_image_t *
gerbv_image::duplicate_image (gerbv_user_transformation_t *transform) {
    gerbv_image_t *const sourceImage = this;
    gerbv_image_t *newImage = gerbv_create_image(nullptr, sourceImage->info->type.c_str());
    int i;
    int lastUsedApertureNumber = APERTURE_MIN - 1;
    std::vector<gerb_translation_entry_t> apertureNumberTable;
    
    newImage->layertype = sourceImage->layertype;

    /* copy information layer over */
    *(newImage->info) = *(sourceImage->info);
    newImage->info->attr_list = gerbv_attribute_dup (sourceImage->info->attr_list,
    		 sourceImage->info->n_attr);
    
    /* copy apertures over, compressing all the numbers down for a cleaner output, and
       moving and apertures less than 10 up to the correct range */
    for (i = 0; i < APERTURE_MAX; i++) {
	if (sourceImage->aperture[i] != nullptr) {
	  gerbv_aperture_t *newAperture = gerbv_image_duplicate_aperture (sourceImage->aperture[i].get());

	  lastUsedApertureNumber = gerbv_image_find_unused_aperture_number (lastUsedApertureNumber + 1, newImage);
	  /* store the aperture numbers (new and old) in the translation table */
	  gerb_translation_entry_t translationEntry={i,lastUsedApertureNumber};
	  apertureNumberTable.push_back(translationEntry);

	  newImage->aperture[lastUsedApertureNumber].reset(newAperture);
	}
    }
    
    /* step through all nets and create new layers and states on the fly, since
       we really don't have any other way to figure out where states and layers are used */
    gerbv_image_copy_all_nets (sourceImage, newImage, newImage->layers, newImage->states, transform, apertureNumberTable);
    return newImage;
}

void
gerbv_image::copy_image (gerbv_user_transformation_t *transform, gerbv_image_t *destinationImage) {
    gerbv_image_t *const sourceImage = this;
    int lastUsedApertureNumber = APERTURE_MIN - 1;
    int i;
    std::vector<gerb_translation_entry_t> apertureNumberTable;
    
    /* copy apertures over */
    for (i = 0; i < APERTURE_MAX; i++) {
	if (sourceImage->aperture[i] != nullptr) {
	  int existingAperture = gerbv_image_find_existing_aperture_match (sourceImage->aperture[i].get(), destinationImage);
	  
	  /* if we already have an existing aperture in the destination image that matches what
	     we want, just use it instead */
	  if (existingAperture > 0) {
	  	gerb_translation_entry_t translationEntry={i,existingAperture};
	 	apertureNumberTable.push_back(translationEntry);
	  }
	  /* else, create a new aperture and put it in the destination image */
	  else {
	  	gerbv_aperture_t *newAperture = gerbv_image_duplicate_aperture (sourceImage->aperture[i].get());
	  
	  	lastUsedApertureNumber = gerbv_image_find_unused_aperture_number (lastUsedApertureNumber + 1, destinationImage);
	  	/* store the aperture numbers (new and old) in the translation table */
	  	gerb_translation_entry_t translationEntry={i,lastUsedApertureNumber};
	  	apertureNumberTable.push_back(translationEntry);

	  	destinationImage->aperture[lastUsedApertureNumber].reset(newAperture);
	  }
	}
    }
    /* find the last layer and state in the linked chains */
    gerbv_netstate_t *lastState;
    gerbv_layer_t *lastLayer;
    
    for (lastState = destinationImage->states; lastState->next; lastState=lastState->next){}
    for (lastLayer = destinationImage->layers; lastLayer->next; lastLayer=lastLayer->next){}
    
    /* and then copy them all to the destination image, using the aperture translation table we just built */
    gerbv_image_copy_all_nets (sourceImage, destinationImage, lastLayer, lastState, transform, apertureNumberTable);
}

void
gerbv_net_mark_deleted(std::vector<gerbv_net_t> &netlist, size_t index) {
	assert (index < netlist.size());
	gerbv_net_t &currentNet = netlist[index];
	
	/* we have a match, so just zero out all the important data fields */
	currentNet.aperture = 0;
	currentNet.aperture_state = GERBV_APERTURE_STATE_OFF;
	
	/* if this is a polygon start, we need to erase all the rest of the
		 nets in this polygon too */
	if (currentNet.interpolation == GERBV_INTERPOLATION_PAREA_START){
		for (size_t i = index + 1; i < netlist.size(); i++){
			gerbv_net_t &tempNet = netlist[i];
			tempNet.aperture = 0;
			tempNet.aperture_state = GERBV_APERTURE_STATE_OFF;
			
			if (tempNet.interpolation == GERBV_INTERPOLATION_PAREA_END) {
				tempNet.interpolation = GERBV_INTERPOLATION_DELETED;
				break;
			}
			/* make sure we don't leave a polygon interpolation in, since
		  	 it will still draw if it is */
			tempNet.interpolation = GERBV_INTERPOLATION_DELETED;
		}
	}
	/* make sure we don't leave a polygon interpolation in, since
	   it will still draw if it is */
	currentNet.interpolation = GERBV_INTERPOLATION_DELETED;
}

void
gerbv_image::create_rectangle_object (double coordinateX,
		double coordinateY, double width, double height) {
	gerbv_image_t *const image = this;
	gerbv_net_t *currentNet;
	
	/* create the polygon start node */
	currentNet = &gerbv_netlist_append (image->netlist, nullptr, nullptr,
			image->layers, image->states);
	currentNet->interpolation = GERBV_INTERPOLATION_PAREA_START;
	
	/* go to start point (we need this to create correct RS274X export code) */
	currentNet = &gerbv_netlist_append (image->netlist, nullptr, nullptr,
			image->layers, image->states);
	currentNet->interpolation = GERBV_INTERPOLATION_LINEARx1;
	currentNet->aperture_state = GERBV_APERTURE_STATE_OFF;
	currentNet->start_x = coordinateX;
	currentNet->start_y = coordinateY;
	currentNet->stop_x = coordinateX;
	currentNet->stop_y = coordinateY;
	
	/* draw the 4 corners */
	currentNet = &gerbv_netlist_append (image->netlist, nullptr, nullptr,
			image->layers, image->states);
	currentNet->interpolation = GERBV_INTERPOLATION_LINEARx1;
	currentNet->aperture_state = GERBV_APERTURE_STATE_ON;
	currentNet->start_x = coordinateX;
	currentNet->start_y = coordinateY;
	currentNet->stop_x = coordinateX + width;
	currentNet->stop_y = coordinateY;
	gerber_update_min_and_max (&currentNet->boundingBox,currentNet->stop_x,currentNet->stop_y,
		0,0,0,0);
	gerber_update_image_min_max (&currentNet->boundingBox, 0, 0, image);
		
	currentNet = &gerbv_netlist_append (image->netlist, nullptr, nullptr,
			image->layers, image->states);
	currentNet->interpolation = GERBV_INTERPOLATION_LINEARx1;
	currentNet->aperture_state = GERBV_APERTURE_STATE_ON;
	currentNet->stop_x = coordinateX + width;
	currentNet->stop_y = coordinateY + height;
	gerber_update_min_and_max (&currentNet->boundingBox,currentNet->stop_x,currentNet->stop_y,
		0,0,0,0);
	gerber_update_image_min_max (&currentNet->boundingBox, 0, 0, image);
	
	currentNet = &gerbv_netlist_append (image->netlist, nullptr, nullptr,
			image->layers, image->states);
	currentNet->interpolation = GERBV_INTERPOLATION_LINEARx1;
	currentNet->aperture_state = GERBV_APERTURE_STATE_ON;
	currentNet->stop_x = coordinateX;
	currentNet->stop_y = coordinateY + height;
	gerber_update_min_and_max (&currentNet->boundingBox,currentNet->stop_x,currentNet->stop_y,
		0,0,0,0);
	gerber_update_image_min_max (&currentNet->boundingBox, 0, 0, image);
	
	currentNet = &gerbv_netlist_append (image->netlist, nullptr, nullptr,
			image->layers, image->states);
	currentNet->interpolation = GERBV_INTERPOLATION_LINEARx1;
	currentNet->aperture_state = GERBV_APERTURE_STATE_ON;
	currentNet->stop_x = coordinateX;
	currentNet->stop_y = coordinateY;
	gerber_update_min_and_max (&currentNet->boundingBox,currentNet->stop_x,currentNet->stop_y,
		0,0,0,0);
	gerber_update_image_min_max (&currentNet->boundingBox, 0, 0, image);
	
	/* create the polygon end node */
	currentNet = &gerbv_netlist_append (image->netlist, nullptr, nullptr,
			image->layers, image->states);
	currentNet->interpolation = GERBV_INTERPOLATION_PAREA_END;
	
	return;
}

bool
gerb_image_return_aperture_index (gerbv_image_t *image, double lineWidth, int *apertureIndex){
	gerbv_aperture_t *aperture=nullptr;
	int i;
		
	/* try to find an existing aperture that matches the requested width and type */
	for (i = 0; i < APERTURE_MAX; i++) {
		if (image->aperture[i] != nullptr) {
			if ((image->aperture[i]->type == GERBV_APTYPE_CIRCLE) &&
				(fabs (image->aperture[i]->parameter[0] - lineWidth) < 0.001)){
				aperture = image->aperture[i].get();
				*apertureIndex = i;
				break;
			}
		}
	}

	if (!aperture) {
		/* we didn't find a useable old aperture, so create a new one */
		if (!gerber_create_new_aperture (image, apertureIndex,
				GERBV_APTYPE_CIRCLE, lineWidth, 0)) {
			/* if we didn't succeed, then return */
			return false;
		}
	}
	return true;
}

void
gerbv_image::create_arc_object (double centerX, double centerY,
		double radius, double startAngle, double endAngle, double lineWidth,
		gerbv_aperture_type_t apertureType) {
	gerbv_image_t *const image = this;
	int apertureIndex;
	gerbv_net_t *currentNet;
	gerbv_cirseg_t cirSeg = {centerX, centerY, radius, radius, startAngle, endAngle};
	
	if (!gerb_image_return_aperture_index(image, lineWidth, &apertureIndex))
		return;
	
	/* draw the arc */
	currentNet = &gerbv_netlist_append (image->netlist, nullptr, nullptr,
			image->layers, image->states);
	currentNet->interpolation = GERBV_INTERPOLATION_CCW_CIRCULAR;
	currentNet->aperture_state = GERBV_APERTURE_STATE_ON;
	currentNet->aperture = apertureIndex;
	currentNet->start_x = centerX + (cos(DEG2RAD(startAngle)) * radius);
	currentNet->start_y = centerY + (sin(DEG2RAD(startAngle)) * radius);
	currentNet->stop_x = centerX + (cos(DEG2RAD(endAngle)) * radius);
	currentNet->stop_y = centerY + (sin(DEG2RAD(endAngle)) * radius);
	currentNet->cirseg = cirSeg;
	
	double angleDiff = currentNet->cirseg->angle2 - currentNet->cirseg->angle1;
	int i, steps = fabs(angleDiff);
	for (i=0; i<=steps; i++){
		double tempX = currentNet->cirseg->cp_x + currentNet->cirseg->width / 2.0 *
				cos (DEG2RAD(currentNet->cirseg->angle1 +
						(i*angleDiff)/steps));
		double tempY = currentNet->cirseg->cp_y + currentNet->cirseg->width / 2.0 *
				sin (DEG2RAD(currentNet->cirseg->angle1 +
						(i*angleDiff)/steps));
		gerber_update_min_and_max (&currentNet->boundingBox,
			       tempX, tempY,
			       lineWidth/2,lineWidth/2,
			       lineWidth/2,lineWidth/2);
	}
	gerber_update_image_min_max (&currentNet->boundingBox, 0, 0, image);	
	return;
}

void
gerbv_image::create_line_object (double startX, double startY,
		double endX, double endY, double lineWidth, gerbv_aperture_type_t apertureType) {
	gerbv_image_t *const image = this;
	int apertureIndex;
	gerbv_net_t *currentNet;
	
	if (!gerb_image_return_aperture_index(image, lineWidth, &apertureIndex))
		return;
	
	/* draw the line */
	currentNet = &gerbv_netlist_append (image->netlist, nullptr, nullptr,
			image->layers, image->states);
	currentNet->interpolation = GERBV_INTERPOLATION_LINEARx1;
	
	/* if the start and end coordinates are the same, use a "flash" aperture state */
	if ((fabs(startX - endX) < 0.001) && (fabs(startY - endY) < 0.001))
		currentNet->aperture_state = GERBV_APERTURE_STATE_FLASH;
	else
		currentNet->aperture_state = GERBV_APERTURE_STATE_ON;
	currentNet->aperture = apertureIndex;
	currentNet->start_x = startX;
	currentNet->start_y = startY;
	currentNet->stop_x = endX;
	currentNet->stop_y = endY;

	gerber_update_min_and_max (&currentNet->boundingBox,currentNet->stop_x,currentNet->stop_y,
		lineWidth/2,lineWidth/2,lineWidth/2,lineWidth/2);
	gerber_update_min_and_max (&currentNet->boundingBox,currentNet->start_x,currentNet->start_y,
		lineWidth/2,lineWidth/2,lineWidth/2,lineWidth/2);
	gerber_update_image_min_max (&currentNet->boundingBox, 0, 0, image);
	return;
}

size_t
gerbv_next_renderable_object(const std::vector<gerbv_net_t> &netlist,
		size_t index) {
	if (netlist[index].interpolation == GERBV_INTERPOLATION_PAREA_START) {
		/* if it's a polygon, step to the next non-polygon net */
		for (size_t i = index + 1; i < netlist.size(); i++){
			if (netlist[i].interpolation == GERBV_INTERPOLATION_PAREA_END) {
				return i + 1;
			}
		}
		return netlist.size();
	}
	else {
		return index + 1;
	}
}

void
gerbv_image::create_dummy_apertures() {
	gerbv_image_t *const parsed_image = this;
		
	for (gerbv_net_t &currentNet : parsed_image->netlist) {
		if (parsed_image->aperture[currentNet.aperture] == nullptr) {
			parsed_image->aperture[currentNet.aperture] = std::make_unique<gerbv_aperture_t>();
			parsed_image->aperture[currentNet.aperture]->type = GERBV_APTYPE_CIRCLE;
			parsed_image->aperture[currentNet.aperture]->parameter[0] = 0;
			parsed_image->aperture[currentNet.aperture]->parameter[1] = 0;
		}
	}
}

gerbv_net_t &
gerbv_netlist_append(std::vector<gerbv_net_t> &netlist,
		gerbv_layer_t *layer, gerbv_netstate_t *state,
		gerbv_layer_t *fallbackLayer, gerbv_netstate_t *fallbackState)
{
	/* Inherit layer/state from the previous net, or — while the list is
	 * still empty — from the fallback pair (the old sentinel node's
	 * values, which the parsers seed with the image's first layer/state). */
	gerbv_layer_t *prevLayer = fallbackLayer;
	gerbv_netstate_t *prevState = fallbackState;
	if (!netlist.empty()) {
		prevLayer = netlist.back().layer;
		prevState = netlist.back().state;
	}

	netlist.emplace_back();
	gerbv_net_t &newNet = netlist.back();
	newNet.layer = layer ? layer : prevLayer;
	newNet.state = state ? state : prevState;
	return newNet;
}

bool
gerbv_image_find_net(gerbv_image_t *image, gerbv_net_t *net,
		std::vector<gerbv_net_t> **netlist, size_t *index)
{
	for (size_t i = 0; i < image->netlist.size(); i++) {
		if (&image->netlist[i] == net) {
			if (netlist) *netlist = &image->netlist;
			if (index) *index = i;
			return true;
		}
	}
	for (int a = 0; a < APERTURE_MAX; a++) {
		if (image->aperture[a] == nullptr)
			continue;
		std::vector<gerbv_net_t> &block = image->aperture[a]->block_netlist;
		for (size_t i = 0; i < block.size(); i++) {
			if (&block[i] == net) {
				if (netlist) *netlist = &block;
				if (index) *index = i;
				return true;
			}
		}
	}
	return false;
}
