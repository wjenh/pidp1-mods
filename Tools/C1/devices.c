// devices.c - c1's #pragma device, the drivers a program has.
// #pragma device(name, ...) may appear in any of the program's files, and
// the union of all of them is kept.
// The names are tty, ptr, ptp, dcs, drum, microtape, lpt, plotter, fs, ufs
// and disk, the IBM 1301.
// fs is the file system on whichever of drum, microtape and disk is also
// named, so fs with none of them is an error at its line.
// fs(N) gives the volumes it mounts at once, N 1 to FOPEN_MAX (2 without),
// and fs(N, F) also the volume files open at once, F 1 to FOPEN_MAX - 3
// (5 without), each with its block buffer.
// ufs is the host's files, through IOT 40, needing no other device.
// ufs(N), N 1 to FOPEN_MAX - 3 (5 without), is the host files open at
// once, each with a buffer; ufs(buffered) buffers their writes too.
// ufs(binary) opens every host file binary, as fopen's "b" does, for a
// program whose sources cannot say "b", such as a BSD program's.
// Any of the three may be given together, in any order.
// lpt is the Type 62 line printer and lpt(64) the Type 64; no program can
// tell them apart, so the program says which, and lpt(62) and lpt(64) in
// one program are an error.
// plotter is accepted and does nothing, since the plotter's functions are
// linked when a program reaches them, as the displays' are.
//
// The library's C files are compiled after the program's, so the drivers
// reach them as preprocessor names.
// Each named driver is __C1_DEV_<NAME>, and the library's descriptor layer
// compiles only those, so a driver not named is never reached and never
// emitted.
// A program with no #pragma device has the console's names, tty, and DCS2
// line 0 (__C1_DEV_DCS0) when its console may be DCS2.
//
// #pragma console(none), in any of the program's files, says the program
// has no console.
// The library and the packages are then compiled with __C1_NO_CONSOLE, so
// descriptors 0, 1 and 2 are not open and a read or a write links neither
// console.am1 nor dcs.am1.
// callgraph.c refuses a program with the pragma that reaches the console.
//
// The stream layer (__C1_STREAMS) is compiled into the library's shared
// functions, fgets and the formatter, only when the program names a
// function of it, so a program using only the console carries none of it.
// So are the formatter's long conversions (__C1_LONG), only when the
// program's files use a long (progUsesLong), and its floating ones
// (__C1_FLOAT), only when they use a floating type (progUsesFloat).
//
// Each of these C89 features of the library is compiled only for a program
// that names a function needing it:
//   __C1_UNGETC (ungetc), __C1_SETVBUF (setvbuf, setbuf), __C1_FREOPEN
//   (freopen), __C1_TMPFILE (tmpfile), __C1_PF_BOUND (snprintf,
//   vsnprintf), __C1_SIGNAL (signal; the line editor's ^C raises SIGINT
//   rather than calling exit), and the scanf family's console source
//   __C1_SCANF_CON (scanf, vscanf) and stream source __C1_SCANF_FILE
//   (fscanf, vfscanf), each with __C1_UNGETC for the char a scan pushes
//   back.
// The console's termios settings are compiled likewise, in two parts.
// The core the curses set, __C1_TERMIOS, is compiled for a program or
// package that names tcsetattr, or tcflush, which drops the line editor's
// input.
// The rest, __C1_TERMIOS_ALL, is compiled only when the program's own files
// name tcsetattr.
// The library's and the packages' waits test the alarm, __C1_ALARM, only
// when the program's own files name alarm or setitimer.
// Four parts of the curses are likewise compiled only when the program's own
// files name a call that needs them.
// The timed key wait, __C1_CURS_TIMEOUT, is for wtimeout and halfdelay.
// The record of nl and nonl, __C1_CURS_NL, is for is_nl.
// The Type 340's hidden cursor, __C1_CURS_CURSOR, is for curs_set.
// The body of mousemask, __C1_CURS_MOUSE, is for mousemask alone.
// Its mmask_t is a long, which would otherwise compile the library's long
// conversions into every curses program (progUsesLong).
// devPackageDefines gives these names before the packages are compiled.
// printf's C99 forms, __C1_PF_C99, are compiled for a program one of whose
// formats holds one, as pfsplit.c's pfFormatsC99 finds.
// Its precision on %s, %c and the integers, __C1_PF_PREC, is compiled
// likewise by pfFormatsPrec, and its +, space and # flags there,
// __C1_PF_FLAGS, by pfFormatsFlags.
// Where a format cannot be seen, such as one kept in a table, any string
// literal of the program's counts.
// #pragma formats(all) makes any literal count everywhere.
// #pragma tmpdir "PATH" names the volume for tmpfile and tmpnam as
// __C1_TMPDIR, a string the library places only when it reaches them.
// PATH is at most 15 chars, so PATH:TMPnnnn fits L_tmpnam (PATH/TMPnnnn
// for a host directory).
//
// 01-Dec-2026 wje/claude initial version

