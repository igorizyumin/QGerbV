/*
 * gEDA - GNU Electronic Design Automation
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2000-2002 Stefan Petersen (spe@stacken.kth.se)
 *
 * Contributed by Dino Ghilardi <dino.ghilardi@ieee.org> 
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

/** \file export-image.c
    \brief This file contains image exporting functions for exporting to PNG, PDF, SVG, and Postscript formats
    \ingroup libgerbv
*/

#include "gerbv.h"
#include "common.h"

#include <math.h>
#include <unistd.h>
#include "draw.h"
#include "export-svg.h"
#include <cairo.h>
#include <cairo-pdf.h>
#include <cairo-ps.h>
#include <cairo-svg.h>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <vector>
using enum gerbv_render_types_t;


/* Small RAII guards: destroy the cairo context/surface when the enclosing
 * scope exits, including on early-return error paths. */
struct CairoSurfaceGuard {
	cairo_surface_t *surface;
	~CairoSurfaceGuard () { cairo_surface_destroy (surface); }
};
struct CairoContextGuard {
	cairo_t *context;
	~CairoContextGuard () { cairo_destroy (context); }
};

static bool
exportimage_extract_svg_inner_content (const char *svgText, std::string &out) {
	const char *svgOpen;
	const char *svgOpenEnd;
	const char *svgClose;

	if (svgText == nullptr) {
		return false;
	}

	svgOpen = strstr (svgText, "<svg");
	if (svgOpen == nullptr) {
		return false;
	}

	svgOpenEnd = strchr (svgOpen, '>');
	if (svgOpenEnd == nullptr) {
		return false;
	}

	std::string rest (svgOpenEnd);
	size_t closePos = rest.rfind ("</svg>");
	svgClose = closePos == std::string::npos ? nullptr
			: svgOpenEnd + static_cast<long> (closePos);
	if (svgClose == nullptr || svgClose <= svgOpenEnd) {
		return false;
	}

	out.assign (svgOpenEnd + 1, static_cast<size_t> (svgClose - (svgOpenEnd + 1)));
	return true;
}

static void
exportimage_append_svg_background (std::string &svgOut, const gerbv_project_t &gerbvProject) {
	const gerbv_color_t *bg = &gerbvProject.background;

	/*
	 * Keep background behavior aligned with existing vector export: we only emit
	 * a background rectangle for non-white/non-black colors, so pure white/black
	 * stay transparent like the non-layered SVG path.
	 */
	if ((bg->red == 0xffff && bg->green == 0xffff && bg->blue == 0xffff)
	 || (bg->red == 0x0000 && bg->green == 0x0000 && bg->blue == 0x0000)) {
		return;
	}

	svgOut += gerbv_format(
		"  <rect x=\"0\" y=\"0\" width=\"100%%\" height=\"100%%\" fill=\"rgb(%u,%u,%u)\" />\n",
		bg->red / 257, bg->green / 257, bg->blue / 257);
}

static void
exportimage_render_layer_to_svg_file (const gerbv_fileinfo_t &fileInfo,
		int layerIndex,
		const gerbv_render_info_t &renderInfo, const char *filename) {
	cairo_surface_t *cSurface = cairo_svg_surface_create (filename,
		renderInfo.displayWidth, renderInfo.displayHeight);
	CairoSurfaceGuard surfaceGuard {cSurface};
	cairo_t *cairoTarget = cairo_create (cSurface);
	CairoContextGuard contextGuard {cairoTarget};

	gerbv_render_cairo_set_scale_and_translation (cairoTarget, renderInfo);
	gerbv_render_layer_to_cairo_target_without_transforming (cairoTarget,
		fileInfo, layerIndex, renderInfo, false);
}

