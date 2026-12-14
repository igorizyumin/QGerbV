/*
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2000-2003 Stefan Petersen (spe@stacken.kth.se)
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
 
 
/** \file gerbv.c
    \brief This file contains high-level functions for the libgerbv library
    \ingroup libgerbv
*/

#include "gerbv.h"
#include <cstdint>
#include <string_view>

#include <assert.h>
#include <stdlib.h>
#include <math.h>
#include <errno.h>

#include <filesystem>
#include <algorithm>

#ifdef HAVE_LIBGEN_H
# include <libgen.h> /* dirname */
#endif

#ifdef HAVE_STRING_H
# include <string.h>
#endif

#ifdef HAVE_UNISTD_H
# include <unistd.h>
#endif

#ifdef HAVE_GETOPT_H
# include <getopt.h>
#endif

#include "common.h"
#include "gerber.h"
#include "drill.h"
#include "selection.h"

#include "draw.h"

#include "pick-and-place.h"
#include "gerb_stats.h"
using enum draw_mode;
using enum gerbv_layertype_t;
using enum gerbv_render_types_t;


/* Directory portion of a path; a bare file name yields "." (matching the
 * old g_path_get_dirname() behaviour). */
static std::string
path_dirname(const char *path)
{
    std::string dir = std::filesystem::path(path).parent_path().string();
    if (dir.empty())
        dir = ".";
    return dir;
}

/* Final component of a path (matching g_path_get_basename()). */
static std::string
path_basename(const char *path)
{
    return std::filesystem::path(path).filename().string();
}

/** Return string name of gerbv_aperture_type_t aperture type. */
const char *gerbv_aperture_type_name(gerbv_aperture_type_t type)
{
	/* These are the names of the valid apertures.  Please keep this in
	 * sync with the gerbv_aperture_type_t enum defined in gerbv.h */
	const char *names[] = {
		N_("none"),
		N_("circle"),
		N_("rectangle"),
		N_("oval"),		/* ovular (obround) aperture */
		N_("polygon"),		/* polygon aperture */
		N_("macro"),		/* RS274X macro */
		N_("circle macro"),	/* RS274X circle macro */
		N_("outline macro"),	/* RS274X outline macro */
		N_("polygon macro"),	/* RS274X polygon macro */
		N_("moire macro"),	/* RS274X moire macro */
		N_("thermal macro"),	/* RS274X thermal macro */
		N_("line20 macro"),	/* RS274X line (code 20) macro */
		N_("line21 macro"),	/* RS274X line (code 21) macro */
		N_("line22 macro"),	/* RS274X line (code 22) macro */
		N_("block"),		/* block aperture (AB command) */
	};

	if (type >=0 && type < sizeof(names)/sizeof(names[0]))
		return names[type];

	return N_("<undefined>");
}

const char *gerbv_aperture_state_name(gerbv_aperture_state_t state)
{
	const char* names[] = {
		N_("off"),   /**< Off state */
		N_("on"),    /**< On state */
		N_("flash"), /**< Flash state */
	};

	if (state >= 0 && state < sizeof(names) / sizeof(names[0])) {
		return names[state];
	}

	return N_("<undefined>");
}

/** Return string name of gerbv_interpolation_t interpolation. */
const char *gerbv_interpolation_name(gerbv_interpolation_t interp)
{
	/* These are the names of the interpolation method.  Please keep this
	 * in sync with the gerbv_interpolation_t enum defined in gerbv.h */
	const char *names[] = {
		N_("1X linear"),
		N_("10X linear"),
		N_("0.1X linear"),
		N_("0.01X linear"),
		N_("CW circular"),
		N_("CCW circular"),
		N_("poly area start"),
		N_("poly area stop"),
		N_("deleted"),
	};

	if (interp >= 0 && interp < sizeof(names)/sizeof(names[0]))
		return names[interp];

	return N_("<undefined>");
}

#define NUMBER_OF_DEFAULT_COLORS 18
#define NUMBER_OF_DEFAULT_TRANSFORMATIONS 20

/* ------------------------------------------------------------------ */
static constexpr gerbv_layer_color defaultColors[NUMBER_OF_DEFAULT_COLORS] = {
	{115,115,222,177},
	{255,127,115,177},
	{193,0,224,177},
	{117,242,103,177},
	{0,195,195,177},
	{213,253,51,177},
	{209,27,104,177},
	{255,197,51,177},
	{186,186,186,177},
	{211,211,255,177},
	{253,210,206,177},
	{236,194,242,177},
	{208,249,204,177},
	{183,255,255,177},
	{241,255,183,177},
	{255,202,225,177},
	{253,238,197,177},
	{226,226,226,177}
};