#include <stdlib.h>
#include <string.h>

#include "diag.h"
#include "gen.h"

#define C1_FOPEN_MAX 8         // the library's FOPEN_MAX (<stdio.h>)
#define FS_DEFAULT 2
#define UFS_MAX (C1_FOPEN_MAX - 3)  // the host files open at once, at most,
                                    // the descriptors past the console's
#define FS_FILES_MAX (C1_FOPEN_MAX - 3) // and the volume files, likewise

enum
{
    DEV_TTY = 01,
    DEV_PTR = 02,
    DEV_PTP = 04,
    DEV_DCS = 010,
    DEV_DRUM = 020,
    DEV_MICROTAPE = 040,
    DEV_FS = 0100,
    DEV_LPT = 0200,
    DEV_PLOTTER = 0400,
    DEV_UFS = 01000,
    DEV_DISK = 02000
};

static const struct
{
    const char *nameP;
    int bit;
    const char *defineP;
} gDevNames[] =
{
    { "tty", DEV_TTY, "-D__C1_DEV_TTY=1" },
    { "ptr", DEV_PTR, "-D__C1_DEV_PTR=1" },
    { "ptp", DEV_PTP, "-D__C1_DEV_PTP=1" },
    { "dcs", DEV_DCS, "-D__C1_DEV_DCS=1" },
    { "drum", DEV_DRUM, "-D__C1_DEV_DRUM=1" },
    { "microtape", DEV_MICROTAPE, "-D__C1_DEV_MICROTAPE=1" },
    { "fs", DEV_FS, NULL },
    { "lpt", DEV_LPT, NULL },
    { "plotter", DEV_PLOTTER, NULL },
    { "ufs", DEV_UFS, "-D__C1_DEV_UFS=1" },
    { "disk", DEV_DISK, "-D__C1_DEV_DISK=1" },
    { NULL, 0, NULL }
};

// The functions of the stream layer (<fcntl.h>, <unistd.h>,
// <pdp1/devctl.h> and <stdio.h>'s streams).
static const char *const gStreamNames[] =
{
    "open", "close", "read", "write", "lseek", "fcntl", "devctl",
    "fopen", "fdopen", "fclose", "fgetc", "getc", "fputc", "putc", "fputs", "fprintf",
    "fread", "fwrite", "fseek", "ftell", "feof", "ferror", "clearerr",
    "fflush", "fileno",
    "ungetc", "rewind", "fgetpos", "fsetpos", "freopen", "setbuf", "setvbuf",
    "tmpfile", "perror", "vfprintf", "fscanf", "vfscanf",
    NULL
};

