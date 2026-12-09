/*
 * gEDA - GNU Electronic Design Automation
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2000-2003 Stefan Petersen (spe@stacken.kth.se)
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

/** \file pick-and-place.c
    \brief PNP (pick-and-place) parsing functions
    \ingroup libgerbv
*/

#include "gerbv.h"

#include <assert.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <charconv>
#include <string_view>

#include "gerber.h"
#include "common.h"
#include "csv.h"
#include "pick-and-place.h"

static gerbv_net_t *pnp_new_net(std::vector<gerbv_net_t> &netlist); 
static void pnp_reset_bbox (gerbv_net_t *net);
static void pnp_init_net(gerbv_net_t *net, gerbv_image_t *image,
		const char *label,
		gerbv_aperture_state_t apert_state,
		gerbv_interpolation_t interpol);

void gerb_transf_free(gerbv_transf_t *transf)
{
    delete transf;
}


void gerb_transf_reset(gerbv_transf_t* transf)
{
    memset(transf,0,sizeof(gerbv_transf_t));
    
    transf->r_mat[0][0] = transf->r_mat[1][1] = 1.0; /*off-diagonals 0 diagonals 1 */
    //transf->r_mat[1][0] = transf->r_mat[0][1] = 0.0;
    transf->scale = 1.0;
    //transf->offset[0] = transf->offset[1] = 0.0;
    
} /* gerb_transf_reset */


gerbv_transf_t* gerb_transf_new(void)
{
    gerbv_transf_t *transf;

    transf = new gerbv_transf_t;
    gerb_transf_reset(transf);

    return transf;
} /* gerb_transf_new */


//!Rotation
/*! append rotation to transformation.
@param transf transformation to be modified
@param angle in rad (counterclockwise rotation) */

void gerb_transf_rotate(gerbv_transf_t* transf, double angle)
{
    double m[2][2]; 
    double s = sin(angle), c = cos(angle);
      
    memcpy(m, transf->r_mat, sizeof(m));    
    transf->r_mat[0][0] = c * m[0][0] - s * m[1][0];
    transf->r_mat[0][1] = c * m[0][1] - s * m[1][1];
    transf->r_mat[1][0] = s * m[0][0] + c * m[1][0];
    transf->r_mat[1][1] = s * m[0][1] + c * m[1][1];
//    transf->offset[0] = transf->offset[1] = 0.0; CHECK ME
    
} /* gerb_transf_rotate */

//!Translation
/*! append translation to transformation.
@param transf transformation to be modified
@param shift_x translation in x direction
@param shift_y translation in y direction */

void gerb_transf_shift(gerbv_transf_t* transf, double shift_x, double shift_y)
{
      
    transf->offset[0] += shift_x;
    transf->offset[1] += shift_y;
            
} /* gerb_transf_shift */

void gerb_transf_apply(double x, double y, gerbv_transf_t* transf, double *out_x, double *out_y)
{

//    x += transf->offset[0];
//    y += transf->offset[1];
    *out_x = (x * transf->r_mat[0][0] + y * transf->r_mat[0][1]) * transf->scale;
    *out_y = (x * transf->r_mat[1][0] + y * transf->r_mat[1][1]) * transf->scale;
    *out_x += transf->offset[0];
    *out_y += transf->offset[1];
    
    
} /* gerb_transf_apply */

void
pick_and_place_reset_bounding_box (gerbv_net_t *net) {
	net->boundingBox.left = -HUGE_VAL;
	net->boundingBox.right = HUGE_VAL;
	net->boundingBox.bottom = -HUGE_VAL;
	net->boundingBox.top = HUGE_VAL;
}

/* Whitespace as recognized by scanf's %s and %d conversions (C locale). */
constexpr std::string_view pnp_whitespace = " \t\n\v\f\r";

/* Parses a string representing float number with a unit.
 * Default unit can be specified with def_unit. */
