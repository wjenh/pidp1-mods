// a_text.c - what every READ and WRITE uses, as does the console as a file.
//
// Each starts with a routine that gets the file ready, moves its list one
// element at a time by a_now.a_moveP, and ends with a routine that ends it.
// A list ends when an element cannot be moved and a_now.a_reason says why.

#include <stdio.h>
#include <string.h>

#ifdef A_PRINTER
#include <pdp1/devctl.h>
#endif

#include "algol.h"

// A character of the file.
// The console is read by getchar, a program with no other file does not bring in the routines for them.
#ifdef A_FILES
#define NEXT_CHARACTER() fgetc(a_now.a_streamP)
#define WRITE_CHARACTER(c) fputc(c, a_now.a_streamP)
#define WRITE_TEXT(textP) fputs(textP, a_now.a_streamP)
#else
#define NEXT_CHARACTER() getchar()
#define WRITE_CHARACTER(c) putchar(c)
#define WRITE_TEXT(textP) fputs(textP, stdout)
#endif

a_transfer a_now;
a_file a_console = { "console", 0, A_IN | A_OUT, A_IN | A_OUT, 0, 0, 0, -1, 0, 0 };

// Ends the list for a reason.
// Returns 0, for the element routine to return.
int
a_fail(int reason, const char *whyP)
{
    if( !a_now.a_reason )
    {
        a_now.a_reason = reason;
        a_now.a_whyP = whyP;
    }
    return( 0 );
}

// Begins a READ or WRITE before its file is ready.
void
a_begin(a_file *fileP, int isWriting, int line)
{
    a_now.a_fileP = fileP;
    a_now.a_isWriting = isWriting;
    a_now.a_line = line;
    a_now.a_reason = 0;
    a_now.a_used = 0;
    a_now.a_last = 0;
    a_now.a_held = 0;
    a_now.a_inText = 0;
}

// Begins a READ or WRITE of text.
// Returns 1 if the file is ready.
static int
startText(a_file *fileP, int isWriting, int line)
{
#ifdef A_FILES
const char *whyP;
#endif

    a_begin(fileP, isWriting, line);
#ifdef A_FILES
    if( (whyP = a_openText(fileP, isWriting?A_OUT:A_IN)) )
    {
        return( a_fail(A_ATERROR, whyP) );
    }
    a_now.a_streamP = fileP->a_streamP;
    if( fileP == &a_console )
    {
        a_now.a_streamP = isWriting?stdout:stdin;
    }
#endif
    return( 1 );
}

// Begins a READ of text.
// Returns 1 if the file is ready.
int
a_startRead(a_file *fileP, int line)
{
    return( startText(fileP, 0, line) );
}

// Begins a WRITE of text.
// Returns 1 if the file is ready.
int
a_startWrite(a_file *fileP, int spacing, int line)
{
    a_now.a_spacing = spacing;
    return( startText(fileP, 1, line) );
}

// Ends a READ or WRITE and also the program if it failed.
// Returns A_ATEND or A_ATERROR if it could not be done and labels, a bit for
// each, has a label for that, else 0.
int
a_end(int labels)
{
int reason;

    reason = a_now.a_reason;
    // A list that calls this one's procedure must not see it.
    a_now.a_reason = 0;
    if( !reason || (reason == A_ENOUGH) )
    {
        return( 0 );
    }
    if( labels & reason )
    {
        return( reason );
    }
    fputs("fault: ", stdout);
    fputs(a_now.a_whyP, stdout);
    fputs(a_now.a_fileP->a_nameP?a_now.a_fileP->a_nameP:"a file with no name", stdout);
    a_endFault(a_now.a_line);
    return( 0 );
}

// Reads the next character of the file.
// Returns EOF at its end which ends the READ if it is where a line would begin.
int
a_getCharacter(void)
{
int c;

    if( a_now.a_held )
    {
        c = a_now.a_held;
        a_now.a_held = 0;
        return( c );
    }
    c = NEXT_CHARACTER();
    if( (c == EOF) && !a_now.a_last )
    {
        a_fail(A_ATEND, "no more data in ");
    }
    a_now.a_last = c;
    return( c );
}

