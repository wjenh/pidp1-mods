// diag.c - c1's diagnostics.
// Every message goes to stderr as "file:line: error: text" or
// "file:line: warning: text".
// The location is the one cpp's line markers give, so it names the user's
// file and line, not the preprocessed text.
// After MAX_ERRORS errors in one run the compiler stops, since later ones
// are almost always echoes of the first.

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "diag.h"

#define MAX_ERRORS 100

int gErrorCount = 0;
int gWarningCount = 0;
int gDiagQuiet = 0;

// Writes one diagnostic of the given kind.
static void
diagEmit(SrcLoc loc, const char *kindP, const char *fmtP, va_list args)
{
    if( loc.fileP )
    {
        fprintf(stderr, "%s:%d: %s: ", loc.fileP, loc.line, kindP);
    }
    else
    {
        fprintf(stderr, "c1: %s: ", kindP);
    }
    vfprintf(stderr, fmtP, args);
    fputc('\n', stderr);
}

// Reports an error at loc.
// The run fails, but checking goes on.
void
diagError(SrcLoc loc, const char *fmtP, ...)
{
va_list args;

    va_start(args, fmtP);
    diagEmit(loc, "error", fmtP, args);
    va_end(args);
    gErrorCount++;
    if( gErrorCount >= MAX_ERRORS )
    {
        fprintf(stderr, "c1: too many errors, stopping\n");
        exit(1);
    }
}

// Reports a warning at loc, unless -w set gDiagQuiet.
// The run does not fail on it.
// Notes:
// - A quiet warning is still counted, so nothing keyed to the count
//   changes under -w.
void
diagWarning(SrcLoc loc, const char *fmtP, ...)
{
va_list args;

    gWarningCount++;
    if( gDiagQuiet )
    {
        return;
    }
    va_start(args, fmtP);
    diagEmit(loc, "warning", fmtP, args);
    va_end(args);
}

// Reports an error with no source location, such as one in the command line
// or the host, and exits with status 1.
void
diagFatal(const char *fmtP, ...)
{
va_list args;

    va_start(args, fmtP);
    fprintf(stderr, "c1: fatal: ");
    vfprintf(stderr, fmtP, args);
    fputc('\n', stderr);
    va_end(args);
    exit(1);
}

// Clears the counts for a fresh run over the next file.
void
diagReset(void)
{
    gErrorCount = 0;
    gWarningCount = 0;
}