static double
pick_and_place_get_float_unit(const char *str, const char *def_unit)
{
    double x = 0.0;
    std::string_view unit;

    /* float, optional space, optional unit mm,cm,in,mil
     * (was: sscanf %lf %40s into x and unit_str, return value ignored) */
    std::string_view s(str);
    const size_t num_start = s.find_first_not_of(pnp_whitespace);
    s = (num_start == std::string_view::npos) ? std::string_view{} : s.substr(num_start);
    /* %lf accepts a leading '+' which from_chars does not */
    if (s.starts_with('+')) {
        s.remove_prefix(1);
    }
    double parsed = 0.0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), parsed);
    if (ec == std::errc{} || ec == std::errc::result_out_of_range) {
        x = parsed;
        /* %40s: first non-whitespace run after the number, at most 40 chars */
        std::string_view token(ptr, s.data() + s.size() - ptr);
        const size_t tok_start = token.find_first_not_of(pnp_whitespace);
        if (tok_start != std::string_view::npos) {
            token = token.substr(tok_start);
            const size_t tok_end = token.find_first_of(pnp_whitespace);
            if (tok_end != std::string_view::npos) {
                token.remove_suffix(token.size() - tok_end);
            }
            if (token.size() > 40) {
                token.remove_suffix(token.size() - 40);
            }
            unit = token;
        }
    }

    if (unit.empty()) {
        unit = def_unit;
    }
    const std::string_view u(unit);

    /* NOTE: in order of comparability,
     * i.e. "mm" before "m", as "m" will match "mm" */
    if (u.contains("mm")) {
	x /= 25.4;
    } else if (u.contains("in")) {
	/* NOTE: "in" is without scaling. */
    } else if (u.contains("cmil")) {
	x /= 1e5;
    } else if (u.contains("dmil")) {
	x /= 1e4;
    } else if (u.contains("mil")) {
	x /= 1e3;
    } else if (u.contains("km")) {
	x /= 25.4/1e6;
    } else if (u.contains("dm")) {
	x /= 25.4/100;
    } else if (u.contains("cm")) {
	x /= 25.4/10;
    } else if (u.contains("um")) {
	x /= 25.4*1e3;
    } else if (u.contains("nm")) {
	x /= 25.4*1e6;
    } else if (u.contains("m")) {
	x /= 25.4/1e3;
    } else { /* default to "mil" */
	x /= 1e3;
    }

    return x;
} /* pick_and_place_get_float_unit */


/** search a string for a delimiter.
 Must occur at least n times. */
int 
pick_and_place_screen_for_delimiter(char *str, int n)
{
    char *ptr;
    char delimiter[4] = {'|', ',', ';', ':'};
    int counter[4];
    int idx, idx_max = 0;

    memset(counter, 0, sizeof(counter));
    for(ptr = str; *ptr; ptr++) {
	switch(*ptr) {
	case '|':
	    idx = 0;
	    break;
	case ',':
	    idx = 1;
	    break;
	case ';':
	    idx = 2;
	    break;
	case ':':
	    idx = 3;
	    break;
	default:
	    continue;
	    break;
	}
	counter[idx]++;
	if(counter[idx] > counter[idx_max]) {
	    idx_max = idx;
	}
    }
    
    if (counter[idx_max] > n) {
	return (unsigned char) delimiter[idx_max];
    } else {
	return -1;
    }
} /* pick_and_place_screen_for_delimiter */


/* Parses a decimal number the way scanf's "%lf" does: skips leading
 * whitespace, accepts a leading '+' and out-of-range values (stored as
 * infinities).  Returns false on matching failure, leaving *out untouched. */
static bool
pnp_parse_double(const char *str, double &out)
{
    std::string_view s(str);
    const size_t start = s.find_first_not_of(pnp_whitespace);
    s = (start == std::string_view::npos) ? std::string_view{} : s.substr(start);
    if (s.starts_with('+')) {
        s.remove_prefix(1);
    }
    double parsed;
    const auto res = std::from_chars(s.data(), s.data() + s.size(), parsed);
    if (res.ec != std::errc{} && res.ec != std::errc::result_out_of_range) {
        return false;
    }
    out = parsed;
    return true;
}

/* One scanf "%02d" conversion: skips whitespace, then an optional sign and
 * up to two digits (the sign counts towards the width).  Returns a pointer
 * past the conversion, or nullptr on matching failure. */
static const char *
pnp_scan_width2(const char *s, int &value)
{
    while (pnp_whitespace.find(*s) != std::string_view::npos) {
        ++s;
    }
    const char *const start = s;
    int sign = 1;
    if (*s == '+' || *s == '-') {
        if (*s == '-') {
            sign = -1;
        }
        ++s;
    }
    int v = 0;
    int ndigits = 0;
    while (s - start < 2 && *s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        ++s;
        ++ndigits;
    }
    if (ndigits == 0) {
        return nullptr;
    }
    value = sign * v;
    return s;
}