/* ------------------------------------------------------------------ */
static constexpr gerbv_user_transformation_t defaultTransformations[NUMBER_OF_DEFAULT_TRANSFORMATIONS] = {
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},	
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},		
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},	
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
	{0,0,1,1,0,false,false,false},
};

/* ------------------------------------------------------------------ */
std::unique_ptr<gerbv_project_t>
gerbv_create_project (void) {
	std::unique_ptr<gerbv_project_t> returnProject = std::make_unique<gerbv_project_t>();
	
	/* default to using the current directory path for our starting guesses
		on future file loads */
	returnProject->path = std::filesystem::current_path().string();
	/* Will be updated to 0 when first Gerber is loaded */
	returnProject->last_loaded = -1;
	returnProject->check_before_delete = true;
	/* High quality is the default; the Qt frontend may override it from a
	   project file or the persisted application settings. */
	returnProject->renderType = static_cast<int>(GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY);

	return returnProject;
}

/* ------------------------------------------------------------------ */
gerbv_fileinfo_t::~gerbv_fileinfo()
{
}

/* ------------------------------------------------------------------ */
void 
gerbv_project::open_layer_from_filename(std::string_view filename)
{
	gerbv_project_t *const gerbvProject = this;
  int idx_loaded;
  const std::string filenameStr(filename);
  DPRINTF("Opening filename = {}", filenameStr.c_str());
  
  if (gerbvProject->open_image(filename, ++gerbvProject->last_loaded, false, nullptr, 0, true) == -1) {
    GERB_COMPILE_WARNING(_("Could not read \"%s\" (loaded %d)"),
		    filenameStr.c_str(), gerbvProject->last_loaded);
    gerbvProject->last_loaded--;
  } else {
    idx_loaded = gerbvProject->last_loaded;
    gerbvProject->file[idx_loaded]->layer_dirty = false;
    DPRINTF("     Successfully opened file!");	
  }
} /* gerbv_open_layer_from_filename */

/* ------------------------------------------------------------------ */
void 
gerbv_project::open_layer_from_filename_with_color(std::string_view filename,
		uint16_t red, uint16_t green, uint16_t blue, uint16_t alpha)
{
	gerbv_project_t *const gerbvProject = this;
  int idx_loaded;
  const std::string filenameStr(filename);
  DPRINTF("Opening filename = {}", filenameStr.c_str());
  
  if (gerbvProject->open_image(filename, ++gerbvProject->last_loaded, false, nullptr, 0, true) == -1) {
    GERB_COMPILE_WARNING(_("Could not read \"%s\" (loaded %d)"),
		    filenameStr.c_str(), gerbvProject->last_loaded);
    gerbvProject->last_loaded--;
  } else {
    idx_loaded = gerbvProject->last_loaded;
    gerbvProject->file[idx_loaded]->layer_dirty = false;
    gerbv_color_t colorTemplate = {red, green, blue};
    gerbvProject->file[idx_loaded]->color = colorTemplate;
    gerbvProject->file[idx_loaded]->alpha = alpha;
    DPRINTF("     Successfully opened file!");	
  }
} /* gerbv_open_layer_from_filename_with_color */  
    
/* ------------------------------------------------------------------ */
bool 
gerbv_project::save_layer_from_index(int index, std::string_view filename) 
{
	gerbv_project_t *const gerbvProject = this;
	gerbv_fileinfo_t *file = gerbvProject->file[index].get();
	const gerbv_user_transformation_t &trans = file->transform;

	switch (file->image->layertype) {
	case GERBV_LAYERTYPE_RS274X:
		/* NOTE: mirrored file is not yet supported */
		if (trans.mirrorAroundX || trans.mirrorAroundY) {
			GERB_COMPILE_ERROR(_("Exporting mirrored file "
						"is not supported!"));
			return false;
		}

		/* NOTE: inverted file is not yet supported */
		if (trans.inverted) {
			GERB_COMPILE_ERROR(_("Exporting inverted file "
						"is not supported!"));
			return false;
		}

		/* Propagate the exporter's failure: the file must not be
		   reported as saved (or marked clean) when the write failed */
		if (!gerbv_export_rs274x_file_from_image (filename,
				*file->image, trans))
			return false;
		break;

	case GERBV_LAYERTYPE_DRILL:
		/* NOTE: inverted file is not yet supported */
		if (trans.inverted) {
			GERB_COMPILE_ERROR(_("Exporting inverted file "
						"is not supported!"));
			return false;
		}

		/* Propagate the exporter's failure: the file must not be
		   reported as saved (or marked clean) when the write failed */
		if (!gerbv_export_drill_file_from_image (filename,
				*file->image, trans))
			return false;
		break;
	default:
		return false;
	}

	file->layer_dirty = false;

	return true;
}


