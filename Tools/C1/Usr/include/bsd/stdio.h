#ifndef COMPAT_BSD_STDIO_H
#define COMPAT_BSD_STDIO_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here is fgetln().
// The function fdopen() is c1's, in <stdio.h>.
// 16-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)

#include <sys/types.h>
#include_next <stdio.h>

// Returns the next line of the stream, its '\n' included when it has one,
// and its length in *len.
// The line is not NUL-terminated, and it stays good until the next fgetln()
// call on any stream, since the layer keeps one buffer for all.
// Returns NULL with *len 0 at the end of the input, or with errno ENOMEM
// when the heap has no room for the line.
char *fgetln(FILE *stream, size_t *len);

#endif