// The names each of the C89 features above is compiled for; a scan pushes
// back the char it stops at, so the scanf family's console and stream
// sources compile ungetc.
static const char *const gUngetcNames[] =
{
    "ungetc", "scanf", "vscanf", "fscanf", "vfscanf", NULL
};
static const char *const gScanfConNames[] = { "scanf", "vscanf", NULL };
static const char *const gScanfFileNames[] = { "fscanf", "vfscanf", NULL };
static const char *const gSetvbufNames[] = { "setvbuf", "setbuf", NULL };
static const char *const gFreopenNames[] = { "freopen", NULL };
static const char *const gTmpfileNames[] = { "tmpfile", NULL };
static const char *const gBoundNames[] = { "snprintf", "vsnprintf", NULL };
static const char *const gSignalNames[] = { "signal", NULL };
static const char *const gTermiosNames[] = { "tcsetattr", "tcflush", NULL };
static const char *const gAlarmNames[] = { "alarm", "setitimer", NULL };
static const char *const gCursTimeoutNames[] = { "wtimeout", "halfdelay", NULL };
static const char *const gCursNlNames[] = { "is_nl", NULL };
static const char *const gCursCursorNames[] = { "curs_set", NULL };
static const char *const gCursMouseNames[] = { "mousemask", NULL };
static const char *const gTermiosAllNames[] = { "tcsetattr", NULL };

#define TMPDIR_MAX 15           // L_tmpnam 24, less ":TMPnnnn" and the zero

static int gDevMask = 0;        // the DEV_ bits named
static int gDevAny = 0;         // a #pragma device naming a driver was read
static int gFsVolumes = 0;      // fs(N)'s N, 0 when not given
static int gFsFiles = 0;        // fs(N, F)'s F, the largest named, 0 when none
static SrcLoc gFsLoc;           // where fs was first named
static int gLptType = 0;        // lpt(N)'s N, 0 when not given
static int gUfsFiles = 0;       // ufs(N)'s N, the largest named, 0 when none
static int gUfsBuffered = 0;    // ufs(buffered) was named
static int gUfsBinary = 0;      // ufs(binary) was named
static char gTmpDir[TMPDIR_MAX + 1];    // #pragma tmpdir's path, "" when none
static int gFormatsAll = 0;     // a #pragma formats(all) was read
static int gNoConsole = 0;      // a #pragma console(none) was read
static int gConsoleClosed = 0;  // the program's files are read, so a later
                                // #pragma console is a package's

// Skip blanks.
static const char *
skipBlanks(const char *pP)
{
    while( (*pP == ' ') || (*pP == '\t') )
    {
        pP++;
    }
    return pP;
}

// fs's parentheses, pP just past the '(', a number of volumes, 1 to
// C1_FOPEN_MAX, and optionally after a comma a number of volume files open
// at once, 1 to FS_FILES_MAX; the largest of each named is kept.
// Returns the text after the ')', or NULL with the error reported at loc.
static const char *
fsOptions(SrcLoc loc, const char *pP)
{
long count;

    pP = skipBlanks(pP);
    if( (*pP >= '0') && (*pP <= '9') )
    {
        count = strtol(pP, (char **)&pP, 10);
        pP = skipBlanks(pP);
        if( (count >= 1) && (count <= C1_FOPEN_MAX) )
        {
            if( count > gFsVolumes )
            {
                gFsVolumes = (int)count;
            }
            if( *pP == ')' )
            {
                return skipBlanks(pP + 1);
            }
            if( *pP == ',' )
            {
                pP = skipBlanks(pP + 1);
                if( (*pP >= '0') && (*pP <= '9') )
                {
                    count = strtol(pP, (char **)&pP, 10);
                    pP = skipBlanks(pP);
                    if( (*pP == ')') && (count >= 1) && (count <= FS_FILES_MAX) )
                    {
                        if( count > gFsFiles )
                        {
                            gFsFiles = (int)count;
                        }
                        return skipBlanks(pP + 1);
                    }
                }
            }
        }
    }
    diagError(loc, "#pragma device: fs(N, F) takes a number of volumes, 1 to %d, and, as an option, of files open at once, 1 to %d", C1_FOPEN_MAX, FS_FILES_MAX);
    return NULL;
}