/* ------------------------------------------------------------------ */
int
gerbv_project::revert_file(int idx){
	gerbv_project_t *const gerbvProject = this;
  int rv;
  
  rv = gerbvProject->open_image(gerbvProject->file[idx]->fullPathname.c_str(), idx, true, nullptr, 0, true);
  gerbvProject->file[idx]->layer_dirty = false;
  return rv;
}

/* ------------------------------------------------------------------ */
void 
gerbv_project::revert_all_files() 
{
	gerbv_project_t *const gerbvProject = this;
  int idx;
  
  for (idx = 0; idx <= gerbvProject->last_loaded; idx++) {
    if (gerbvProject->file[idx] && !gerbvProject->file[idx]->fullPathname.empty()) {
      (void) revert_file (idx);
      gerbvProject->file[idx]->layer_dirty = false;
    }
  }
} /* gerbv_revert_all_files */

/* ------------------------------------------------------------------ */
void 
gerbv_project::unload_layer(int index) 
{
	gerbv_project_t *const gerbvProject = this;

    /* Erase semantics: the old hand-rolled slide (delete, shift the later
     * layers down, null the final slot, decrement last_loaded) is exactly
     * vector::erase plus the last_loaded decrement.  Invariant kept:
     * file.size() >= last_loaded + 1 with slots [0, last_loaded] non-null. */
    gerbvProject->file.erase(gerbvProject->file.begin() + index);
    gerbvProject->last_loaded--;
    /* When the project becomes empty, restart the layer color sequence
     * so the next added layer gets the first (preferred) color again. */
    if (gerbvProject->last_loaded < 0) {
	gerbvProject->defaultColorIndex = 0;
    }
} /* gerbv_unload_layer */

/* ------------------------------------------------------------------ */
void 
gerbv_project::unload_all_layers() 
{
	gerbv_project_t *const gerbvProject = this;
    int index;

    /* Must count down since gerbv_unload_layer collapses
     * layers down.  Otherwise, layers slide past the index */
    for (index = gerbvProject->last_loaded ; index >= 0; index--) {
	if (gerbvProject->file[index] && !gerbvProject->file[index]->name.empty()) {
	    unload_layer(index);
	}
    }
    if (gerbvProject->last_loaded < 0) {
	gerbvProject->defaultColorIndex = 0;
    }
} /* gerbv_unload_all_layers */


/* ------------------------------------------------------------------ */
void 
gerbv_project::change_layer_order(int oldPosition, int newPosition) 
{
	gerbv_project_t *const gerbvProject = this;
    /* Move the layer at oldPosition to newPosition, shifting the layers
     * in between by one.  std::rotate only moves the unique_ptrs, so the
     * gerbv_fileinfo objects (and any raw borrows of them) stay put. */
    if (oldPosition < newPosition) {
	std::rotate(gerbvProject->file.begin() + oldPosition,
		gerbvProject->file.begin() + oldPosition + 1,
		gerbvProject->file.begin() + newPosition + 1);
    } else {
	std::rotate(gerbvProject->file.begin() + newPosition,
		gerbvProject->file.begin() + oldPosition,
		gerbvProject->file.begin() + oldPosition + 1);
    }
} /* gerbv_change_layer_order */


