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

#include <cstddef>
#include <memory>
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

    Reading is through the member functions get()/unget()/fgets()/
    read_int()/read_double()/get_string() directly.

    The file name is private; use name() (a borrowed const reference to
    the string it was opened with). The buffer (`data_`) and the read
    cursor (`ptr`) are private; the old `datalen` member is gone -- use
    datalen(), which just returns data_.size(). External code uses
    rewind()/pos()/back() instead of poking `fd->ptr` directly.
*/
class gerb_file_t {
    /* File content, NUL-terminated via data()/c_str() */
    std::string data_;
    std::size_t ptr; /* Index in data_ where we are reading */
    std::string filename_;

public:
    gerb_file_t(std::string data, std::string filename)
	    : data_(std::move(data)), ptr(0), filename_(std::move(filename)) { }

    /*! The file name this cursor was opened with. Borrowed; never null
        and never empty for files opened via gerb_fopen(). */
    const std::string& name() const { return filename_; }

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

//! Slurp a file into memory and return a cursor over it, or a null
//! unique_ptr on failure (errno is set, as for fopen()).
std::unique_ptr<gerb_file_t> gerb_fopen(char const* filename);

/** Search for files in directories pointed out by paths, a NULL terminated
 * list of directories to search. If a string in paths starts with a $, then
 * characters to / (or string end if no /) is interpreted as a environment
 * variable.
 */
std::string gerb_find_file(char const * filename, char **paths);
#endif /* GERB_FILE_H */
