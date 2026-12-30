// a_file.c - files other than the console and records of unedited words.
//
// A file is opened by the first READ or WRITE of it and closed when its
// block is exited or by "close", "rewind" or "open".
// A text file is open in one form at a time except for one on a typewriter or a DCS2 line.

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "algol.h"

// The most characters in a file's options, MAX_OPTIONS in devices.h.
#define MAX_MODE 40

a_file *a_filesP;

// Enters a file of a block and sets it as it was declared.
void
a_enterFile(a_file *fileP, const char *nameP, const char *optionsP, int direction, int record, int *bufferP)
{
    fileP->a_nameP = nameP;
    fileP->a_optionsP = optionsP;
    fileP->a_direction = direction;
    fileP->a_mode = 0;
    fileP->a_record = record;
    fileP->a_bufferP = bufferP;
    fileP->a_at = 0;
    fileP->a_channel = -1;
    fileP->a_streamP = 0;
    fileP->a_outerP = a_filesP;
    a_filesP = fileP;
}

// Prints a fault about a file and ends the program.
static void
fileFault(const char *textP, const a_file *fileP, int line)
{
    fputs("fault: ", stdout);
    fputs(textP, stdout);
    fputs(fileP->a_nameP?fileP->a_nameP:"a file with no name", stdout);
    a_endFault(line);
}

// Closes a file if it is open.
// Returns 0 if the last of what was written could not be.
static int
closeFile(a_file *fileP)
{
int wasWritten;

    if( !fileP->a_mode || (fileP == &a_console) )
    {
        return( 1 );
    }
    wasWritten = fileP->a_mode & A_OUT;
    fileP->a_mode = 0;
    fileP->a_at = 0;
    return( !fclose(fileP->a_streamP) || !wasWritten );
}

// Closes a file, it starts again at its beginning when it is next used.
void
a_close(a_file *fileP, int line)
{
    if( !closeFile(fileP) )
    {
        fileFault("cannot write ", fileP, line);
    }
}

// Closes every file entered after the one given.
void
a_leave(a_file *outerP, int line)
{
    while( a_filesP != outerP )
    {
        a_close(a_filesP, line);
        a_filesP = a_filesP->a_outerP;
    }
}

// Gives a file another name.
void
a_open(a_file *fileP, const char *nameP, int line)
{
    if( fileP == &a_console )
    {
        fputs("fault: the console is always open", stdout);
        a_endFault(line);
    }
    a_close(fileP, line);
    fileP->a_nameP = nameP;
}

// Opens a file with a C-style mode and with its options if hasOptions is set.
// Returns 1 if it is open.
static int
openStream(a_file *fileP, const char *letters, int hasOptions)
{
char mode[MAX_MODE + 8];

    strcpy(mode, letters);
    if( hasOptions && fileP->a_optionsP )
    {
        strcat(mode, fileP->a_optionsP);
    }
    fileP->a_streamP = fopen(fileP->a_nameP, mode);
    return( fileP->a_streamP != 0 );
}

// Returns true if a file is on the device.
static int
isOn(const a_file *fileP, const char *deviceP)
{
    return( !strncmp(fileP->a_nameP, deviceP, 3) && (!fileP->a_nameP[3] || (fileP->a_nameP[3] == ':')) );
}

// Opens a text file for reading or writing unless it already is.
// Returns NULL if it is ready, else a fault.
const char *
a_openText(a_file *fileP, int direction)
{
int isBoth;

    if( fileP->a_record )
    {
        return( "a file of records, " );
    }
    if( !(fileP->a_direction & direction) )
    {
        return( (direction == A_IN)?"only for writing, ":"only for reading, " );
    }
    if( fileP->a_mode & direction )
    {
        return( 0 );
    }
    if( !closeFile(fileP) )
    {
        return( "cannot write " );
    }
    if( !fileP->a_nameP )
    {
        return( "no name was given to " );
    }
    isBoth = (fileP->a_direction == (A_IN | A_OUT)) && (isOn(fileP, "dcs") || isOn(fileP, "tty"));
    if( !openStream(fileP, isBoth?"r+":((direction == A_IN)?"r":"w"), 1) )
    {
        return( "cannot open " );
    }
    fileP->a_mode = isBoth?(A_IN | A_OUT):direction;
    return( 0 );
}

// Opens a file of records for reading or writing, unless it already is.
// Returns NULL if it is ready, else a fault.
// Notes:
// - A new file is created when there is none and only by a WRITE.
//   The options are for that.
static const char *
openRecords(a_file *fileP, int direction)
{
int ways;
int isOpen;

    if( !fileP->a_record )
    {
        return( "not a file of records, " );
    }
    if( !(fileP->a_direction & direction) )
    {
        return( (direction == A_IN)?"only for writing, ":"only for reading, " );
    }
    if( fileP->a_mode & direction )
    {
        return( 0 );
    }
    if( !fileP->a_nameP )
    {
        return( "no name was given to " );
    }
    closeFile(fileP);
    if( (fileP->a_direction == A_IN) || isOn(fileP, "ptr") )
    {
        ways = A_IN;
        isOpen = openStream(fileP, "rb", 0);
    }
    else if( isOn(fileP, "ptp") )
    {
        ways = A_OUT;
        isOpen = openStream(fileP, "wb", 0);
    }
    else
    {
        ways = A_IN | A_OUT;
        isOpen = openStream(fileP, "rb+", 0)
            || ((errno == ENOENT) && (direction == A_OUT) && openStream(fileP, "wb+", 1));
    }
    fileP->a_mode = isOpen?ways:0;
    return( isOpen?0:"cannot open " );
}