/* ------------------------------------------------------------------ */
int
gerbv_project::add_parsed_image(std::unique_ptr<gerbv_image_t> parsed_image,
			std::string_view filename, std::string_view baseName, int idx, int reload){
	gerbv_project_t *const gerbvProject = this;
    gerb_verify_error_t error = GERB_IMAGE_OK;
    int r, g, b; 
    
    DPRINTF("In open_image, now error check file....");
    error = gerbv_image_verify(parsed_image.get());

    if (error) {
	if (error & GERB_IMAGE_MISSING_NETLIST) {
	    GERB_COMPILE_ERROR(_("Missing netlist - aborting file read"));
	    return -1;
	}
	/* if the error was one of the following, try to open up the file anyways in case
	   the file is a poorly formatted RS-274X file */
	if (error & GERB_IMAGE_MISSING_FORMAT)
	    GERB_COMPILE_WARNING(_("Missing format in file...trying to load anyways\n"));
	if (error & GERB_IMAGE_MISSING_APERTURES) {
	    GERB_COMPILE_WARNING(_("Missing apertures/drill sizes...trying to load anyways\n"));
	    /* step through the file and check for aperture references. For each one found, create
	       a dummy aperture holder to visually draw something on the screen */
	    parsed_image->create_dummy_apertures();
	}
    }
    
    /*
     * If reload, just exchange the image. Else we have to allocate
     * a new memory before we define anything more.
     */
    if (reload) {
	gerbvProject->file[idx]->image = std::move(parsed_image);
	return 0;
    } else {
	/* Load new file. */
	gerbvProject->file[idx] = std::make_unique<gerbv_fileinfo_t>();
	gerbvProject->file[idx]->image = std::move(parsed_image);
    }
    
    /*
     * Store filename for eventual reload
     */
    gerbvProject->file[idx]->fullPathname = filename;
    gerbvProject->file[idx]->name = baseName;
    
    
    r = defaultColors[gerbvProject->defaultColorIndex % NUMBER_OF_DEFAULT_COLORS].red*257;
    g = defaultColors[gerbvProject->defaultColorIndex % NUMBER_OF_DEFAULT_COLORS].green*257;
    b = defaultColors[gerbvProject->defaultColorIndex % NUMBER_OF_DEFAULT_COLORS].blue*257;

    gerbv_color_t colorTemplate = {static_cast<uint16_t>(r),
				   static_cast<uint16_t>(g),
				   static_cast<uint16_t>(b)};
    gerbvProject->file[idx]->color = colorTemplate;
    gerbvProject->file[idx]->alpha = defaultColors[gerbvProject->defaultColorIndex % NUMBER_OF_DEFAULT_COLORS].alpha*257;
    gerbvProject->file[idx]->isVisible = true;
    gerbvProject->file[idx]->transform = defaultTransformations[gerbvProject->defaultColorIndex % NUMBER_OF_DEFAULT_TRANSFORMATIONS];
    /* update the number of files if we need to */
    if (gerbvProject->last_loaded <= idx) {
	gerbvProject->last_loaded = idx;
    }
    gerbvProject->defaultColorIndex++;
    return 1;
}