// ufs's parentheses, pP just past the '(', a number of host files, 1 to
// UFS_MAX, buffered and binary, each at most once, in any order, between
// commas.
// Returns the text after the ')', or NULL with the error reported at loc.
static const char *
ufsOptions(SrcLoc loc, const char *pP)
{
const char *startP;
long count;
int gotCount;
int gotBuffered;
int gotBinary;

    gotCount = 0;
    gotBuffered = 0;
    gotBinary = 0;
    for( ;; )
    {
        pP = skipBlanks(pP);
        if( (*pP >= '0') && (*pP <= '9') && !gotCount )
        {
            count = strtol(pP, (char **)&pP, 10);
            if( (count < 1) || (count > UFS_MAX) )
            {
                break;
            }
            gotCount = 1;
            if( count > gUfsFiles )
            {
                gUfsFiles = (int)count;
            }
        }
        else
        {
            startP = pP;
            while( (*pP >= 'a') && (*pP <= 'z') )
            {
                pP++;
            }
            if( !gotBuffered && ((pP - startP) == 8) && (strncmp(startP, "buffered", 8) == 0) )
            {
                gotBuffered = 1;
                gUfsBuffered = 1;
            }
            else if( !gotBinary && ((pP - startP) == 6) && (strncmp(startP, "binary", 6) == 0) )
            {
                gotBinary = 1;
                gUfsBinary = 1;
            }
            else
            {
                break;
            }
        }
        pP = skipBlanks(pP);
        if( *pP == ')' )
        {
            return skipBlanks(pP + 1);
        }
        if( *pP != ',' )
        {
            break;
        }
        pP++;
    }
    diagError(loc, "#pragma device: ufs(...) takes a number of host files, 1 to %d, buffered and binary, each at most once", UFS_MAX);
    return NULL;
}

// Read a #pragma device from textP, a #pragma line's text after "pragma",
// reporting errors at loc.
// Returns nonzero when it is a #pragma device, zero for any other.
int
devPragma(SrcLoc loc, const char *textP)
{
const char *pP;
const char *startP;
char name[32];
size_t len;
long count;
int i;

    if( (strncmp(textP, "device", 6) != 0) || ((textP[6] != '(') && (textP[6] != ' ') && (textP[6] != '\t') && (textP[6] != '\n') && (textP[6] != '\0')) )
    {
        return 0;
    }
    pP = skipBlanks(textP + 6);
    if( *pP != '(' )
    {
        diagError(loc, "#pragma device needs its devices in parentheses");
        return 1;
    }
    pP = skipBlanks(pP + 1);
    for( ;; )
    {
        startP = pP;
        while( ((*pP >= 'a') && (*pP <= 'z')) || ((*pP >= 'A') && (*pP <= 'Z')) || ((*pP >= '0') && (*pP <= '9')) || (*pP == '_') )
        {
            pP++;
        }
        len = (size_t)(pP - startP);
        if( len == 0 )
        {
            diagError(loc, "#pragma device needs a device name");
            return 1;
        }
        if( len >= sizeof(name) )
        {
            len = sizeof(name) - 1;
        }
        memcpy(name, startP, len);
        name[len] = '\0';
        for( i = 0; gDevNames[i].nameP; i++ )
        {
            if( strcmp(gDevNames[i].nameP, name) == 0 )
            {
                break;
            }
        }
        if( !gDevNames[i].nameP )
        {
            diagError(loc, "#pragma device: unknown device '%s'", name);
            return 1;
        }
        if( (gDevNames[i].bit == DEV_FS) && !(gDevMask & DEV_FS) )
        {
            gFsLoc = loc;
        }
        // plotter names no driver, so a program naming it alone keeps
        // the console's names, as one with no pragma does.
        if( gDevNames[i].bit != DEV_PLOTTER )
        {
            gDevAny = 1;
        }
        gDevMask |= gDevNames[i].bit;
        pP = skipBlanks(pP);
        if( (*pP == '(') && (gDevNames[i].bit == DEV_FS) )
        {
            pP = fsOptions(loc, (pP + 1));
            if( !pP )
            {
                return 1;
            }
        }
        else if( (*pP == '(') && (gDevNames[i].bit == DEV_LPT) )
        {
            pP = skipBlanks(pP + 1);
            count = (((*pP >= '0') && (*pP <= '9')) ? strtol(pP, (char **)&pP, 10) : 0);
            pP = skipBlanks(pP);
            if( (*pP != ')') || ((count != 62) && (count != 64)) )
            {
                diagError(loc, "#pragma device: lpt(N) needs a printer type, 62 or 64");
                return 1;
            }
            if( gLptType && (gLptType != count) )
            {
                diagError(loc, "#pragma device: lpt(62) and lpt(64) both named");
                return 1;
            }
            gLptType = (int)count;
            pP = skipBlanks(pP + 1);
        }
        else if( (*pP == '(') && (gDevNames[i].bit == DEV_UFS) )
        {
            pP = ufsOptions(loc, (pP + 1));
            if( !pP )
            {
                return 1;
            }
        }
        if( *pP == ',' )
        {
            pP = skipBlanks(pP + 1);
            continue;
        }
        if( *pP == ')' )
        {
            break;
        }
        diagError(loc, "#pragma device: expected ',' or ')' after '%s'", name);
        return 1;
    }
    pP = skipBlanks(pP + 1);
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(loc, "unexpected text after #pragma device(...)");
    }
    return 1;
}

