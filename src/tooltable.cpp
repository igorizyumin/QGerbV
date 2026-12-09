/*
 * tooltable.c
 * Copyright (C) 2004 dmitri (at) users.sourceforge.net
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

/** \file tooltable.c
    \brief Tool file parsing functions
    \ingroup libgerbv
*/

#include <ctype.h>
#include <stdlib.h>

#include <fstream>
#include <string>


#include "common.h"
#include "gerbv.h"

static bool
ProcessToolLine(const char *cp, const char *file_name, long int file_line,
		ToolTable &table)
{
    const char *cp0 = cp;
    int toolNumber;
    double toolDia;
    
    if (cp == nullptr)
        return true;
    
    /* Skip leading spaces if there are some */
    while (isspace(static_cast<int>(*cp))) {
        if (*(++cp) == '\0')
            return true;
    }
    
    if (*cp != 'T') {
        GERB_COMPILE_WARNING(_("Ignored strange tool \"%s\" "
				"at line %ld in file \"%s\""),
			cp0, file_line, file_name);
        return true;
    }
    if ((!isdigit(static_cast<int>(cp[1]))) || (!isdigit(static_cast<int>(cp[2])))) {
        GERB_COMPILE_WARNING(_("No tool number in \"%s\" "
				"at line %ld in file \"%s\""),
			cp0, file_line, file_name);
        return true;
    }
    do {
        char tnb[3];
        tnb[0] = cp[1];
        tnb[1] = cp[2];
        tnb[2] = '\0';
        toolNumber = atoi(tnb);
        if ((toolNumber < ToolTable::kMinToolNumber) || (toolNumber > ToolTable::kMaxToolNumber)) {
            GERB_COMPILE_WARNING(_("Can't parse tool number in \"%s\" "
				    "at line %ld in file \"%s\""),
			    cp0, file_line, file_name);
            return true;
        }
    } while (0);
    
    cp += 3; /* Skip Tnn */

    /* Skip following spaces if there are some */
    while (isspace(static_cast<int>(*cp))) {
        if (*(++cp) == '\0')
            return true;
    }

    /* The rest of the line is supposed to be the tool diameter in inches. */
    toolDia = atof(cp);

    if (toolDia <= 0) {
        GERB_COMPILE_ERROR(_("Tool T%02d diameter is impossible "
				"at line %ld in file \"%s\""),
			toolNumber, file_line, file_name);
        return true;
    }
    if (toolDia < 0.001) {
        GERB_COMPILE_WARNING(_("Tool T%02d diameter is very small "
				"at line %ld in file \"%s\""),
			toolNumber, file_line, file_name);
    }
    
    if (table.diameters[toolNumber] != 0) {
        GERB_COMPILE_ERROR(_("Tool T%02d is already defined, occurred "
				"at line %ld in file \"%s\""),
			toolNumber, file_line, file_name);
        GERB_FATAL_ERROR(_("Tool table rejected: a duplicate tool definition is "
				"a HOLD error at any board house."));
        return false;
    }
    
    table.diameters[toolNumber] = toolDia;

    return true;
} /* ProcessToolLine */


std::optional<ToolTable>
gerbv_process_tools_file(const char *tf)
{
    ToolTable table;
    long int file_line = 0;

    if (tf == nullptr)
        return std::nullopt;

    std::ifstream f(tf);
    if (!f) {
        GERB_COMPILE_ERROR(_("Failed to open \"%s\" for reading"), tf);
        return std::nullopt;
    }
    std::string line;
    while (std::getline(f, line)) {
        file_line++;
        /* Reproduce fgets(buf, 79, f) exactly: at most 78 chars, trailing
           newline kept when it fit. getline sets eofbit only when no
           delimiter was found, so !f.eof() means the line ended with '\n';
           content of <=77 chars leaves room for it within the cap. (Lines
           over 78 chars are not chunked into follow-up reads as fgets did.) */
        std::string t = line.substr(0, 78);
        if (!f.eof() && line.size() <= 77)
            t += '\n';
        if (!ProcessToolLine(t.c_str(), tf, file_line, table))
            return std::nullopt;
    }
    table.loaded = true;
    return table;
} /* gerbv_process_tools_file */