// Skips over what is left of the line or all of it if none of it was read.
void
a_skipLine(void)
{
    a_now.a_held = 0;
    while( (a_now.a_last != '\n') && (a_now.a_last != EOF) )
    {
        a_getCharacter();
    }
}

// Ends a READ of text, after its line.
// Returns what a_end() does.
int
a_endRead(int labels)
{
    if( a_now.a_reason == A_ENOUGH )
    {
        a_now.a_reason = 0;
    }
    // A file that could not be opened has nothing to skip.
    if( !a_now.a_reason || a_now.a_last )
    {
        a_skipLine();
    }
    return( a_end(labels) );
}

// Writes a character.
void
a_putCharacter(int c)
{
    WRITE_CHARACTER(c);
}

// Writes text.
void
a_putText(const char *textP)
{
    WRITE_TEXT(textP);
}

#ifdef A_PRINTER

// Ends a line on the printer.
static void
spacePrinter(int spacing)
{
int descriptor;

    descriptor = fileno(a_now.a_streamP);
    switch( spacing )
    {
    case A_ONELINE:
        WRITE_CHARACTER('\n');
        return;
    case A_NOLINE:
        WRITE_CHARACTER('\r');
        return;
    case A_PAGE:
        WRITE_CHARACTER('\f');
        return;
    case A_DOUBLE:
        // The two printers have two lines in different formats.
        spacing = (devctl(descriptor, DC_LPTTYPE, 0) == 62)?1:2;
        break;
    default:
        break;
    }
    if( (spacing < 0) || (spacing > 7) || (devctl(descriptor, DC_LPTSPACE, spacing) < 0) )
    {
        a_fail(A_ATERROR, "cannot space ");
    }
}
#endif

// Ends a WRITE of text with its line.
// Returns what a_end() does.
int
a_endWrite(int labels)
{
    if( a_now.a_reason )
    {
        return( a_end(labels) );
    }
#ifdef A_PRINTER
    if( a_now.a_fileP->a_nameP && !strncmp(a_now.a_fileP->a_nameP, "lpt", 3) )
    {
        spacePrinter(a_now.a_spacing);
    }
    else
#endif
    {
        if( a_now.a_spacing == A_DOUBLE )
        {
            WRITE_CHARACTER('\n');
        }
        if( a_now.a_spacing != A_NOLINE )
        {
            WRITE_CHARACTER('\n');
        }
    }
#ifdef A_FILES
    if( ferror(a_now.a_streamP) )
    {
        a_fail(A_ATERROR, "cannot write ");
    }
#endif
    return( a_end(labels) );
}

// Returns the value of an integer's text in *valueP.
// Returns 0 if the text is not one or is too large.
int
a_integerValue(const char *textP, int *valueP)
{
int value;
int digit;
int isNegative;

    isNegative = (*textP == '-');
    if( (*textP == '-') || (*textP == '+') )
    {
        textP++;
    }
    if( !*textP )
    {
        return( 0 );
    }
    value = 0;
    for( ; *textP; textP++ )
    {
        digit = *textP - '0';
        if( (digit < 0) || (digit > 9) || (value > ((A_MAXINT - digit) / 10)) )
        {
            return( 0 );
        }
        value = (value * 10) + digit;
    }
    *valueP = isNegative?-value:value;
    return( 1 );
}

// Returns an element's value as an integer.
int
a_getInteger(const int *atP, int type)
{
#ifdef A_REALS
    return( A_LOADINTEGER(atP, type, a_now.a_line) );
#else
    return( *atP );
#endif
}

// Gives an integer value to an element.
// Returns 1.
int
a_setInteger(int *atP, int type, int value)
{
#ifdef A_REALS
    a_storeInteger(atP, type, value, a_now.a_line);
#else
    *a_variable(atP, type, a_now.a_line) = value;
#endif
    return( 1 );
}
