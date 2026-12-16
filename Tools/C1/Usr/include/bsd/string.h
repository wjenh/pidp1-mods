#ifndef COMPAT_BSD_STRINGS_H
#define COMPAT_BSD_STRINGS_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here are the string functions.
// 16-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)

#include_next <string.h>

#define bcopy(src, dst, len) ((void)memmove((dst), (src), (len)))
#define bzero(b, len)        ((void)memset((b), 0, (len)))
#define bcmp(b1, b2, len)    memcmp((b1), (b2), (len))
#define index(s, c)          strchr((s), (c))
#define rindex(s, c)         strrchr((s), (c))

// The case-blind calls fold A to Z only, as the "C" locale does.
char *strdup( const char *s );
void *memccpy( void *restrict dst, const void *restrict src, int c, size_t n );
int strcasecmp( const char *s1, const char *s2 );
int strncasecmp( const char *s1, const char *s2, size_t n );
char *strsep( char **stringp, const char *delim );
char *strcasestr( const char *haystack, const char *needle );
char *strnstr( const char *haystack, const char *needle, size_t len );
int ffs( int i );

// strlcpy copies at most size - 1 chars and always ends dst with a NUL
// when size is not 0.
// strlcat appends likewise to dst's string within size.
// Each returns the length it tried to make, so a result of size or more
// means the string was cut.
size_t strlcpy( char *restrict dst, const char *restrict src, size_t size );
size_t strlcat( char *restrict dst, const char *restrict src, size_t size );

#endif