/* ------------------------------------------------------------------ */
int
gerbv_project::open_image(std::string_view filename, int idx, int reload,
		gerbv_HID_Attribute *fattr, int n_fattr, bool forceLoadFile)
{
	gerbv_project_t *const gerbvProject = this;
    std::unique_ptr<gerbv_image_t> parsed_image, parsed_image2;
    int retv = -1;
    bool isPnpFile = false, foundBinary;
    std::string filenameStr(filename);
    /* If we're reloading, we'll pass in our file format attribute list
     * since this is our hook for letting the user override the fileformat.
     */
    std::span<const gerbv_HID_Attribute> attr_list;
    if (reload)
	{
	    /* We're reloading so use the attribute list in memory */
	    attr_list = gerbvProject->file[idx]->image->info.attr_list;
	}
    else
	{
	    /* We're not reloading so use the attribute list read from the 
	     * project file if given, or an empty span otherwise.
	     */
	    attr_list = std::span<const gerbv_HID_Attribute>(fattr,
		    static_cast<size_t>(n_fattr));
	}
    /* if we don't have enough spots, then grow the file list by 2 to account for the possible 
       loading of two images for PNP files */
    if (static_cast<size_t>(idx+1) >= gerbvProject->file.size()) {
	gerbvProject->file.resize(gerbvProject->file.size() + 2);
    }
    
    DPRINTF("In open_image, about to try opening filename = {}", filenameStr.c_str());
    
    std::unique_ptr<gerb_file_t> fd = gerb_fopen(filenameStr.c_str());
    if (fd == nullptr) {
	GERB_COMPILE_ERROR(_("Trying to open \"%s\": %s"),
			filenameStr.c_str(), strerror(errno));
	return -1;
    }

    DPRINTF("In open_image, successfully opened file.  Now check its type....");
    /* Here's where we decide what file type we have */
    /* Note: if the file has some invalid characters in it but still appears to
       be a valid file, we check with the user if he wants to continue (only
       if user opens the layer from the menu...if from the command line, we go
       ahead and try to load it anyways) */

    if (gerber_is_rs274x_p(fd.get(), &foundBinary)) {
	DPRINTF("Found RS-274X file");
	if (!foundBinary || forceLoadFile) {
		/* figure out the directory path in case parse_gerb needs to
		 * load any include files */
		std::string currentLoadDirectory = path_dirname(filenameStr.c_str());
		parsed_image = parse_gerb(*fd, currentLoadDirectory.c_str());
	}
    } else if(drill_file_p(fd.get(), &foundBinary)) {
	DPRINTF("Found drill file");
	if (!foundBinary || forceLoadFile)
	    parsed_image = parse_drillfile(*fd, attr_list, reload, &gerbvProject->tool_table);
	
    } else if (pick_and_place_check_file_type(fd.get(), &foundBinary)) {
	DPRINTF("Found pick-n-place file");
	if (!foundBinary || forceLoadFile) {
		if (!reload) {
			PnpImages images =
				pick_and_place_parse_file_to_images(*fd, PnpSide::Top | PnpSide::Bottom);
			parsed_image = std::move(images.top);
			parsed_image2 = std::move(images.bottom);
		} else {
			switch (gerbvProject->file[idx]->image->layertype) {
			case GERBV_LAYERTYPE_PICKANDPLACE_TOP:
				/* Only the top image is re-parsed. */
				parsed_image = std::move(
					pick_and_place_parse_file_to_images(*fd, PnpSide::Top).top);
				break;
			case GERBV_LAYERTYPE_PICKANDPLACE_BOT:
				/* Only the bottom image is re-parsed; it replaces the
				 * layer in the idx slot, like the top case. */
				parsed_image = std::move(
					pick_and_place_parse_file_to_images(*fd, PnpSide::Bottom).bottom);
				break;
			default:
				GERB_COMPILE_ERROR(_("%s: unknown pick-and-place board side to reload"), filenameStr.c_str());
			}
		}
			
		isPnpFile = true;
	}
    } else if (gerber_is_rs274d_p(fd.get())) {
	std::string str = gerbv_format(_("Most likely found a RS-274D file "
			"\"%s\" ... trying to open anyways\n"), filenameStr.c_str());
	DPRINTF("{}", str.c_str());
	GERB_COMPILE_WARNING("%s", str.c_str());

	if (!foundBinary || forceLoadFile) {
		/* figure out the directory path in case parse_gerb needs to
		 * load any include files */
		std::string currentLoadDirectory = path_dirname(filenameStr.c_str());
		parsed_image = parse_gerb(*fd, currentLoadDirectory.c_str());
	}
    } else {
	/* This is not a known file */
	DPRINTF("Unknown filetype");
	GERB_COMPILE_ERROR(_("%s: Unknown file type."), filenameStr.c_str());
    }
    
    if (parsed_image == nullptr) {
	return -1;
    }

    /* Warn if the file parsed successfully but contains no geometry */
    if (parsed_image->netlist.empty()) {
	if (parsed_image->layertype == GERBV_LAYERTYPE_DRILL) {
	    gerbv_stats_printf(
		parsed_image->drill_stats.error_list,
		GERBV_MESSAGE_WARNING, -1,
		_("File \"%s\" contains no drill hits or routes"),
		filenameStr.c_str());
	} else {
	    gerbv_stats_printf(
		parsed_image->gerbv_stats.error_list,
		GERBV_MESSAGE_WARNING, -1,
		_("File \"%s\" contains no drawing elements"),
		filenameStr.c_str());
	}
    }

    /* strip the filename to the base */
    std::string baseName = path_basename(filenameStr.c_str());
    std::string displayedName = isPnpFile ? baseName + _(" (top)") : baseName;
    retv = add_parsed_image (std::move(parsed_image), filename, displayedName.c_str(), idx, reload);

    /* Set layer_dirty flag to false */
    gerbvProject->file[idx]->layer_dirty = false;

    /* for PNP place files, we may need to add a second image for the other
       board side */
    if (parsed_image2) {
	/* strip the filename to the base */
	std::string baseName = path_basename(filenameStr.c_str());
	std::string displayedName = baseName + _(" (bottom)");
	retv = add_parsed_image (std::move(parsed_image2), filename, displayedName.c_str(), idx + 1, reload);
    }

    return retv;
} /* open_image */

bool
gerbv_is_loadable_file(std::string_view filename)
{
    std::unique_ptr<gerb_file_t> fd = gerb_fopen(std::string(filename).c_str());
    bool foundBinary;

    if (fd == nullptr)
	return false;

    bool loadable = gerber_is_rs274x_p(fd.get(), &foundBinary)
		     || drill_file_p(fd.get(), &foundBinary)
		     || pick_and_place_check_file_type(fd.get(), &foundBinary)
		     || gerber_is_rs274d_p(fd.get());

    return loadable;
}

std::unique_ptr<gerbv_image_t>
gerbv_create_excellon_image_from_filename (std::string_view filename)
{
    const std::string filenameStr(filename);

    std::unique_ptr<gerb_file_t> fd = gerb_fopen(filenameStr.c_str());
    if (fd == nullptr) {
        GERB_COMPILE_ERROR(_("Trying to open \"%s\": %s"),
                filenameStr.c_str(), strerror(errno));
        return nullptr;
    }
    /* No project context here, so no tool table is available to the parser. */
    return parse_drillfile(*fd, {}, 0, nullptr);
} /* gerbv_create_excellon_image_from_filename */

