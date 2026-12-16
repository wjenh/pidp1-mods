// errno.c - c1's errno, set by the descriptor and stream functions when
// they fail, by the mathematical functions and strtod (EDOM, ERANGE), and
// by malloc, calloc and realloc (ENOMEM).
// None of them clears it.
// It is linked only when the program reaches it.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <errno.h>

int errno;
