/*
 * gEDA - GNU Electronic Design Automation
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2026 Source Parts contributors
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

/** \file export-svg.h
    \brief Header for optimized SVG export that bypasses Cairo's SVG surface
    \ingroup libgerbv
*/

#ifndef EXPORT_SVG_H
#define EXPORT_SVG_H

#include "gerbv.h"

#include <string>

#define SVG_MAX_STYLES 256
#define SVG_COORD_PRECISION 3

/** A unique fill/stroke style, emitted once in <style> and referenced by class name */
struct svg_style_class {
	double fill_r, fill_g, fill_b;
	double stroke_r, stroke_g, stroke_b;
	double stroke_width;
	int    stroke_linecap;       /* 0=butt, 1=round, 2=square */
	bool has_fill;
	bool has_stroke;
	std::string class_name;          /* "c0", "c1", ... */
};
using svg_style_class_t = svg_style_class;

/** Registry of all unique styles discovered during rendering */
struct svg_style_registry {
	svg_style_class_t classes[SVG_MAX_STYLES];
	int count;
};
using svg_style_registry_t = svg_style_registry;

/** Main context for the custom SVG writer */
struct svg_writer_ctx {
	std::string            body;
	std::string            defs;       /* <defs> content: styles + aperture symbols */
	svg_style_registry_t  styles;
	const gerbv_render_info_t  *renderInfo;
	int                  id_counter;
	double               bg_r, bg_g, bg_b;
	int                  indent;
};
using svg_writer_ctx_t = svg_writer_ctx;

/** Render the entire project to an optimized SVG file */
void export_svg_render_project (const gerbv_project_t &project,
		const gerbv_render_info_t &renderInfo,
		const char *filename,
		bool exportLayersAsSvgLayers);

#endif /* EXPORT_SVG_H */