std::unique_ptr<gerbv_image_t>
gerbv_create_rs274x_image_from_filename (std::string_view filename){
	const std::string filenameStr(filename);
	
	std::unique_ptr<gerb_file_t> fd = gerb_fopen(filenameStr.c_str());
	if (fd == nullptr) {
		GERB_COMPILE_ERROR(_("Trying to open \"%s\": %s"),
				filenameStr.c_str(), strerror(errno));
		return nullptr;
	}
	std::string currentLoadDirectory = path_dirname(filenameStr.c_str());
	return parse_gerb(*fd, currentLoadDirectory.c_str());
}

static inline int isnormal_or_zero(double x)
{
	int cl = fpclassify(x);
	return cl == FP_NORMAL || cl == FP_ZERO;
}

/* ------------------------------------------------------------------ */
void
gerbv_project::get_boundingbox(gerbv_render_size_t *boundingbox)
{
	gerbv_project_t *const gerbvProject = this;
	double x1=HUGE_VAL,y1=HUGE_VAL, x2=-HUGE_VAL,y2=-HUGE_VAL;
	int i;
	gerbv_image_info_t *info;
	double minX, minY, maxX, maxY;
	
	for(i = 0; i <= gerbvProject->last_loaded; i++) {
		if (gerbvProject->file[i] && gerbvProject->file[i]->isVisible){
			
			
			info = &gerbvProject->file[i]->image->info;
			/* 
			* Find the biggest image and use as a size reference
			*/
			/* cairo info already has offset calculated into min/max */
			
			minX = info->min_x;
			minY = info->min_y;
			maxX = info->max_x;
			maxY = info->max_y;

			if (!isnormal_or_zero(minX) || !isnormal_or_zero(minY)
			 || !isnormal_or_zero(maxX) || !isnormal_or_zero(maxY)) {
				continue;
			}

			/* transform the bounding box based on the user transform */
			cairo_matrix_t fullMatrix;
			cairo_matrix_init (&fullMatrix, 1, 0, 0, 1, 0, 0);

			cairo_matrix_translate (&fullMatrix, gerbvProject->file[i]->transform.translateX,
				gerbvProject->file[i]->transform.translateY);
			// don't use mirroring for the scale matrix
			double scaleX = gerbvProject->file[i]->transform.scaleX;
			double scaleY = gerbvProject->file[i]->transform.scaleY;
			if (gerbvProject->file[i]->transform.mirrorAroundX)
				scaleY *= -1;
			if (gerbvProject->file[i]->transform.mirrorAroundY)
				scaleX *= -1;
			cairo_matrix_scale (&fullMatrix, scaleX, scaleY);
			cairo_matrix_rotate (&fullMatrix, gerbvProject->file[i]->transform.rotation);	
			
			cairo_matrix_transform_point (&fullMatrix, &minX, &minY);
			cairo_matrix_transform_point (&fullMatrix, &maxX, &maxY);
			/* compare to both min and max, since a mirror transform may have made the "max"
			    number smaller than the "min" */
			x1 = std::min(x1, minX);
			x1 = std::min(x1, maxX);
			y1 = std::min(y1, minY);
			y1 = std::min(y1, maxY);
			x2 = std::max(x2, minX);
			x2 = std::max(x2, maxX);
			y2 = std::max(y2, minY);
			y2 = std::max(y2, maxY);
		}
	}
	/* NOTE: y1 tracks the minimum Y and y2 the maximum, so "top" is given
	   the minimum here - the opposite of the bottom=min/top=max convention
	   that gerber_update_min_and_max() enforces for per-net boxes.  Every
	   consumer of this function (zoom_to_fit_display and
	   translate_to_fit_display here, autoscale() in export-image.cpp,
	   qt/Export.cpp and qt/main.cpp) is written against this inverted
	   layout and computes heights as bottom-top, so swapping the two
	   assignments would break all of them; a real convention fix has to
	   change the consumers in the same commit. */
	boundingbox->left    = x1;
	boundingbox->right   = x2;
	boundingbox->top    = y1;
	boundingbox->bottom = y2;
}

