// inttypes.c - <inttypes.h>'s functions on the greatest-width types
// (C99 7.8.2).
// intmax_t is long and uintmax_t unsigned long, so each is its <stdlib.h>
// counterpart under C99's name.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

#include <inttypes.h>
#include <stdlib.h>

// j's magnitude; INTMAX_MIN's is INTMAX_MAX, ones' complement being
// symmetric, so no value overflows.
intmax_t
imaxabs(intmax_t j)
{
    if( j < 0 )
    {
        return -j;
    }
    return j;
}

// numer / denom and numer % denom together, as ldiv gives them.
// The remainder is found by a long multiply, not a second long division.
imaxdiv_t
imaxdiv(intmax_t numer, intmax_t denom)
{
imaxdiv_t r;

    r.quot = (numer / denom);
    r.rem = (numer - (r.quot * denom));
    return r;
}

// strtol, whose long is intmax_t.
// Past the range it gives INTMAX_MIN or INTMAX_MAX with ERANGE.
intmax_t
strtoimax(const char *nptr, char **endptr, int base)
{
    return strtol(nptr, endptr, base);
}

// strtoul, whose unsigned long is uintmax_t.
// Past the range it gives UINTMAX_MAX with ERANGE.
uintmax_t
strtoumax(const char *nptr, char **endptr, int base)
{
    return strtoul(nptr, endptr, base);
}
