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
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#include <errno.h>

#include "common.h"
#include "gerbv.h"
#include "gerb_file.h"

/* DEBUG printing.  #define DEBUG 1 in config.h to use this fcn. */
#undef DPRINTF
#define DPRINTF(...) do { if (DEBUG) printf(__VA_ARGS__); } while (0)

gerb_file_t *
gerb_fopen(char const * filename)
{
    DPRINTF("---> Entering gerb_fopen, filename = %s\n", filename);
    gerb_file_t *fd = new gerb_file_t();

    std::ifstream in(filename, std::ios::binary);
    if (!in) {
        int saved_errno = errno ? errno : ENOENT;
        delete fd;
        errno = saved_errno;
        return NULL;
    }
    std::ostringstream content;
    content << in.rdbuf();
    fd->data = content.str();
    fd->datalen = (int)fd->data.size();
    fd->ptr = 0;
    if (fd->data.empty()) {
        errno = EIO;
        delete fd;
        return NULL;
    }
    fd->filename = filename;
    DPRINTF("<--- Leaving gerb_fopen\n");
    return fd;
} /* gerb_fopen */


int
gerb_fgetc(gerb_file_t *fd)
{

    if (fd->ptr >= fd->datalen)
	return EOF;

    return (int) fd->data[fd->ptr++];
} /* gerb_fgetc */

/* Emulate fgets() over the in-memory buffer: reads at most size-1 chars,
 * stopping just after a '\n' (included) or at end of data, and NUL-terminates.
 * Advances fd->ptr. Returns buf, or NULL at end of data. */
char *
gerb_fgets(char *buf, int size, gerb_file_t *fd)
{
    if (size <= 0 || fd->ptr >= fd->datalen)
	return NULL;

    int remaining = fd->datalen - fd->ptr;
    int max = (remaining < size - 1) ? remaining : (size - 1);
    const char *start = fd->data.data() + fd->ptr;
    int i = 0;
    while (i < max) {
	char c = start[i];
	i++;
	if (c == '\n')
	    break;
    }
    memcpy(buf, start, (size_t) i);
    buf[i] = '\0';
    fd->ptr += i;
    return buf;
} /* gerb_fgets */


int
gerb_fgetint(gerb_file_t *fd, int *len)
{
    long int result;
    char *end;

    if (fd->ptr >= fd->datalen) {
	if (len)
	    *len = 0;
	return 0;
    }

    errno = 0;
    result = strtol(fd->data.data() + fd->ptr, &end, 10);
    if (errno) {
	GERB_COMPILE_ERROR(_("Failed to read integer"));
	return 0;
    }

    if (len) {
	*len = end - (fd->data.data() + fd->ptr);
    }

    fd->ptr = end - fd->data.data();

    if (len && (result < 0))
	*len -= 1;

    return (int)result;
} /* gerb_fgetint */


double
gerb_fgetdouble(gerb_file_t *fd)
{
    char *start;
    int remaining;
    double result;
    char *end;

    if (fd->ptr >= fd->datalen)
	return 0.0;

    start = fd->data.data() + fd->ptr;
    remaining = fd->datalen - fd->ptr;

    /* Prevent strtod from consuming hex float notation (0x.../0X...).
     * In Gerber aperture macros, x/X is the multiplication operator,
     * so "0X25.4" must parse as "0" followed by "X25.4", not as a
     * hexadecimal floating-point literal. */
    if (remaining >= 2
	    && start[0] == '0' && (start[1] == 'x' || start[1] == 'X')) {
	fd->ptr += 1;
	return 0.0;
    }

    errno = 0;
    result = strtod(start, &end);
    if (errno) {
	GERB_COMPILE_ERROR(_("Failed to read double"));
	return 0.0;
    }

    fd->ptr = end - fd->data.data();

    return result;
} /* gerb_fgetdouble */


std::string
gerb_fgetstring(gerb_file_t *fd, char term)
{
    std::string::size_type pos = fd->data.find(term, fd->ptr);

    if (pos == std::string::npos)
	return std::string();

    std::string newstr = fd->data.substr(fd->ptr, pos - fd->ptr);
    fd->ptr = static_cast<int>(pos);

    return newstr;
} /* gerb_fgetstring */


void 
gerb_ungetc(gerb_file_t *fd)
{
    if (fd->ptr)
	fd->ptr--;

    return;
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
        for (i = 0; paths[i] != NULL; i++) {
            printf("%s():  paths[%d] = \"%s\"\n", __FUNCTION__, i, paths[i]);
        }
    }
#endif

    for (i = 0; paths[i] != NULL; i++) {
        DPRINTF("%s():  Try paths[%d] = \"%s\"\n", __FUNCTION__, i, paths[i]);

	std::string curr_path;
	bool have_curr_path = false;

	/*
	 * Environment variables start with a $ sign 
	 */
	if (paths[i][0] == '$') {
	    const char *tmp = strchr(paths[i], '/');
	    int len;

	    /* Extract environment name. Remember we start with a $ */

	    if (tmp == NULL) 
		len = strlen(paths[i]) - 1;
	    else
		len = tmp - paths[i] - 1;
	    std::string env_name(paths[i] + 1, len);

	    const char *env_value = getenv(env_name.c_str());
            DPRINTF("%s():  Trying \"%s\" = \"%s\" from the environment\n",
                __FUNCTION__, env_name.c_str(),
                env_value == NULL ? "(null)" : env_value);

	    if (env_value != NULL) {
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

	  DPRINTF("%s():  Tring to access \"%s\"\n", __FUNCTION__,
		  complete_path.c_str());

	  if (access(complete_path.c_str(), R_OK) != -1)
	    break;

	  complete_path.clear();
	}
    }

    if (complete_path.empty())
      errno = ENOENT;

    DPRINTF("%s():  returning complete_path = \"%s\"\n", __FUNCTION__,
	    complete_path.empty() ? "(null)" : complete_path.c_str());

    return complete_path;
} /* gerb_find_file */