/* ------------------------------------------------------------------ */
void
gerbv_project::zoom_to_fit_display(gerbv_render_info_t &renderInfo)
{
	gerbv_project_t *const gerbvProject = this;
	gerbv_render_size_t bb;
	double width, height;
	double x_scale, y_scale;

	/* Grab maximal width and height of all layers */
	gerbvProject->get_boundingbox(&bb);
	width = bb.right - bb.left;
	height = bb.bottom - bb.top;
	/* add in a 5% buffer around the drawing */
	width *= 1.05;
	height *=1.05;

	/* if the values aren't sane (probably we have no models loaded), then
	   put in some defaults */
	if (!isnormal(width)||!isnormal(height)||((width < 0.01) && (height < 0.01))) {
		renderInfo.lowerLeftX = 0.0;
		renderInfo.lowerLeftY = 0.0;
		renderInfo.scaleFactorX = 200;
		renderInfo.scaleFactorY = renderInfo.scaleFactorX;
		return;
	}
	/*
	* Calculate scale for both x axis and y axis
	*/
	x_scale = renderInfo.displayWidth / width;
	y_scale = renderInfo.displayHeight / height;
	/*
	* Take the scale that fits both directions with some extra checks
	*/
	renderInfo.scaleFactorX = std::min(x_scale, y_scale);
	renderInfo.scaleFactorX = std::min(static_cast<double>(GERBV_SCALE_MAX),
			renderInfo.scaleFactorX);
	renderInfo.scaleFactorX = std::max(static_cast<double>(GERBV_SCALE_MIN),
			renderInfo.scaleFactorX);
	renderInfo.scaleFactorY = renderInfo.scaleFactorX;
	renderInfo.lowerLeftX = ((bb.left + bb.right) / 2.0) -
		(static_cast<double>(renderInfo.displayWidth) / 2.0 / renderInfo.scaleFactorX);
	renderInfo.lowerLeftY = ((bb.top + bb.bottom) / 2.0) -
		(static_cast<double>(renderInfo.displayHeight) / 2.0 / renderInfo.scaleFactorY);
}

/* ------------------------------------------------------------------ */
void
gerbv_project::translate_to_fit_display(gerbv_render_info_t &renderInfo) {
	gerbv_project_t *const gerbvProject = this;
	gerbv_render_size_t bb;

	/* Grab maximal width and height of all layers */
	gerbvProject->get_boundingbox(&bb);
	renderInfo.lowerLeftX = ((bb.left + bb.right) / 2.0) -
		(static_cast<double>(renderInfo.displayWidth) / 2.0 / renderInfo.scaleFactorX);
	renderInfo.lowerLeftY = ((bb.top + bb.bottom) / 2.0) -
		(static_cast<double>(renderInfo.displayHeight) / 2.0 / renderInfo.scaleFactorY);
}

/* ------------------------------------------------------------------ */
void
gerbv_project::render_all_layers_to_cairo_target_for_vector_output(cairo_t *cr,
		const gerbv_render_info_t &renderInfo) const
{
	const gerbv_project_t *const gerbvProject = this;
	const gerbv_color_t *bg = &gerbvProject->background;
	int i;
	double r, g, b;

	gerbv_render_cairo_set_scale_and_translation (cr, renderInfo);

	/* Fill the background with the appropriate not white and not black
	 * color for backward culpability. */ 
	if ((bg->red != 0xffff || bg->green != 0xffff || bg->blue != 0xffff)
	 && (bg->red != 0x0000 || bg->green != 0x0000 || bg->blue != 0x0000)) {
		r = static_cast<double>(bg->red)/UINT16_MAX;
		g = static_cast<double>(bg->green)/UINT16_MAX;
		b = static_cast<double>(bg->blue)/UINT16_MAX;
		cairo_set_source_rgba (cr, r, g, b, 1);
		cairo_paint (cr);

		/* Set cairo user data with background color information, to be
		 * used for clear color. */
		cairo_set_user_data (cr, reinterpret_cast<cairo_user_data_key_t *>(0), &r, nullptr);
		cairo_set_user_data (cr, reinterpret_cast<cairo_user_data_key_t *>(1), &g, nullptr);
		cairo_set_user_data (cr, reinterpret_cast<cairo_user_data_key_t *>(2), &b, nullptr);
	}

	for (i = gerbvProject->last_loaded; i >= 0; i--) {
		if (gerbvProject->file[i] && gerbvProject->file[i]->isVisible) {
			gerbv_render_layer_to_cairo_target_without_transforming(
					cr, *gerbvProject->file[i], i,
					renderInfo, false);
		}
	}
}

/* ------------------------------------------------------------------ */
void
gerbv_project::render_all_layers_to_cairo_target(cairo_t *cr,
		const gerbv_render_info_t &renderInfo) const
{
	const gerbv_project_t *const gerbvProject = this;
	int i;

	/* Fill the background with the appropriate color. */
	cairo_set_source_rgba (cr,
			static_cast<double>(gerbvProject->background.red)/UINT16_MAX,
			static_cast<double>(gerbvProject->background.green)/UINT16_MAX,
			static_cast<double>(gerbvProject->background.blue)/UINT16_MAX, 1);
	cairo_paint (cr);

	for (i = gerbvProject->last_loaded; i >= 0; i--) {
		if (gerbvProject->file[i] && gerbvProject->file[i]->isVisible) {
			cairo_push_group (cr);
			gerbv_render_layer_to_cairo_target (cr,
					*gerbvProject->file[i], i, renderInfo);
			cairo_pop_group_to_source (cr);
			cairo_paint_with_alpha (cr, static_cast<double>(
					gerbvProject->file[i]->alpha)/UINT16_MAX);
		}
	}
}