// Moves one element of a READ out of the record.
// Returns 0 at the record's end.
static int
readWords(int *atP, int type)
{
const a_file *fileP;
int words;

    a_variable(atP, type, a_now.a_line);
    fileP = a_now.a_fileP;
#ifdef A_REALS
    words = a_wordsOf(type);
#else
    words = 1;
#endif
    while( words )
    {
        if( a_now.a_used == fileP->a_record )
        {
            return( a_fail(A_ENOUGH, 0) );
        }
        *atP++ = fileP->a_bufferP[a_now.a_used++];
        words--;
    }
    return( 1 );
}

// Moves one element of a WRITE into the record.
// Returns 0 at the record's end.
static int
writeWords(int *atP, int type)
{
const a_file *fileP;
int words;

    fileP = a_now.a_fileP;
#ifdef A_REALS
    words = a_wordsOf(type);
#else
    words = 1;
#endif
    while( words )
    {
        if( a_now.a_used == fileP->a_record )
        {
            return( a_fail(A_ENOUGH, 0) );
        }
        fileP->a_bufferP[a_now.a_used++] = *atP++;
        words--;
    }
    return( 1 );
}

// Moves a file to a record, unless it is already there.
// Returns 0 if the record location is invalid.
static int
findRecord(a_file *fileP, int number)
{
    if( number == A_NEXT )
    {
        return( 1 );
    }
    if( number < 0 )
    {
        return( a_fail(A_ATEND, "no such record in ") );
    }
    if( (number != fileP->a_at)
        && (lseek(fileno(fileP->a_streamP), (long)number * (fileP->a_record * (int)sizeof(int)), SEEK_SET) < 0) )
    {
        return( a_fail(A_ATEND, "no such record in ") );
    }
    fileP->a_at = number;
    return( 1 );
}

// Counts a record that has been moved so that a_at is the one after it.
// It stays -1 where the file location is not known.
static void
nextRecord(a_file *fileP)
{
    if( fileP->a_at >= 0 )
    {
        fileP->a_at++;
    }
}

// Begins a READ of a record and reads it in.
// Returns 1 for success, 0 for an error.
int
a_readRecord(a_file *fileP, int number, int line)
{
const char *whyP;
char *atP;
int left;
int moved;

    a_begin(fileP, 0, line);
    a_now.a_moveP = readWords;
    if( (whyP = openRecords(fileP, A_IN)) )
    {
        return( a_fail(A_ATERROR, whyP) );
    }
    if( !findRecord(fileP, number) )
    {
        return( 0 );
    }
    // A host file can give part of what is asked for.
    atP = (char *)fileP->a_bufferP;
    left = fileP->a_record * (int)sizeof(int);
    while( left )
    {
        moved = read(fileno(fileP->a_streamP), atP, left);
        if( moved <= 0 )
        {
            // Where the file is now is not known, so the next READ of a
            // numbered record looks for it.
            fileP->a_at = -1;
            return( a_fail(moved?A_ATERROR:A_ATEND, moved?"cannot read ":"no more data in ") );
        }
        atP += moved;
        left -= moved;
    }
    nextRecord(fileP);
    return( 1 );
}

// Begins a WRITE of a record.
// Returns 1 if the file is ready for writing, else 0.
int
a_writeRecord(a_file *fileP, int number, int line)
{
const char *whyP;

    a_begin(fileP, 1, line);
    a_now.a_moveP = writeWords;
    if( (whyP = openRecords(fileP, A_OUT)) )
    {
        return( a_fail(A_ATERROR, whyP) );
    }
    memset(fileP->a_bufferP, 0, fileP->a_record * sizeof(int));
    return( findRecord(fileP, number) );
}

// Moves an array's row to or from the record, no more words than number.
void
a_moveRow(int *atP, int words, int number)
{
int *bufferP;

    number = a_iabs(number);
    words = (number < words)?number:words;
    if( a_now.a_fileP->a_record < words )
    {
        words = a_now.a_fileP->a_record;
    }
    bufferP = a_now.a_fileP->a_bufferP;
    if( a_now.a_isWriting )
    {
        a_copy(bufferP, atP, words);
    }
    else
    {
        a_copy(atP, bufferP, words);
    }
}

// Ends a WRITE of a record and writes it out.
// Returns what a_end() does.
int
a_endRecord(int labels)
{
a_file *fileP;
int length;

    if( !a_now.a_reason || (a_now.a_reason == A_ENOUGH) )
    {
        fileP = a_now.a_fileP;
        length = fileP->a_record * (int)sizeof(int);
        a_now.a_reason = 0;
        errno = 0;
        nextRecord(fileP);
        if( write(fileno(fileP->a_streamP), fileP->a_bufferP, length) != length )
        {
            fileP->a_at = -1;
            if( (errno == ENOSPC) || (errno == EFBIG) )
            {
                a_fail(A_ATEND, "no room in ");
            }
            a_fail(A_ATERROR, "cannot write ");
        }
    }
    return( a_end(labels) );
}

// Returns the file with a channel number, or NULL.
a_file *
a_findChannel(int channel)
{
a_file *fileP;

    if( a_console.a_channel == channel )
    {
        return( &a_console );
    }
    for( fileP = a_filesP; fileP && (fileP->a_channel != channel); fileP = fileP->a_outerP )
    {
    }
    return( fileP );
}

// Gives a file a channel number, any other file with it loses it.
void
a_setChannel(int channel, a_file *fileP, int line)
{
a_file *otherP;

    if( channel < 0 )
    {
        fputs("fault: no channel ", stdout);
        a_putInteger(channel);
        a_endFault(line);
    }
    if( (otherP = a_findChannel(channel)) )
    {
        otherP->a_channel = -1;
    }
    fileP->a_channel = channel;
}
