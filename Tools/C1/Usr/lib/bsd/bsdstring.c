// The BSD string functions c1's <string.h> lacks, for the BSD
// compatibility package.
// The case-blind ones fold A to Z only, as the "C" locale does.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <stdlib.h>
#include <string.h>

// Returns c in lower case when it is A to Z, else c.
static int
foldCase(int c)
{
    if( (c >= 'A') && (c <= 'Z') )
    {
        return (c + ('a' - 'A'));
    }
    return c;
}

// Returns a copy of s in memory from malloc, or NULL when there is no room
// (errno ENOMEM, malloc's).
char *
strdup(const char *sP)
{
size_t n;
char *copyP;

    n = (strlen(sP) + 1);
    copyP = malloc(n);
    if( copyP )
    {
        memcpy(copyP, sP, n);
    }
    return copyP;
}

// Copies src to dst up to and including the first c, at most n chars.
// Returns the char after the c in dst, or NULL when no c was copied.
void *
memccpy(void *restrict dstP, const void *restrict srcP, int c, size_t n)
{
unsigned char *dP;
const unsigned char *sP;

    dP = dstP;
    sP = srcP;
    while( n > 0 )
    {
        *dP = *sP;
        dP++;
        if( *sP == (unsigned char)c )
        {
            return dP;
        }
        sP++;
        n--;
    }
    return NULL;
}

// Returns less than, equal to or more than 0 as s1 sorts before, with or
// after s2, case ignored.
int
strcasecmp(const char *s1P, const char *s2P)
{
int c1;
int c2;

    do
    {
        c1 = foldCase(*(const unsigned char *)s1P);
        c2 = foldCase(*(const unsigned char *)s2P);
        s1P++;
        s2P++;
    }
    while( (c1 == c2) && (c1 != 0) );
    return (c1 - c2);
}

// Compares as strcasecmp does, at most n chars.
int
strncasecmp(const char *s1P, const char *s2P, size_t n)
{
int c1;
int c2;

    while( n > 0 )
    {
        c1 = foldCase(*(const unsigned char *)s1P);
        c2 = foldCase(*(const unsigned char *)s2P);
        if( (c1 != c2) || (c1 == 0) )
        {
            return (c1 - c2);
        }
        s1P++;
        s2P++;
        n--;
    }
    return 0;
}

// Takes the token at *stringp, ending it at the first char of delim with
// a 0, and moves *stringp past it, or to NULL at the string's end.
// Returns the token, or NULL when *stringp is NULL.
char *
strsep(char **stringPP, const char *delimP)
{
char *startP;
char *sP;

    startP = *stringPP;
    if( !startP )
    {
        return NULL;
    }
    for( sP = startP; *sP; sP++ )
    {
        if( strchr(delimP, *sP) )
        {
            *sP = '\0';
            *stringPP = (sP + 1);
            return startP;
        }
    }
    *stringPP = NULL;
    return startP;
}

// Returns the first place needle is in haystack, case ignored, haystack
// for an empty needle, or NULL when it is not there.
char *
strcasestr(const char *haystackP, const char *needleP)
{
size_t n;

    n = strlen(needleP);
    for( ; *haystackP; haystackP++ )
    {
        if( strncasecmp(haystackP, needleP, n) == 0 )
        {
            return (char *)haystackP;
        }
    }
    return ((n == 0)?(char *)haystackP:NULL);
}

// Returns the first place needle is in the first len chars of haystack,
// haystack for an empty needle, or NULL when it is not there.
char *
strnstr(const char *haystackP, const char *needleP, size_t len)
{
size_t n;

    n = strlen(needleP);
    if( n == 0 )
    {
        return (char *)haystackP;
    }
    while( (len >= n) && *haystackP )
    {
        if( strncmp(haystackP, needleP, n) == 0 )
        {
            return (char *)haystackP;
        }
        haystackP++;
        len--;
    }
    return NULL;
}

// Returns the place of i's lowest 1 bit, the lowest bit 1, or 0 when i is
// 0.
int
ffs(int i)
{
unsigned int u;
int place;

    u = (unsigned int)i;
    if( u == 0 )
    {
        return 0;
    }
    place = 1;
    while( (u & 1) == 0 )
    {
        u = (u >> 1);
        place++;
    }
    return place;
}