// Read a #pragma tmpdir "PATH" from textP, a #pragma line's text after
// "pragma", reporting errors at loc.
// Returns nonzero when it is a #pragma tmpdir, zero for any other.
int
devTmpdirPragma(SrcLoc loc, const char *textP)
{
const char *pP;
const char *startP;
size_t len;

    if( (strncmp(textP, "tmpdir", 6) != 0) || ((textP[6] != '"') && (textP[6] != ' ') && (textP[6] != '\t') && (textP[6] != '\n') && (textP[6] != '\0')) )
    {
        return 0;
    }
    pP = skipBlanks(textP + 6);
    if( *pP != '"' )
    {
        diagError(loc, "#pragma tmpdir needs a device path in quotes");
        return 1;
    }
    // PATH is a device path as fopen takes it, of 1 to TMPDIR_MAX printing
    // chars with no quote or backslash; a second pragma must name the same.
    startP = (pP + 1);
    for( pP = startP; (*pP != '"') && (*pP != '\n') && (*pP != '\0'); pP++ )
    {
        if( (*pP < ' ') || (*pP > '~') || (*pP == '\\') )
        {
            diagError(loc, "#pragma tmpdir: a device path has printing chars only, and no backslash");
            return 1;
        }
    }
    if( *pP != '"' )
    {
        diagError(loc, "#pragma tmpdir needs a device path in quotes");
        return 1;
    }
    len = (size_t)(pP - startP);
    if( len == 0 )
    {
        diagError(loc, "#pragma tmpdir needs a device path in quotes");
        return 1;
    }
    if( len > TMPDIR_MAX )
    {
        diagError(loc, "#pragma tmpdir: the path is longer than %d chars", TMPDIR_MAX);
        return 1;
    }
    if( gTmpDir[0] && ((strlen(gTmpDir) != len) || (strncmp(gTmpDir, startP, len) != 0)) )
    {
        diagError(loc, "#pragma tmpdir names a second path");
        return 1;
    }
    memcpy(gTmpDir, startP, len);
    gTmpDir[len] = '\0';
    pP = skipBlanks(pP + 1);
    if( (*pP != '\n') && (*pP != '\0') )
    {
        diagError(loc, "unexpected text after #pragma tmpdir \"PATH\"");
    }
    return 1;
}

