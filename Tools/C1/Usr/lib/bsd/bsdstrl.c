// strlcpy() and strlcat() for the BSD compatibility package.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <string.h>

// Copies src to dst, at most size - 1 chars, ending dst with a NUL when
// size is not 0.
// Returns src's length, so a result of size or more means it was cut.
size_t
strlcpy(char *restrict dstP, const char *restrict srcP, size_t size)
{
size_t n;
size_t k;

    n = strlen(srcP);
    if( size > 0 )
    {
        k = ( (n >= size)?(size - 1):n );
        memcpy(dstP, srcP, k);
        dstP[k] = '\0';
    }
    return n;
}

// Appends src to dst's string, dst holding at most size chars with its
// NUL.
// Returns the length dst's string and src would make, so a result of size
// or more means it was cut.
// It is size plus src's length when dst's first size chars hold no NUL.
size_t
strlcat(char *restrict dstP, const char *restrict srcP, size_t size)
{
size_t d;

    d = 0;
    while( (d < size) && dstP[d] )
    {
        d++;
    }
    if( d == size )
    {
        return (size + strlen(srcP));
    }
    return (d + strlcpy((dstP + d), srcP, (size - d)));
}