/**Parses the PNP data.
   two lists are filled with the row data.\n One for the scrollable list in the search and select parts interface, the other one a mere two columned list, which drives the autocompletion when entering a search.\n
   It also tries to determine the shape of a part and sets  pnp_state->shape accordingly which will be used when drawing the selections as an overlay on screen.
   @return the initial node of the pnp_state netlist
 */

static std::vector<PnpPartData>
pick_and_place_parse_file(gerb_file_t *fd)
{
    PnpPartData   pnpPartData{}; /* value-init: empty strings, zeroed numerics */
    int           lineCounter = 0, parsedLines = 0;
    int           ret;
    char          *row[12];
    char          buf[MAXL+2], buf0[MAXL+2];
    char          def_unit[41] = {0,};
    double        tmp_x, tmp_y;
    gerbv_transf_t *tr_rot = gerb_transf_new();
    std::vector<PnpPartData> pnpParseDataArray;
    bool foundValidDataRow = false;
    /* Unit declaration for "PcbXY Version 1.0" files as exported by pcb */
    const char *def_unit_prefix = "# X,Y in ";
    size_t const prefix_len = std::char_traits<char>::length(def_unit_prefix);
    
    /*
     * many locales redefine "." as "," and so on, so sscanf has problems when
     * reading Pick and Place files using %f format 
     */
    setlocale(LC_NUMERIC, "C" );

    while ( gerb_fgets(buf, MAXL, fd) != nullptr ) {
	int len = strlen(buf)-1;
	int i_length = 0, i_width = 0;
	
	lineCounter += 1; /*next line*/
	if(lineCounter < 2) {
	    /* 
	     * TODO in principle column names could be read and interpreted
	     * but we skip the first line with names of columns for this time
	     */
	    continue;
	}
	if(len >= 0 && buf[len] == '\n') {
	    buf[len--] = 0;
	}
	if(len >= 0 && buf[len] == '\r') {
	    buf[len--] = 0;
	}
    const std::string_view b(buf);
	if (b.starts_with(def_unit_prefix)) {
	    /* was: sscanf %40s of buf + prefix_len into def_unit - the trailing
	     * literal '.' can never match because %40s consumes dots as part
	     * of the token; effectively def_unit becomes the first
	     * non-whitespace token of buf + prefix_len, at most 40 chars.
	     * No token leaves def_unit untouched, as on sscanf failure. */
	    std::string_view du_rest(buf + prefix_len);
	    const size_t du_start = du_rest.find_first_not_of(pnp_whitespace);
	    if (du_start != std::string_view::npos) {
		du_rest = du_rest.substr(du_start);
		const size_t du_end = du_rest.find_first_of(pnp_whitespace);
		if (du_end != std::string_view::npos) {
			du_rest.remove_suffix(du_rest.size() - du_end);
		}
		const size_t du_n = du_rest.copy(def_unit, 40);
		def_unit[du_n] = '\0';
	    }
	}
	if (len <= 11)  {  //lets check a minimum length of 11
	    continue;
	}

	if ((len > 0) && (buf[0] == '%')) {
	    continue;
	}

	/* Abort if we see a G54 */
	if ((len > 4) && b.starts_with("G54 ")) {
	    return std::vector<PnpPartData>();
	}

	/* abort if we see a G04 code */
	if ((len > 4) && b.starts_with("G04 ")) {
	    return std::vector<PnpPartData>();
	}

	/* this accepts file both with and without quotes */
/* 	if (!pnp_state) { /\* we are in first line *\/ */
/* 	   if ((delimiter = pnp_screen_for_delimiter(buf, 8)) < 0) { */
/* 	   continue; */
/* 	   } */
/* 	} */

	ret = csv_row_parse(buf, MAXL,  buf0, MAXL, row, 11, ',',   CSV_QUOTES);

	if (ret > 0) {
	    foundValidDataRow = true;
	} else {
	    continue;
	}
/* 	g_warning ("FFF %s %s\n",row[8],row[6]); */

	if (row[0] && row[8]) { // here could be some better check for the syntax
	    pnpPartData.designator = row[0];
	    /* row[1] is not null-checked here (unlike row[0] and row[8]); the
	     * old snprintf of a NULL pointer printed "(null)" on glibc - use "". */
	    pnpPartData.footprint = row[1] ? row[1] : "";
	    pnpPartData.layer = row[8];
	    if (row[10] != nullptr) {
		if ( ! gerbv_is_utf8(row[10])) {
		    std::string str = gerbv_latin1_to_utf8(row[10]);
		    // I have not decided yet whether it is better to use always
		    // "ISO-8859-1" or current locale.
		    pnpPartData.comment = str;
		} else {
		    pnpPartData.comment = row[10];
		}
	    }
	    pnpPartData.mid_x = pick_and_place_get_float_unit(row[2], def_unit);
	    pnpPartData.mid_y = pick_and_place_get_float_unit(row[3], def_unit);
	    pnpPartData.ref_x = pick_and_place_get_float_unit(row[4], def_unit);
	    pnpPartData.ref_y = pick_and_place_get_float_unit(row[5], def_unit);
	    pnpPartData.pad_x = pick_and_place_get_float_unit(row[6], def_unit);
	    pnpPartData.pad_y = pick_and_place_get_float_unit(row[7], def_unit);
	    /* This line causes segfault if we accidently starts parsing 
	     * a gerber file. It is crap crap crap */
	    if (row[9]) {
		/* CVE-2021-40403
		 */
		if ( ! pnp_parse_double(row[9], pnpPartData.rotation)) { // no units, always deg
			return std::vector<PnpPartData>();
		}
	    }
	}
	/* for now, default back to PCB program format
	 * TODO: implement better checking for format
	 */
	else if (row[0] && row[1] && row[2] && row[3] && row[4] && row[5] && row[6]) {
	    pnpPartData.designator = row[0];
	    pnpPartData.footprint = row[1];
	    pnpPartData.layer = row[6];
	    pnpPartData.mid_x = pick_and_place_get_float_unit(row[3], def_unit);
	    pnpPartData.mid_y = pick_and_place_get_float_unit(row[4], def_unit);
	    pnpPartData.pad_x = pnpPartData.mid_x + 0.03;
	    pnpPartData.pad_y = pnpPartData.mid_y + 0.03;

	    /* check for coordinate sanity, and abort if it fails
	     * Note: this is mainly to catch comment lines that get parsed
	     */
	    if ((fabs(pnpPartData.mid_x) < 0.001)&&(fabs(pnpPartData.mid_y) < 0.001)) {
		continue;			
	    }

	    /* CVE-2021-40403
	     */
	    if ( ! pnp_parse_double(row[5], pnpPartData.rotation)) { // no units, always deg
		return std::vector<PnpPartData>();
	    }
	} else {
	    continue;
	}


	/* 
	 * now, try and figure out the actual footprint shape to draw, or just
	 * guess something reasonable
	 */
	/* was: sscanf %02d%02d of the footprint into i_length and i_width,
	 * used as: result == 2 */
	const char *fp_end = pnp_scan_width2(pnpPartData.footprint.c_str(), i_length);
	if (fp_end != nullptr) {
	    fp_end = pnp_scan_width2(fp_end, i_width);
	}
	if (fp_end != nullptr) {
	    // parse footprints like 0805 or 1206
	    pnpPartData.length = 0.01 * i_length;
	    pnpPartData.width = 0.01 * i_width;
	    pnpPartData.shape = PART_SHAPE_RECTANGLE;
	} else { 
	    gerb_transf_reset(tr_rot);
	    gerb_transf_rotate(tr_rot, -DEG2RAD(pnpPartData.rotation));/* rotate it back to get dimensions */
	    gerb_transf_apply( pnpPartData.pad_x -  pnpPartData.mid_x, 
			       pnpPartData.pad_y - pnpPartData.mid_y, tr_rot, &tmp_x, &tmp_y);
	    if ((fabs(tmp_y) > fabs(tmp_x/100)) && (fabs(tmp_x) > fabs(tmp_y/100))){
		pnpPartData.length = 2 * fabs(tmp_x);/* get dimensions*/
		pnpPartData.width = 2 * fabs(tmp_y);
		pnpPartData.shape = PART_SHAPE_STD;
	    } else {
		pnpPartData.length = 0.015;
		pnpPartData.width = 0.015;
		pnpPartData.shape = PART_SHAPE_UNKNOWN;
	    }
	}  
	pnpParseDataArray.push_back(pnpPartData);
	parsedLines += 1;
    }   
    gerb_transf_free(tr_rot);
    /* fd->ptr=0; */
    /* rewind(fd->fd); */
	
    /* so a sanity check and see if this is a valid pnp file */
    if (((static_cast<float>(parsedLines) / static_cast<float>(lineCounter)) < 0.3) ||
	(!foundValidDataRow)) {
	/* this doesn't look like a valid PNP file, so return error */
	return std::vector<PnpPartData>();
    }     
    return pnpParseDataArray;
} /* pick_and_place_parse_file */