// Reads a #pragma formats(all) from textP, a #pragma line's text after
// "pragma", reporting errors at loc.
// Returns nonzero when it is a #pragma formats, zero for any other.
// Notes:
// - formats(all) makes every string literal of the program's count as a
//   format that may hold one of printf's forms compiled on demand.
int
devFormatsPragma(SrcLoc loc, const char *textP)
{
const char *pP;

    if( (strncmp(textP, "formats", 7) != 0) || ((textP[7] != '(') && (textP[7] != ' ') && (textP[7] != '\t') && (textP[7] != '\n') && (textP[7] != '\0')) )
    {
        return 0;
    }
    pP = skipBlanks(textP + 7);
    if( *pP == '(' )
    {
        pP = skipBlanks(pP + 1);
        if( strncmp(pP, "all", 3) == 0 )
        {
            pP = skipBlanks(pP + 3);
            if( *pP == ')' )
            {
                gFormatsAll = 1;
                pP = skipBlanks(pP + 1);
                if( (*pP != '\n') && (*pP != '\0') )
                {
                    diagError(loc, "unexpected text after #pragma formats(all)");
                }
                return 1;
            }
        }
    }
    diagError(loc, "#pragma formats takes (all) alone");
    return 1;
}

// Returns nonzero when the program has a #pragma formats(all).
int
devFormatsAll(void)
{
    return gFormatsAll;
}

// Reads a #pragma console(none) from textP, a #pragma line's text after
// "pragma", reporting errors at loc.
// Returns nonzero when it is a #pragma console, zero for any other.
// Notes:
// - A package's file is refused, since only the program knows whether it
//   has a console.
// - -console with it is an error, whichever console it names.
int
devConsolePragma(SrcLoc loc, const char *textP)
{
const char *pP;

    if( (strncmp(textP, "console", 7) != 0) || ((textP[7] != '(') && (textP[7] != ' ') && (textP[7] != '\t') && (textP[7] != '\n') && (textP[7] != '\0')) )
    {
        return 0;
    }
    pP = skipBlanks(textP + 7);
    if( *pP == '(' )
    {
        pP = skipBlanks(pP + 1);
        if( strncmp(pP, "none", 4) == 0 )
        {
            pP = skipBlanks(pP + 4);
            if( *pP == ')' )
            {
                pP = skipBlanks(pP + 1);
                if( (*pP != '\n') && (*pP != '\0') )
                {
                    diagError(loc, "unexpected text after #pragma console(none)");
                }
                else if( gConsoleClosed )
                {
                    diagError(loc, "#pragma console(none): only the program's own files say it has no console, not a package's");
                }
                else if( gGenConsoleGiven )
                {
                    diagError(loc, "#pragma console(none) and -console: a program with no console starts on none");
                }
                else
                {
                    gNoConsole = 1;
                }
                return 1;
            }
        }
    }
    diagError(loc, "#pragma console takes (none) alone");
    return 1;
}

// Returns nonzero when the program has a #pragma console(none).
int
devNoConsole(void)
{
    return gNoConsole;
}

// Nonzero when the program has a #pragma device.
int
devAny(void)
{
    return gDevAny;
}

// Check the union of the program's #pragma device lines, once all its
// files are read; fs needs a device to be on.
// #pragma console is closed to the files read later, and #pragma args,
// which reads the console, is refused with it.
void
devCheck(void)
{
const char *promptP;
SrcLoc loc;

    gConsoleClosed = 1;
    if( gNoConsole )
    {
        if( progArgsPragma(&promptP, &loc) )
        {
            diagError(loc, "#pragma args reads the console, and #pragma console(none) says the program has none");
        }
        // #pragma device(tty) borrows console.am1's code, and the punch is
        // the console that brings in no more of it.
        gGenConsole = CONS_PUNCH;
    }
    if( (gDevMask & DEV_FS) && !(gDevMask & (DEV_DRUM | DEV_MICROTAPE | DEV_DISK)) )
    {
        diagError(gFsLoc, "#pragma device: fs needs drum, microtape or disk named too");
    }
}

// Nonzero when the program names the file system, #pragma device(fs).
int
devFsNamed(void)
{
    return ( (gDevMask & DEV_FS) != 0 );
}