static void
exportimage_render_svg_layers_from_project (const gerbv_project_t &gerbvProject,
		const gerbv_render_info_t &renderInfo, const char *filename) {
	std::string svgOut;
	bool hadError = false;
	int i;

	svgOut += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
	svgOut += gerbv_format(
		"<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:inkscape=\"http://www.inkscape.org/namespaces/inkscape\" version=\"1.1\" width=\"%d\" height=\"%d\" viewBox=\"0 0 %d %d\">\n",
		renderInfo.displayWidth, renderInfo.displayHeight,
		renderInfo.displayWidth, renderInfo.displayHeight);

	exportimage_append_svg_background (svgOut, gerbvProject);

	for (i = gerbvProject.last_loaded; i >= 0; i--) {
		const gerbv_fileinfo_t *fileInfo = gerbvProject.file[i].get();
		std::string tmpSvgName;
		std::string tmpSvgText;
		std::string innerSvg;
		std::string layerLabelEscaped;
		int tmpFd;

		if (fileInfo == nullptr || !fileInfo->isVisible) {
			continue;
		}

		{
			std::string tmpl = (std::filesystem::temp_directory_path() /
					      "gerbv-svg-layer-XXXXXX").string();
			std::vector<char> tmplBuf(tmpl.begin(), tmpl.end());
			tmplBuf.push_back('\0');
			tmpFd = mkstemp (tmplBuf.data());
			if (tmpFd < 0) {
				GERB_COMPILE_ERROR (_("Exporting error to file \"%s\""), filename);
				hadError = true;
				break;
			}
			tmpSvgName.assign (tmplBuf.data());
		}

		struct TempFileGuard {
			std::string &name;
			~TempFileGuard () {
				std::filesystem::remove (name);
			}
		} tempFileGuard {tmpSvgName};
		close (tmpFd);

		exportimage_render_layer_to_svg_file (*fileInfo, i, renderInfo, tmpSvgName.c_str ());

		{
			std::ifstream svgTmpFile (tmpSvgName, std::ios::in | std::ios::binary);
			if (!svgTmpFile) {
				GERB_COMPILE_ERROR (_("Exporting error to file \"%s\""), filename);
				hadError = true;
				break;
			}
			tmpSvgText.assign (std::istreambuf_iterator<char> (svgTmpFile),
					   std::istreambuf_iterator<char> ());
		}

		if (!exportimage_extract_svg_inner_content (tmpSvgText.c_str (), innerSvg)) {
			GERB_COMPILE_ERROR (_("Exporting error to file \"%s\""), filename);
			hadError = true;
			break;
		}

		layerLabelEscaped = gerbv_xml_escape (
			fileInfo->name.empty () ? _("Unnamed layer") : fileInfo->name.c_str ());

		svgOut += gerbv_format(
			"  <g inkscape:groupmode=\"layer\" inkscape:label=\"%s\">\n",
			layerLabelEscaped.c_str());
		svgOut += innerSvg;
		svgOut += "\n";
		svgOut += "  </g>\n";

	}

	svgOut += "</svg>\n";

	if (!hadError) {
		std::ofstream svgFile (filename, std::ios::out | std::ios::binary | std::ios::trunc);
		bool writeOk = svgFile.is_open ();
		if (writeOk) {
			svgFile.write (svgOut.data (), static_cast<std::streamsize> (svgOut.size ()));
			writeOk = static_cast<bool> (svgFile);
			svgFile.close ();
		}
		if (!writeOk) {
			GERB_COMPILE_ERROR (_("Exporting error to file \"%s\""), filename);
		}
	}
}

void exportimage_render_to_surface_and_destroy (const gerbv_project_t &gerbvProject,
		cairo_surface_t *cSurface, const gerbv_render_info_t &renderInfo, const char* filename) {
	CairoSurfaceGuard surfaceGuard {cSurface};
	cairo_t *cairoTarget = cairo_create (cSurface);
	CairoContextGuard contextGuard {cairoTarget};

	gerbvProject.render_all_layers_to_cairo_target_for_vector_output (cairoTarget, renderInfo);
}

gerbv_render_info_t gerbv_project::autoscale() {
	gerbv_project_t *const gerbvProject = this;
	gerbv_render_size_t bb;
	gerbvProject->get_boundingbox(&bb);
	// add a border around the bounding box
	float tempWidth = bb.right  - bb.left;
	float tempHeight = bb.bottom - bb.top;
	bb.right += (tempWidth*0.05);
	bb.left -= (tempWidth*0.05);
	bb.bottom += (tempHeight*0.05);
	bb.top -= (tempHeight*0.05);
	float width  = bb.right  - bb.left + 0.001;	// Plus a little extra to prevent from 
	float height = bb.bottom - bb.top + 0.001; // missing items due to round-off errors

	gerbv_render_info_t renderInfo = {72, 72, bb.left, bb.top,
		GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY,
		static_cast<int>(width * 72), static_cast<int>(height * 72)};
	return renderInfo;
}