/* ------------------------------------------------------------------ */
void
gerbv_render_layer_to_cairo_target (cairo_t *cr, const gerbv_fileinfo_t &fileInfo,
						int layerIndex,
						const gerbv_render_info_t &renderInfo) {
	gerbv_render_cairo_set_scale_and_translation(cr, renderInfo);
	gerbv_render_layer_to_cairo_target_without_transforming(cr, fileInfo, layerIndex, renderInfo, true);
}

/* ------------------------------------------------------------------ */
void
gerbv_render_cairo_set_scale_and_translation(cairo_t *cr, const gerbv_render_info_t &renderInfo){
	double translateX, translateY;
	
	translateX = (renderInfo.lowerLeftX * renderInfo.scaleFactorX);
	translateY = (renderInfo.lowerLeftY * renderInfo.scaleFactorY);
	
	if (renderInfo.renderType == GERBV_RENDER_TYPE_CAIRO_NORMAL) {
		cairo_set_tolerance (cr, 1.0);
		cairo_set_antialias (cr, CAIRO_ANTIALIAS_NONE);
	}
	else if (renderInfo.renderType == GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY) {
		cairo_set_tolerance (cr, 0.1);
		cairo_set_antialias (cr, CAIRO_ANTIALIAS_DEFAULT);
	}

	/* translate the draw area before drawing.  We must translate the whole
	   drawing down an additional displayHeight to account for the negative
	   y flip done later */
	cairo_translate (cr, -translateX, translateY + renderInfo.displayHeight);
	/* scale the drawing by the specified scale factor (inverting y since
		cairo y axis points down) */
	cairo_scale (cr, renderInfo.scaleFactorX, -renderInfo.scaleFactorY);
}

/* ------------------------------------------------------------------ */
void
gerbv_render_layer_to_cairo_target_without_transforming(cairo_t *cr, const gerbv_fileinfo_t &fileInfo, int layerIndex, const gerbv_render_info_t &renderInfo, bool pixelOutput) {
	cairo_set_source_rgba (cr, static_cast<double>(fileInfo.color.red)/UINT16_MAX,
		static_cast<double>(fileInfo.color.green)/UINT16_MAX,
		static_cast<double>(fileInfo.color.blue)/UINT16_MAX, 1);
	
	/* translate, rotate, and modify the image based on the layer-specific transformation struct */
	cairo_save (cr);
	
	draw_image_to_cairo_target (cr, fileInfo.image.get(),
		1.0/std::max(renderInfo.scaleFactorX, renderInfo.scaleFactorY), DRAW_IMAGE, layerIndex, nullptr,
		renderInfo, true, fileInfo.transform, pixelOutput);
	cairo_restore (cr);
}

/* Make a copy of an attribute list; the struct copy deep-copies the
 * std::string members, so the copy owns all its memory independently. */
std::vector<gerbv_HID_Attribute>
gerbv_attribute_dup (std::span<const gerbv_HID_Attribute> attributeList)
{
  return std::vector<gerbv_HID_Attribute>(attributeList.begin(),
					  attributeList.end());
}

gerbv_fileinfo_t *
gerbv_get_fileinfo_for_image(const gerbv_image_t *image,
		const gerbv_project_t *project)
{
	int i;

	for (i = 0; i <= project->last_loaded; i++) {
		if (project->file[i]->image.get() == image)
			return project->file[i].get();
	}

	return nullptr;	
}

void
gerbv_rotate_coord(double *x, double *y, double rad)
{
	double x0 = *x;

	*x = x0*cos(rad) - *y*sin(rad);
	*y = x0*sin(rad) + *y*cos(rad);
}

void
gerbv_transform_coord(double *x, double *y,
			const gerbv_user_transformation_t *trans)
{

	*x = trans->scaleX * *x;
	*y = trans->scaleY * *y;

	gerbv_rotate_coord(x, y, trans->rotation);

	if (trans->mirrorAroundY)
		*x = -*x;

	if (trans->mirrorAroundX)
		*y = -*y;

	*x += trans->translateX;
	*y += trans->translateY;
}

int
gerbv_transform_coord_for_image(double *x, double *y,
		const gerbv_image_t *image, const gerbv_project_t *project)
{
	gerbv_fileinfo_t *fileinfo =
		gerbv_get_fileinfo_for_image(image, project);

	if (fileinfo == nullptr) {
		DPRINTF("{}(): NULL fileinfo", __func__);
		return -1;
	}

	gerbv_transform_coord(x, y, &fileinfo->transform);

	return 0;
}

bool
gerbv_endswith(std::string_view path, std::string_view ext) {
    return path.ends_with(ext);
}