// Write the am1 lines that include the file system's library (Am1Includes'
// FILESYSTEM) with the mount and format of each device the program names,
// the calls fd.c makes through devio.am1's __c1_fscall.
// The drum's layer is built as DRUM/drum.ah's default, with tracks of 0,
// never DR_FIXEDTRACKS.
// fd.c mounts a "drum:F:NAME" volume by its first track alone, which the
// name gives only at run time.
void
devFsLibrary(FILE *outP)
{
    fprintf(outP, "#include <FILESYSTEM/fsio.ac>\n#include <FILESYSTEM/fscreate.ac>\n"
            "#include <FILESYSTEM/fstrim.ac>\n#include <FILESYSTEM/fsrename.ac>\n"
            "#include <FILESYSTEM/fsdelete.ac>\n");
    if( gDevMask & DEV_DRUM )
    {
        fprintf(outP, "#include <DRUM/drmount.ac>\n#include <DRUM/drformat.ac>\n");
    }
    if( gDevMask & DEV_MICROTAPE )
    {
        fprintf(outP, "#include <MICROTAPE/mtmount.ac>\n#include <MICROTAPE/mtformat.ac>\n");
    }
    // The disk's layer is in devio.am1 (C1_FSDISK) and calls fsRdDir and
    // fsFormatVol, which only the other devices' layers bring in.
    if( gDevMask & DEV_DISK )
    {
        fprintf(outP, "#include <FILESYSTEM/fsformat.ac>\n");
    }
    // The library is bank-safe and called by farjda, so it may be in any
    // bank; it ends with its constants.
    fprintf(outP, "    constants\n");
}

// Write, for devio.am1's __c1_fscall, which devices' mounts and formats
// the file system's library has (C1_FSDRUM, C1_FSMT), and whether it has
// the disk's layer (C1_FSDISK).
void
devFsDefines(FILE *outP)
{
    if( gDevMask & DEV_DRUM )
    {
        fprintf(outP, "#define C1_FSDRUM\n");
    }
    if( gDevMask & DEV_MICROTAPE )
    {
        fprintf(outP, "#define C1_FSMT\n");
    }
    if( gDevMask & DEV_DISK )
    {
        fprintf(outP, "#define C1_FSDISK\n");
    }
}

// Gives the preprocessor, through addArg, the names the packages' files are
// compiled with, which the library's files then see too.
// They are __C1_ALARM, for the alarm's waits, the __C1_CURS_ names, for the
// parts of the curses that only some calls need, and __C1_NO_CONSOLE, for a
// program with #pragma console(none).
void
devPackageDefines(void (*addArg)(const char *argP))
{
    if( gNoConsole )
    {
        addArg("-D__C1_NO_CONSOLE=1");
    }
    if( progOwnNamesAny(gAlarmNames) )
    {
        addArg("-D__C1_ALARM=1");
    }
    if( progOwnNamesAny(gCursTimeoutNames) )
    {
        addArg("-D__C1_CURS_TIMEOUT=1");
    }
    if( progOwnNamesAny(gCursNlNames) )
    {
        addArg("-D__C1_CURS_NL=1");
    }
    if( progOwnNamesAny(gCursCursorNames) )
    {
        addArg("-D__C1_CURS_CURSOR=1");
    }
    if( progOwnNamesAny(gCursMouseNames) )
    {
        addArg("-D__C1_CURS_MOUSE=1");
    }
}