void gerbv_project::export_png_autoscaled(int widthInPixels, int heightInPixels, std::string_view filename) {
	gerbv_project_t *const gerbvProject = this;
	gerbv_render_info_t renderInfo = {1, 1, 0, 0,
		GERBV_RENDER_TYPE_CAIRO_HIGH_QUALITY,
		widthInPixels, heightInPixels};

	zoom_to_fit_display(renderInfo);
	export_png(renderInfo, filename);
}

void gerbv_project::export_png(const gerbv_render_info_t &renderInfo, std::string_view filename) {
	gerbv_project_t *const gerbvProject = this;
	const std::string filenameStr(filename);
	cairo_surface_t *cSurface = cairo_image_surface_create  (CAIRO_FORMAT_ARGB32,
                                                         renderInfo.displayWidth, renderInfo.displayHeight);
	CairoSurfaceGuard surfaceGuard {cSurface};
	cairo_t *cairoTarget = cairo_create (cSurface);
	CairoContextGuard contextGuard {cairoTarget};
	render_all_layers_to_cairo_target(cairoTarget, renderInfo);
	if (CAIRO_STATUS_SUCCESS != cairo_surface_write_to_png (cSurface, filenameStr.c_str())) {
		GERB_COMPILE_ERROR (_("Exporting error to file \"%s\""), filenameStr.c_str());
	}
}

void gerbv_project::export_pdf_autoscaled(std::string_view filename) {
	gerbv_project_t *const gerbvProject = this;
	gerbv_render_info_t renderInfo = autoscale();
	export_pdf(renderInfo, filename);
}

void gerbv_project::export_pdf(const gerbv_render_info_t &renderInfo, std::string_view filename) {
	gerbv_project_t *const gerbvProject = this;
	const std::string filenameStr(filename);
	cairo_surface_t *cSurface = cairo_pdf_surface_create (filenameStr.c_str(), renderInfo.displayWidth,
								renderInfo.displayHeight);

      exportimage_render_to_surface_and_destroy (*gerbvProject, cSurface, renderInfo, filenameStr.c_str());
}

void gerbv_project::export_postscript_autoscaled(std::string_view filename) {
	gerbv_project_t *const gerbvProject = this;
	gerbv_render_info_t renderInfo = autoscale();
	export_postscript(renderInfo, filename);
}

void gerbv_project::export_postscript(const gerbv_render_info_t &renderInfo, std::string_view filename) {
	gerbv_project_t *const gerbvProject = this;
	const std::string filenameStr(filename);
	cairo_surface_t *cSurface = cairo_ps_surface_create (filenameStr.c_str(), renderInfo.displayWidth,
								renderInfo.displayHeight);
      exportimage_render_to_surface_and_destroy (*gerbvProject, cSurface, renderInfo, filenameStr.c_str());
}

void gerbv_project::export_svg_autoscaled(std::string_view filename) {
	gerbv_project_t *const gerbvProject = this;
	gerbv_render_info_t renderInfo = autoscale();
	export_svg_with_options(renderInfo, filename, false);
}

void gerbv_project::export_svg(const gerbv_render_info_t &renderInfo, std::string_view filename) {
	gerbv_project_t *const gerbvProject = this;
	export_svg_with_options(renderInfo, filename, false);
}

void gerbv_project::export_svg_autoscaled_with_options(std::string_view filename, bool exportLayersAsSvgLayers) {
	gerbv_project_t *const gerbvProject = this;
	gerbv_render_info_t renderInfo = autoscale();
	export_svg_with_options(renderInfo, filename, exportLayersAsSvgLayers);
}

void gerbv_project::export_svg_with_options(const gerbv_render_info_t &renderInfo, std::string_view filename,
		bool exportLayersAsSvgLayers) {
	gerbv_project_t *const gerbvProject = this;
	const std::string filenameStr(filename);
	/* Use the optimized SVG writer unless Cairo SVG is explicitly requested */
	if (!gerbvProject->use_cairo_svg) {
		export_svg_render_project (*gerbvProject, renderInfo, filenameStr.c_str(),
			exportLayersAsSvgLayers);
		return;
	}

	/* Legacy Cairo SVG path */
	if (exportLayersAsSvgLayers) {
		exportimage_render_svg_layers_from_project (*gerbvProject, renderInfo, filenameStr.c_str());
		return;
	}

	cairo_surface_t *cSurface = cairo_svg_surface_create (filenameStr.c_str(), renderInfo.displayWidth,
								renderInfo.displayHeight);
      exportimage_render_to_surface_and_destroy (*gerbvProject, cSurface, renderInfo, filenameStr.c_str());
}