/* Read the next line of the file for pick-and-place sniffing.
 * Returns false at end of data.  The line is returned without its
 * trailing '\n' (if any); a final line without a terminator is
 * returned as-is, and an empty line is returned empty. */
static bool
read_sniff_line(gerb_file_t *fd, std::string &line)
{
    if (fd->pos() >= fd->datalen())
	return false;

    std::size_t start = fd->pos();
    line = fd->get_string('\n');
    if (fd->pos() > start) {
	fd->get();   /* consume the '\n' */
	return true;
    }

    /* No '\n' ahead: either an empty line ("\n"), or the last line of
     * the file runs to EOF without a terminator. */
    int c = fd->get();
    if (c == '\n')
	return true;
    fd->unget();
    while (fd->pos() < fd->datalen())
	line += static_cast<char>(fd->get());
    return true;
} /* read_sniff_line */


/*	------------------------------------------------------------------
 *	pick_and_place_check_file_type
 *	------------------------------------------------------------------
 *	Description: Tries to parse the given file into a pick-and-place
 *		data set. If it fails to read any good rows, then returns
 *		false, otherwise it returns true.
 *	Notes: 
 *	------------------------------------------------------------------
 */
bool
pick_and_place_check_file_type(gerb_file_t *fd, bool *returnFoundBinary)
{
    bool found_binary = false;
    bool found_G54 = false;
    bool found_M0 = false;
    bool found_M2 = false;
    bool found_G2 = false;
    bool found_ADD = false;
    bool found_comma = false;
    bool found_R = false;
    bool found_U = false;
    bool found_C = false;
    bool found_boardside = false;
    std::string line;
    std::size_t pos;

    while (read_sniff_line(fd, line)) {
	/* First look through the file for indications of its type */

	/* check for non-binary file */
	for (char c : line) {
	    if (!isprint(static_cast<int>(c)) && (c != '\r') &&
		(c != '\n') && (c != '\t')) {
		found_binary = true;
	    }
	}

	if ((pos = line.find("G54")) != std::string::npos && pos < 2) {
	    found_G54 = true;
	}
	if ((pos = line.find("M00")) != std::string::npos && pos < 2) {
	    found_M0 = true;
	}
	if ((pos = line.find("M02")) != std::string::npos && pos < 2) {
	    found_M2 = true;
	}
	if ((pos = line.find("G02")) != std::string::npos && pos < 2) {
	    found_G2 = true;
	}
	if ((pos = line.find("ADD")) != std::string::npos && pos < 2) {
	    found_ADD = true;
	}
	if (line.find(",") != std::string::npos) {
	    found_comma = true;
	}
	/* Semicolon can be separator too */
	if (line.find(";") != std::string::npos) {
	    found_comma = true;
	}

	/* Look for refdes -- This is dumb, but what else can we do? */
	pos = line.find('R');
	if (pos != std::string::npos) {
	    if (isdigit(static_cast<int>(line[pos + 1]))) { /* grab char after R */
		found_R = true;
	    }
	}
	pos = line.find('C');
	if (pos != std::string::npos) {
	    if (isdigit(static_cast<int>(line[pos + 1]))) { /* grab char after C */
		found_C = true;
	    }
	}
	pos = line.find('U');
	if (pos != std::string::npos) {
	    if (isdigit(static_cast<int>(line[pos + 1]))) { /* grab char after U */
		found_U = true;
	    }
	}

	/* Look for board side indicator since this is required
	 * by many vendors */
	if (line.find("top") != std::string::npos) {
	    found_boardside = true;
	}
	if (line.find("Top") != std::string::npos) {
	    found_boardside = true;
	}
	if (line.find("TOP") != std::string::npos) {
	    found_boardside = true;
	}
	/* Also look for evidence of "Layer" in header.... */
	if (line.find("ayer") != std::string::npos) {
	    found_boardside = true;
	}
	if (line.find("AYER") != std::string::npos) {
	    found_boardside = true;
	}

    }
    fd->rewind();

    /* Now form logical expression determining if this is a pick-place file */
    *returnFoundBinary = found_binary;
    if (found_G54) 
	return false;
    if (found_M0) 
	return false;
    if (found_M2) 
	return false;
    if (found_G2) 
	return false;
    if (found_ADD) 
	return false;
    if (found_comma && (found_R || found_C || found_U) && 
	found_boardside) 
	return true;
    
    return false;
    
} /* pick_and_place_check_file_type */


