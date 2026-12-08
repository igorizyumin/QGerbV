/*
 * gEDA - GNU Electronic Design Automation
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2000-2002 Stefan Petersen (spe@stacken.kth.se)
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

/** \file gerb_file.h
    \brief Header info for the file parsing support functions
    \ingroup libgerbv
*/

#ifndef GERB_FILE_H
#define GERB_FILE_H

#include <stdio.h>

#include <cstddef>
#include <string>
#include <utility>

/** \class gerb_file_t
    \brief A read cursor over an in-memory copy of a Gerber/Excellon file.

    The parsers in gerber.cpp/drill.cpp/amacro.cpp are character-at-a-time
    state machines over the raw file bytes.  They need single-character
    pushback (unget), the ability to rewind to the start of the buffer
    (several parse passes re-read the same file), and random-access number
    scanning (strtol/strtod over the raw buffer).  That is why the whole
    file is slurped into memory and read through this cursor instead of a
    plain std::ifstream.

    The free functions gerb_fgetc()/gerb_fgets()/... below are thin
    wrappers over the member functions, kept for the existing call sites.

    Note: `filename` is still a public data member because ~100 call sites
    in gerber.cpp/drill.cpp embed `fd->filename.c_str()` directly in error
    messages.  The buffer (`data_`) and the read cursor (`ptr`) are
    private; the old `datalen` member is gone -- use datalen(), which just
    returns data_.size().  External code uses rewind()/pos()/back() instead
    of poking `fd->ptr` directly.
*/
class gerb_file_t {
    /* File content, NUL-terminated via data()/c_str() */
    std::string data_;
    std::size_t ptr; /* Index in data_ where we are reading */

public:
    std::string filename; /* File name; public, see note above */

    gerb_file_t(std::string data, std::string filename)
	    : data_(std::move(data)), ptr(0), filename(std::move(filename)) { }

    int get(void);                    /* was gerb_fgetc() */
    void unget(void);                 /* was gerb_ungetc() */
    void rewind(void) { ptr = 0; }    /* was "fd->ptr = 0" */
    void back(std::size_t n) { ptr -= n; } /* step the cursor back n chars */
    std::size_t pos(void) const { return ptr; }
    std::size_t datalen(void) const { return data_.size(); }

    char *fgets(char *buf, int size); /* was gerb_fgets() */
    int read_int(std::size_t *len);   /* was gerb_fgetint(); if len != NULL,
					 sets *len to the number of chars
					 parsed */
    double read_double(void);         /* was gerb_fgetdouble() */
    std::string get_string(char term); /* was gerb_fgetstring() */
};

gerb_file_t *gerb_fopen(char const* filename);
int gerb_fgetc(gerb_file_t *fd);
char *gerb_fgets(char *buf, int size, gerb_file_t *fd); /* fgets semantics over the in-memory buffer */
int gerb_fgetint(gerb_file_t *fd, int *len); /* If len != NULL, returns number
						of chars parsed in len */
double gerb_fgetdouble(gerb_file_t *fd);
void gerb_ungetc(gerb_file_t *fd);
void gerb_fclose(gerb_file_t *fd);

std::string gerb_fgetstring(gerb_file_t *fd, char term);

/** Search for files in directories pointed out by paths, a NULL terminated
 * list of directories to search. If a string in paths starts with a $, then
 * characters to / (or string end if no /) is interpreted as a environment
 * variable.
 */
std::string gerb_find_file(char const * filename, char **paths);
#endif /* GERB_FILE_H */
