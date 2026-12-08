/* raii.h -- this file is a part of gerbv.
 *
 * Small RAII helper so a FILE* is released on every path, including
 * early-error returns, instead of relying on a trailing fclose(). */
#ifndef GERBV_RAII_H
#define GERBV_RAII_H

#include <cstdio>
#include <memory>

inline void gerbv_file_close(FILE *f)
{
	if (f != nullptr) {
		std::fclose(f);
	}
}

using FilePtr = std::unique_ptr<FILE, void (*)(FILE *)>;

inline FilePtr gerbv_open_file(const char *name, const char *mode)
{
	return FilePtr(std::fopen(name, mode), &gerbv_file_close);
}

#endif /* GERBV_RAII_H */