/*	------------------------------------------------------------------
 *	pick_and_place_convert_pnp_data_to_image
 *	------------------------------------------------------------------
 *	Description: Render a parsedPickAndPlaceData array into a gerb_image.
 *	Notes:
 *	------------------------------------------------------------------
 */
gerbv_image_t *
pick_and_place_convert_pnp_data_to_image(
		const std::vector<PnpPartData> &parsedPickAndPlaceData, int boardSide)
{
    gerbv_image_t *image = nullptr;
    gerbv_net_t *curr_net = nullptr;
    gerbv_transf_t *tr_rot = gerb_transf_new();
    gerbv_drill_stats_t *stats;  /* Eventually replace with pick_place_stats */
    bool foundElement = false;
    const double draw_width = 0.01;

    /* step through and make sure we have an element on the layer before
       we actually create a new image for it and fill it */
    for (unsigned int i = 0; i < parsedPickAndPlaceData.size(); i++) {
	PnpPartData partData = parsedPickAndPlaceData[i];
	
	if ((boardSide == 0) && !((partData.layer[0]=='b') || (partData.layer[0]=='B')))
		continue;
	if ((boardSide == 1) && !((partData.layer[0]=='t') || (partData.layer[0]=='T')))
		continue;
		
	foundElement = true;
    }
    if (!foundElement)
    	return nullptr;

    image = gerbv_create_image(image, "Pick and Place (X-Y) File");
    if (image == nullptr) {
	GERB_FATAL_ERROR("malloc image failed in %s()", __FUNCTION__);
    }

    image->format = std::make_unique<gerbv_format_t>();
    if (image->format == nullptr) {
	GERB_FATAL_ERROR("malloc format failed in %s()", __FUNCTION__);
    }

    /* Separate top/bot layer type is needed for reload purpose */
    if (boardSide == 1)
	    image->layertype = GERBV_LAYERTYPE_PICKANDPLACE_TOP;
    else
	    image->layertype = GERBV_LAYERTYPE_PICKANDPLACE_BOT;

    stats = gerbv_drill_stats_new();
    if (stats == nullptr)
        GERB_FATAL_ERROR("malloc pick_place_stats failed in %s()",
			__FUNCTION__);
    image->drill_stats.reset(stats);


    image->info->min_x = HUGE_VAL;
    image->info->min_y = HUGE_VAL;
    image->info->max_x = -HUGE_VAL;
    image->info->max_y = -HUGE_VAL;

    image->aperture[0] = std::make_unique<gerbv_aperture_t>();
    assert(image->aperture[0] != nullptr);
    image->aperture[0]->type = GERBV_APTYPE_CIRCLE;
    image->aperture[0]->amacro = nullptr;
    image->aperture[0]->parameter[0] = draw_width;
    image->aperture[0]->nuf_parameters = 1;

    for (unsigned int i = 0; i < parsedPickAndPlaceData.size(); i++) {
	PnpPartData partData = parsedPickAndPlaceData[i];
	float radius,labelOffset;  

	curr_net = pnp_new_net(image->netlist);
	curr_net->layer = image->layers;
	curr_net->state = image->states;

	if ((partData.rotation > 89) && (partData.rotation < 91))
		labelOffset = fabs(partData.length/2);
	else if ((partData.rotation > 179) && (partData.rotation < 181))
		labelOffset = fabs(partData.width/2);
	else if ((partData.rotation > 269) && (partData.rotation < 271))
		labelOffset = fabs(partData.length/2);
	else if ((partData.rotation > -91) && (partData.rotation < -89))
		labelOffset = fabs(partData.length/2);
	else if ((partData.rotation > -181) && (partData.rotation < -179))
		labelOffset = fabs(partData.width/2);
	else if ((partData.rotation > -271) && (partData.rotation < -269))
		labelOffset = fabs(partData.length/2);
	else labelOffset = fabs(partData.width/2);

	partData.rotation = DEG2RAD(partData.rotation);

	/* check if the entry is on the specified layer */
	if ((boardSide == 0) && !((partData.layer[0]=='b') || (partData.layer[0]=='B')))
		continue;
	if ((boardSide == 1) && !((partData.layer[0]=='t') || (partData.layer[0]=='T')))
		continue;

	curr_net = pnp_new_net(image->netlist);
	pnp_init_net(curr_net, image, partData.designator.c_str(),
			GERBV_APERTURE_STATE_OFF,
			GERBV_INTERPOLATION_LINEARx1);

	/* First net of PNP is just a label holder, so calculate the lower left
	 * location to line up above the element */
	curr_net->start_x = curr_net->stop_x = partData.mid_x;
	curr_net->start_y = curr_net->stop_y =
		partData.mid_y + labelOffset + draw_width;   

	gerb_transf_reset(tr_rot);
	gerb_transf_shift(tr_rot, partData.mid_x, partData.mid_y);
	gerb_transf_rotate(tr_rot, -partData.rotation);
	    
	if ((partData.shape == PART_SHAPE_RECTANGLE) ||
	    (partData.shape == PART_SHAPE_STD)) {
	    // TODO: draw rectangle length x width taking into account rotation or pad x,y

	    curr_net = pnp_new_net(image->netlist);
	    pnp_init_net(curr_net, image, partData.designator.c_str(),
			    GERBV_APERTURE_STATE_ON,
			    GERBV_INTERPOLATION_LINEARx1);

	    gerb_transf_apply(partData.length/2, partData.width/2, tr_rot, 
			      &curr_net->start_x, &curr_net->start_y);
	    gerb_transf_apply(-partData.length/2, partData.width/2, tr_rot, 
			      &curr_net->stop_x, &curr_net->stop_y);
	    
/* TODO: write unifying function */

	    curr_net = pnp_new_net(image->netlist);
	    pnp_init_net(curr_net, image, partData.designator.c_str(),
			    GERBV_APERTURE_STATE_ON,
			    GERBV_INTERPOLATION_LINEARx1);

	    gerb_transf_apply(-partData.length/2, partData.width/2, tr_rot, 
			      &curr_net->start_x, &curr_net->start_y);
	    gerb_transf_apply(-partData.length/2, -partData.width/2, tr_rot, 
			      &curr_net->stop_x, &curr_net->stop_y);

	    curr_net = pnp_new_net(image->netlist);
	    pnp_init_net(curr_net, image, partData.designator.c_str(),
			    GERBV_APERTURE_STATE_ON,
			    GERBV_INTERPOLATION_LINEARx1);

	    gerb_transf_apply(-partData.length/2, -partData.width/2, tr_rot, 
			      &curr_net->start_x, &curr_net->start_y);
	    gerb_transf_apply(partData.length/2, -partData.width/2, tr_rot, 
			      &curr_net->stop_x, &curr_net->stop_y);

	    curr_net = pnp_new_net(image->netlist);
	    pnp_init_net(curr_net, image, partData.designator.c_str(),
			    GERBV_APERTURE_STATE_ON,
			    GERBV_INTERPOLATION_LINEARx1);

	    gerb_transf_apply(partData.length/2, -partData.width/2, tr_rot, 
			      &curr_net->start_x, &curr_net->start_y);
	    gerb_transf_apply(partData.length/2, partData.width/2, tr_rot, 
			      &curr_net->stop_x, &curr_net->stop_y);

	    curr_net = pnp_new_net(image->netlist);
	    pnp_init_net(curr_net, image, partData.designator.c_str(),
			    GERBV_APERTURE_STATE_ON,
			    GERBV_INTERPOLATION_LINEARx1);

	    if (partData.shape == PART_SHAPE_RECTANGLE) {
		gerb_transf_apply(partData.length/4, -partData.width/2, tr_rot, 
				  &curr_net->start_x, &curr_net->start_y);
		gerb_transf_apply(partData.length/4, partData.width/2, tr_rot, 
				  &curr_net->stop_x, &curr_net->stop_y);
	    } else {
		gerb_transf_apply(partData.length/4, partData.width/2, tr_rot, 
				  &curr_net->start_x, &curr_net->start_y);
		gerb_transf_apply(partData.length/4, partData.width/4, tr_rot, 
				  &curr_net->stop_x, &curr_net->stop_y);

		curr_net = pnp_new_net(image->netlist);
		pnp_init_net(curr_net, image, partData.designator.c_str(),
				GERBV_APERTURE_STATE_ON,
				GERBV_INTERPOLATION_LINEARx1);

		gerb_transf_apply(partData.length/2, partData.width/4, tr_rot, 
				  &curr_net->start_x, &curr_net->start_y);
		gerb_transf_apply(partData.length/4, partData.width/4, tr_rot, 
				  &curr_net->stop_x, &curr_net->stop_y);     
	    }

	    /* calculate a rough radius for the min/max screen calcs later */
	    radius = MAX(partData.length/2, partData.width/2);
	} else {
	    double tmp_x,tmp_y;

	    pnp_init_net(curr_net, image, partData.designator.c_str(),
			    GERBV_APERTURE_STATE_ON,
			    GERBV_INTERPOLATION_LINEARx1);

	    curr_net->start_x = partData.mid_x;
	    curr_net->start_y = partData.mid_y;
	    gerb_transf_apply( partData.pad_x -  partData.mid_x, 
			       partData.pad_y - partData.mid_y, tr_rot, &tmp_x, &tmp_y);
			       
	    curr_net->stop_x = tmp_x;
	    curr_net->stop_y = tmp_y;


	    curr_net = pnp_new_net(image->netlist);
	    pnp_init_net(curr_net, image, partData.designator.c_str(),
			    GERBV_APERTURE_STATE_ON,
			    GERBV_INTERPOLATION_CW_CIRCULAR);

	    curr_net->start_x = partData.mid_x;
	    curr_net->start_y = partData.mid_y;
	    curr_net->stop_x = partData.pad_x;
	    curr_net->stop_y = partData.pad_y;

	    curr_net->cirseg = gerbv_cirseg_t{};
	    curr_net->cirseg->angle1 = 0.0;
	    curr_net->cirseg->angle2 = 360.0;
	    curr_net->cirseg->cp_x = partData.mid_x;
	    curr_net->cirseg->cp_y = partData.mid_y;
	    radius = hypot(partData.pad_x - partData.mid_x,
			    partData.pad_y-partData.mid_y);
	    if (radius < 0.001)
	    	radius = 0.1;
	    curr_net->cirseg->width = 2*radius; /* fabs(pad_x-mid_x) */
	    curr_net->cirseg->height = 2*radius;
	}

	/* 
	 * update min and max numbers so the screen zoom-to-fit 
	 *function will work
	 */
	image->info->min_x = MIN(image->info->min_x, (partData.mid_x - radius - 0.02));
	image->info->min_y = MIN(image->info->min_y, (partData.mid_y - radius - 0.02));
	image->info->max_x = MAX(image->info->max_x, (partData.mid_x + radius + 0.02));
	image->info->max_y = MAX(image->info->max_y, (partData.mid_y + radius + 0.02));
    }
    
    gerb_transf_free(tr_rot);
    return image;
} /* pick_and_place_convert_pnp_data_to_image */


