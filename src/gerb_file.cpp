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

/** \file gerb_file.c
    \brief File parsing support functions
    \ingroup libgerbv
*/

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <print>
#include <sstream>

#include <errno.h>

#include "common.h"
#include "gerbv.h"
#include "gerb_file.h"

int
gerb_file_t::get(void)
{

    if (ptr >= data_.size())
	return EOF;

    return static_cast<int>(data_[ptr++]);
} /* gerb_file_t::get */

void
gerb_file_t::unget(void)
{
    if (ptr)
	ptr--;

    return;
} /* gerb_file_t::unget */

/* Emulate fgets() over the in-memory buffer: reads at most size-1 chars,
 * stopping just after a '\n' (included) or at end of data, and NUL-terminates.
 * Advances ptr. Returns buf, or NULL at end of data. */
char *
gerb_file_t::fgets(char *buf, int size)
{
    if (size <= 0 || ptr >= data_.size())
	return nullptr;

    std::size_t remaining = data_.size() - ptr;
    std::size_t max = (remaining < (std::size_t) (size - 1)) ?
	    remaining : (std::size_t) (size - 1);
    const char *start = data_.data() + ptr;
    std::size_t i = 0;
    while (i < max) {
	char c = start[i];
	i++;
	if (c == '\n')
	    break;
    }
    memcpy(buf, start, i);
    buf[i] = '\0';
    ptr += i;
    return buf;
} /* gerb_file_t::fgets */

int
gerb_file_t::read_int(std::size_t *len)
{
    long int result;
    char *end;

    if (ptr >= data_.size()) {
	if (len)
	    *len = 0;
	return 0;
    }

    errno = 0;
    result = strtol(data_.data() + ptr, &end, 10);
    if (errno) {
	GERB_COMPILE_ERROR(_("Failed to read integer"));
	return 0;
    }

    if (len) {
	*len = end - (data_.data() + ptr);
    }

    ptr = end - data_.data();

    if (len && (result < 0))
	*len -= 1;

    return static_cast<int>(result);
} /* gerb_file_t::read_int */

double
gerb_file_t::read_double(void)
{
    char *start;
    std::size_t remaining;
    double result;
    char *end;

    if (ptr >= data_.size())
	return 0.0;

    start = data_.data() + ptr;
    remaining = data_.size() - ptr;

    /* Prevent strtod from consuming hex float notation (0x.../0X...).
     * In Gerber aperture macros, x/X is the multiplication operator,
     * so "0X25.4" must parse as "0" followed by "X25.4", not as a
     * hexadecimal floating-point literal. */
    if (remaining >= 2
	    && start[0] == '0' && (start[1] == 'x' || start[1] == 'X')) {
	ptr += 1;
	return 0.0;
    }

    errno = 0;
    result = strtod(start, &end);
    if (errno) {
	GERB_COMPILE_ERROR(_("Failed to read double"));
	return 0.0;
    }

    ptr = end - data_.data();

    return result;
} /* gerb_file_t::read_double */

std::string
gerb_file_t::get_string(char term)
{
    std::string::size_type pos = data_.find(term, ptr);

    if (pos == std::string::npos)
	return std::string();

    std::string newstr = data_.substr(ptr, pos - ptr);
    ptr = pos;

    return newstr;
} /* gerb_file_t::get_string */


/* Thin wrappers over the gerb_file_t member functions, kept so that the
 * existing call sites in gerber.cpp/drill.cpp/amacro.cpp/pick-and-place.cpp
 * do not need to change. */

gerb_file_t *
gerb_fopen(char const * filename)
{
    DPRINTF("---> Entering gerb_fopen, filename = {}", filename);

    std::ifstream in(filename, std::ios::binary);
    if (!in) {
        int saved_errno = errno ? errno : ENOENT;
        errno = saved_errno;
        return nullptr;
    }
    std::ostringstream content;
    content << in.rdbuf();
    std::string data = content.str();
    if (data.empty()) {
        errno = EIO;
        return nullptr;
    }
    gerb_file_t *fd = new gerb_file_t(std::move(data), filename);
    DPRINTF("<--- Leaving gerb_fopen");
    return fd;
} /* gerb_fopen */


int
gerb_fgetc(gerb_file_t *fd)
{
    return fd->get();
} /* gerb_fgetc */

char *
gerb_fgets(char *buf, int size, gerb_file_t *fd)
{
    return fd->fgets(buf, size);
} /* gerb_fgets */

int
gerb_fgetint(gerb_file_t *fd, int *len)
{
    std::size_t slen = 0;
    int result = fd->read_int(len ? &slen : nullptr);
    if (len)
	*len = static_cast<int>(slen);
    return result;
} /* gerb_fgetint */

double
gerb_fgetdouble(gerb_file_t *fd)
{
    return fd->read_double();
} /* gerb_fgetdouble */

std::string
gerb_fgetstring(gerb_file_t *fd, char term)
{
    return fd->get_string(term);
} /* gerb_fgetstring */

void 
gerb_ungetc(gerb_file_t *fd)
{
    fd->unget();
} /* gerb_ungetc */

void
gerb_fclose(gerb_file_t *fd)
{
    delete fd;
} /* gerb_fclose */


std::string
gerb_find_file(char const * filename, char **paths)
{
    std::string complete_path;
    int	 i;

#ifdef DEBUG
    if( DEBUG > 0 ) {
        for (i = 0; paths[i] != nullptr; i++) {
            std::println("{}():  paths[{}] = \"{}\"", __FUNCTION__, i, paths[i]);
        }
    }
#endif

    for (i = 0; paths[i] != nullptr; i++) {
        DPRINTF("{}():  Try paths[{}] = \"{}\"", __FUNCTION__, i, paths[i]);

	std::string curr_path;
	bool have_curr_path = false;

	/*
	 * Environment variables start with a $ sign 
	 */
	if (paths[i][0] == '$') {
	    const std::string_view p(paths[i]);
	    const size_t slash = p.find('/');
	    int len;

	    /* Extract environment name. Remember we start with a $ */

	    if (slash == std::string_view::npos)
		len = static_cast<int>(p.size()) - 1;
	    else
		len = static_cast<int>(slash) - 1;
	    std::string env_name(paths[i] + 1, len);

	    const char *env_value = getenv(env_name.c_str());
            DPRINTF("{}():  Trying \"{}\" = \"{}\" from the environment",
                __FUNCTION__, env_name.c_str(),
                env_value == nullptr ? "(null)" : env_value);

	    if (env_value != nullptr) {
	        curr_path = env_value;
	        curr_path += paths[i] + len + 1;
	        have_curr_path = true;
	    }
	} else {
	    curr_path = paths[i];
	    have_curr_path = true;
	}

	if (have_curr_path) {
	  /*
	   * Build complete path (inc. filename) and check if file exists.
	   */
	  complete_path = (std::filesystem::path(curr_path) / filename).string();

	  DPRINTF("{}():  Tring to access \"{}\"", __FUNCTION__,
		  complete_path.c_str());

	  if (access(complete_path.c_str(), R_OK) != -1)
	    break;

	  complete_path.clear();
	}
    }

    if (complete_path.empty())
      errno = ENOENT;

    DPRINTF("{}():  returning complete_path = \"{}\"", __FUNCTION__,
	    complete_path.empty() ? "(null)" : complete_path.c_str());

    return complete_path;
} /* gerb_find_file */