// Give the preprocessor, through addArg, the names the library's files
// are compiled with, for the drivers, the volumes and the stream layer.
void
devLibraryDefines(void (*addArg)(const char *argP))
{
static char fsText[48];
static char fsFilesText[48];
static char ufsText[48];
static char tmpText[TMPDIR_MAX + 32];
int i;

    if( progNamesAny(gStreamNames) )
    {
        addArg("-D__C1_STREAMS=1");
    }
    if( progNamesAny(gUngetcNames) )
    {
        addArg("-D__C1_UNGETC=1");
    }
    if( progNamesAny(gSetvbufNames) )
    {
        addArg("-D__C1_SETVBUF=1");
    }
    if( progNamesAny(gFreopenNames) )
    {
        addArg("-D__C1_FREOPEN=1");
    }
    if( progNamesAny(gTmpfileNames) )
    {
        addArg("-D__C1_TMPFILE=1");
    }
    if( progNamesAny(gBoundNames) )
    {
        addArg("-D__C1_PF_BOUND=1");
    }
    if( progNamesAny(gSignalNames) )
    {
        addArg("-D__C1_SIGNAL=1");
    }
    // A program with no console has no console settings, even where a package
    // names a call that changes them.
    if( !gNoConsole && progNamesAny(gTermiosNames) )
    {
        addArg("-D__C1_TERMIOS=1");
    }
    if( !gNoConsole && progOwnNamesAny(gTermiosAllNames) )
    {
        addArg("-D__C1_TERMIOS_ALL=1");
    }
    if( progNamesAny(gScanfConNames) )
    {
        addArg("-D__C1_SCANF_CON=1");
    }
    if( progNamesAny(gScanfFileNames) )
    {
        addArg("-D__C1_SCANF_FILE=1");
    }
    if( pfFormatsC99() )
    {
        addArg("-D__C1_PF_C99=1");
    }
    if( pfFormatsPrec() )
    {
        addArg("-D__C1_PF_PREC=1");
    }
    if( pfFormatsFlags() )
    {
        addArg("-D__C1_PF_FLAGS=1");
    }
    if( gTmpDir[0] )
    {
        // The path's chars were checked, so none needs escaping in a string.
        snprintf(tmpText, sizeof(tmpText), "-D__C1_TMPDIR=\"%s\"", gTmpDir);
        addArg(tmpText);
    }
    if( progUsesLong() )
    {
        addArg("-D__C1_LONG=1");
    }
    if( progUsesFloat() )
    {
        addArg("-D__C1_FLOAT=1");
    }
    if( !gDevAny )
    {
        // The console's names, which a program with no console lacks.
        if( gNoConsole )
        {
            return;
        }
        addArg("-D__C1_DEV_TTY=1");
        if( (gGenConsole == CONS_AUTO) || (gGenConsole == CONS_DCS) )
        {
            addArg("-D__C1_DEV_DCS0=1");
        }
        return;
    }
    addArg("-D__C1_DEVICES=1");
    for( i = 0; gDevNames[i].nameP; i++ )
    {
        if( (gDevMask & gDevNames[i].bit) && gDevNames[i].defineP )
        {
            addArg(gDevNames[i].defineP);
        }
    }
    if( gDevMask & DEV_FS )
    {
        snprintf(fsText, sizeof(fsText), "-D__C1_DEV_FS=%d", gFsVolumes?gFsVolumes:FS_DEFAULT);
        addArg(fsText);
        // The volume files' block buffers, one a file open at once.
        snprintf(fsFilesText, sizeof(fsFilesText), "-D__C1_FS_FILES=%d", gFsFiles?gFsFiles:FS_FILES_MAX);
        addArg(fsFilesText);
    }
    if( gDevMask & DEV_LPT )
    {
        // The printer's type, the Type 62 unless lpt(64) is named.
        addArg( (gLptType == 64)?"-D__C1_DEV_LPT=64":"-D__C1_DEV_LPT=62" );
    }
    if( gDevMask & DEV_UFS )
    {
        // The host files' buffers, one a file open at once.
        snprintf(ufsText, sizeof(ufsText), "-D__C1_UFS_FILES=%d", gUfsFiles?gUfsFiles:UFS_MAX);
        addArg(ufsText);
        if( gUfsBuffered )
        {
            addArg("-D__C1_UFS_WBUF=1");
        }
        if( gUfsBinary )
        {
            addArg("-D__C1_UFS_BINARY=1");
        }
    }
}