/*	------------------------------------------------------------------
 *	pick_and_place_parse_file_to_images
 *	------------------------------------------------------------------
 *	Description: Renders a pick and place file to a gerb_image.
 *	If image pointer is not NULL, then corresponding image will not be
 *	populated.
 *	Notes: The file format should already be verified before calling
 *       this function, since it does very little sanity checking itself.
 *	------------------------------------------------------------------
 */
void
pick_and_place_parse_file_to_images(gerb_file_t *fd, gerbv_image_t **topImage,
			gerbv_image_t **bottomImage) 
{ 
	std::vector<PnpPartData> parsedPickAndPlaceData =
		pick_and_place_parse_file(fd);

	if (!parsedPickAndPlaceData.empty()) {
		if (*bottomImage == nullptr) {
			*bottomImage =
				pick_and_place_convert_pnp_data_to_image(
					parsedPickAndPlaceData, 0);
		}
		if (*topImage == nullptr) {
			*topImage =
				pick_and_place_convert_pnp_data_to_image(
					parsedPickAndPlaceData, 1);
		}
	}
} /* pick_and_place_parse_file_to_images */

static gerbv_net_t *
pnp_new_net(std::vector<gerbv_net_t> &netlist)
{
	netlist.emplace_back();
	gerbv_net_t *n = &netlist.back();

	pnp_reset_bbox (n);

	return n;
}

static void
pnp_reset_bbox (gerbv_net_t *net)
{
	net->boundingBox.left = -HUGE_VAL;
	net->boundingBox.right = HUGE_VAL;
	net->boundingBox.bottom = -HUGE_VAL;
	net->boundingBox.top = HUGE_VAL;
}

static void
pnp_init_net(gerbv_net_t *net, gerbv_image_t *image, const char *label,
		gerbv_aperture_state_t apert_state,
		gerbv_interpolation_t interpol)
{
	net->aperture = 0;
	net->aperture_state = apert_state;
	net->interpolation = interpol;
	net->layer = image->layers;
	net->state = image->states;

	net->label = label;
}
