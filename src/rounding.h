/* rounding.h -- this file is a part of gerbv.
 *
 * Shared rounding helper for the export code.  Deliberately keeps the
 * legacy floor(x + 0.5) behaviour ("round half toward +infinity"), which
 * disagrees with std::round (round half away from zero) on negative
 * inputs.  Export output is compared byte-exact against golden files,
 * so do not change the rounding mode. */
#ifndef GERBV_ROUNDING_H
#define GERBV_ROUNDING_H

#include <cmath>

/// Round to nearest, halves toward +infinity: floor(x + 0.5).
inline double round_half_up(double x)
{
	return std::floor(x + 0.5);
}

#endif /* GERBV_ROUNDING_H */