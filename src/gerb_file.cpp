/*
 * This file is a part of gerbv.
 *
 *   Copyright (C) 2000-2002 Stefan Petersen (spe@stacken.kth.se)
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

/** \file gerb_file.c
    \brief File parsing support functions
    \ingroup libgerbv
*/

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <unistd.h>
#include <limits.h>
#include <sys/stat.h>

#include <filesystem>
#include <fstream>
#include <print>
#include <sstream>

#include <errno.h>

#include "common.h"
#include "gerbv.h"
#include "gerb_file.h"

/* Largest file gerb_fopen() will slurp into memory; see gerb_fopen(). */
constexpr long long GERB_FILE_MAX_SIZE = 256LL * 1024 * 1024;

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
    /* Reject ERANGE and values that do not fit in int: callers store the
     * result in an int, so a silent truncation (D4294967306 -> aperture
     * 10) or a stale *len would corrupt the parse. Consume the token
     * anyway so its digits are not re-read, and keep *len consistent
     * with the consumed length (sign character excluded, as on the
     * success path). */
    if (errno || (result < INT_MIN) || (result > INT_MAX)) {
	GERB_COMPILE_ERROR(_("Failed to read integer"));
	if (len) {
	    *len = end - (data_.data() + ptr);
	    if (result < 0)
		*len -= 1;
	}
	ptr = end - data_.data();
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



std::unique_ptr<gerb_file_t>
gerb_fopen(char const * filename)
{
    DPRINTF("---> Entering gerb_fopen, filename = {}", filename);

    /* Refuse non-regular files (devices such as /dev/zero, FIFOs —
     * opening a FIFO can even block) and cap the size before slurping:
     * %IF can pull in arbitrary paths, and an endless or oversized
     * input would OOM or hang the parser. stat()'s errno (typically
     * ENOENT/EACCES) is preserved for the caller's error report;
     * regular files at or below the cap behave exactly as before. */
    struct stat st;
    if (stat(filename, &st) != 0) {
        return nullptr;
    }
    if (!S_ISREG(st.st_mode)) {
        errno = EINVAL;
        return nullptr;
    }
    if (st.st_size > GERB_FILE_MAX_SIZE) {
        errno = EFBIG;
        return nullptr;
    }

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
    std::unique_ptr<gerb_file_t> fd = std::make_unique<gerb_file_t>(std::move(data), filename);
    DPRINTF("<--- Leaving gerb_fopen");
    return fd;
} /* gerb_fopen */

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
