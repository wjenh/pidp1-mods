// diag.h - c1's diagnostics.
// It declares source locations, errors and warnings in the form gcc writes
// them, "file:line: error: text", and the error count the driver turns into
// its exit status.

#ifndef DIAG_H
#define DIAG_H

// A place in the source, as cpp's line markers name it.
// fileP is interned.
typedef struct SrcLoc
{
    const char *fileP;
    int line;
} SrcLoc;

extern int gErrorCount;
extern int gWarningCount;

// Set by -w, under which warnings are counted but not written.
extern int gDiagQuiet;

void diagError(SrcLoc loc, const char *fmtP, ...);
void diagWarning(SrcLoc loc, const char *fmtP, ...);
void diagFatal(const char *fmtP, ...);
void diagReset(void);

#endif
