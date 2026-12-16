// fgetln() for the BSD compatibility package.
// One buffer from the heap serves every stream, grown as a longer line
// needs it, so a line is good only until the next call.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

#define LINE_STEP 80            // the chars the buffer grows by

static char *gLineP;            // the buffer, NULL until the first line
static size_t gLineSize;        // and its chars

// Reads the next line of streamP, its '\n' included, with its length in
// *lenP.
// Returns the line, not NUL-terminated, or NULL with *lenP 0 at the end of
// the input or when the heap has no room (errno ENOMEM, realloc's).
char *
fgetln(FILE *streamP, size_t *lenP)
{
size_t n;
int c;
char *newP;

    n = 0;
    while( (c = getc(streamP)) != EOF )
    {
        if( n == gLineSize )
        {
            newP = realloc(gLineP, (gLineSize + LINE_STEP));
            if( !newP )
            {
                *lenP = 0;
                return NULL;
            }
            gLineP = newP;
            gLineSize = (gLineSize + LINE_STEP);
        }
        gLineP[n] = (char)c;
        n++;
        if( c == '\n' )
        {
            break;
        }
    }
    *lenP = n;
    return ( (n == 0)?NULL:gLineP );
}
