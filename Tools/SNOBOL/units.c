// units.c - input and output.
// This is the start line, the units and their files, what has input or output, and the system's messages.
//
// A unit is a number that stands for a file.
// Its file is named on the start line or by the program, and is opened when it is first needed.
// A name, an item of an array or a field of an object can have a unit for input and one for output.
// A name then has the flag FLAGGED, and the others are only counted, in machine.placed.
// A trace of a value uses the same flag and count.
#include <stdio.h>
#include <string.h>
#include "snobol.h"

#ifdef __c1__
#include <pdp1/console.h>
#pragma args
#endif

#define CHUNK 256               // the characters of a line that are read at a time
#define CHUNK_WORDS ((CHUNK / 2) + 1)   // with the 0 after them
#define READER 5                // the units, by version 3.11's numbers
#define PRINTER 6
#define PUNCH 7
#define LAST_UNIT 99
#define PROGRAM 100             // the program's file, until its END, and from the next number on what it includes

#ifdef __c1__
#define PATH 92                 // the longest name of a file and its 0, for a host file with ufs: before it
#else
#define PATH 1024
#endif

// What an assignment to a name with output does, but for writing a line.
#define APPENDS 'A'
#define PROMPTS 'T'
#define WRONG_FORM (-1)

enum state
{
    READY,                      // closed, and opened by the next read or write
    READING, WRITING,
    BOTH,                       // open for both, as a typewriter or a line is
    CLOSED,                     // by ENDFILE, and not opened by a read or write
    CONSOLE
};

struct unit
{
    int number;                 // 0 when the entry is free
    int state;
    int append;                 // 1 when writing is to start at the end of the file
    int over;                   // 1 once a read came to the end
    int fixed;                  // 1 when the device cannot go back
    int typewriter;             // 1 when characters are exchanged
    long start;                 // where REWIND goes back to
    FILE *fileP;
    word *nameP;                // its file's name, in machine.fileName
};

struct association
{
    unsigned char reader;       // the unit for input, or 0
    unsigned char writer;       // the unit for output, or 0
    unsigned char prompts;      // 1 when no new line follows what is written
    int longest;                // the characters a line is cut to
};

static struct unit units[UNITS];
static struct association associated[ASSOCIATIONS];     // of each place in machine.association
static struct unit console;     // where messages go
static struct unit *messageP = &console;
static int reading = PROGRAM;   // the unit whose lines are being compiled

#ifndef __c1__
int typewriterConsole;
#endif

// Exchanges the characters that SNOBOL4 needs and the typewriter lacks with two that it has.
// Notes:
// - The arrow, which c1 reads as a backslash, is a colon.
// - The implies sign, which c1 reads as a number sign, is a dollar sign.
// - The exchange is the same both ways.
static int
exchange(int character)
{
    switch( character )
    {
    case ':':
        return( '\\' );
    case '\\':
        return( ':' );
    case '$':
        return( '#' );
    case '#':
        return( '$' );
    default:
        return( character );
    }
}

// Returns 1 when the console is the typewriter.
static int
consoleTypes(void)
{
#ifdef __c1__
    return( console_which() == CONSOLE_TTY );
#else
    return( typewriterConsole );
#endif
}

// Makes the console ready for messages.
// It must be called before anything else here.
void
startConsole(void)
{
    console.state = CONSOLE;
    console.typewriter = consoleTypes();
}

// Returns a unit's entry, or NULL when it has none.
static struct unit *
findUnit(int number)
{
struct unit *unitP;

    for( unitP = units; unitP < &units[UNITS]; unitP++ )
    {
        if( unitP->number == number )
        {
            return( unitP );
        }
    }
    return( NULL );
}

// Closes a unit's file when it is open.
// Returns 1, or 0 when what was written could not all be kept.
static int
closeFile(struct unit *unitP)
{
FILE *fileP;

    fileP = unitP->fileP;
    unitP->fileP = NULL;
    return( (fileP == NULL) || (fclose(fileP) == 0) );
}

// Gives a unit the name of a file, or the console for the null string.
// Returns 1, or 0 when the file it had could not be closed.
static int
nameUnit(struct unit *unitP, word name)
{
static struct text text;
static struct text consoleName;
int closed;

    closed = closeFile(unitP);
    consoleName.charsP = consoleName.digits;
    consoleName.length = packText(consoleName.digits, "console");
    textOf(name, &text);
    unitP->state = READY;
    unitP->typewriter = 0;
    if( (text.length == 0) || (compareText(&text, &consoleName) == 0) )
    {
        name = NULL_STRING;
        unitP->state = CONSOLE;
        unitP->typewriter = consoleTypes();
    }
    *unitP->nameP = name;
    unitP->over = 0;
    unitP->fixed = 0;
    unitP->start = 0;
    return( closed );
}

// Makes an entry for a unit, with the console for its file.
// Returns it, or NULL when there are too many units.
static struct unit *
newUnit(int number)
{
struct unit *unitP;

    unitP = findUnit(0);
    if( unitP != NULL )
    {
        unitP->number = number;
        nameUnit(unitP, NULL_STRING);
    }
    return( unitP );
}

// Returns 1 when a file's name is a device's, alone or with a colon and more after it, or 0.
static int
isDevice(const char *pathP, const char *deviceP)
{
int length;

    length = (int)strlen(deviceP);
    return( (strncmp(pathP, deviceP, (size_t)length) == 0)
            && ((pathP[length] == 0) || (pathP[length] == ':')) );
}

#ifdef __c1__
#define openPath fopen
#else
// Opens a file as c1 does, where Linux has the device.
// The punch is a file named ptp.
// Returns NULL for the other devices.
static FILE *
openPath(const char *pathP, const char *modeP)
{
static const char *const devices[] = {"ptr", "tty", "lpt", "dcs", "drum", "microtape", "disk"};
int at;

    for( at = 0; at < (int)(sizeof(devices) / sizeof(devices[0])); at++ )
    {
        if( isDevice(pathP, devices[at]) )
        {
            return( NULL );
        }
    }
    if( isDevice(pathP, "ufs") && (pathP[3] == ':') )
    {
        pathP += 4;
    }
    return( fopen(pathP, modeP) );
}
#endif

// Opens a unit's file for READING or WRITING.
// Returns 1, or 0 when it cannot be opened.
// It does not allocate.
static int
openUnit(struct unit *unitP, int direction)
{
static char path[PATH];
static struct text text;
const char *modeP;
int at;

    textOf(*unitP->nameP, &text);
    if( text.length >= PATH )
    {
        return( 0 );
    }
    for( at = 0; at < text.length; at++ )
    {
        path[at] = (char)(((at & 1) != 0)? (text.charsP[at >> 1] & 0377): ((text.charsP[at >> 1] >> 9) & 0377));
    }
    path[at] = 0;
    modeP = (direction == READING)? "r": (unitP->append? "a": "w");
    unitP->typewriter = isDevice(path, "tty");
    if( unitP->typewriter || isDevice(path, "dcs") )
    {
        direction = BOTH;
        modeP = "r+";
    }
    unitP->fileP = openPath(path, modeP);
    if( unitP->fileP == NULL )
    {
        return( 0 );
    }
    unitP->state = direction;
    unitP->over = 0;
    unitP->fixed = (ftell(unitP->fileP) < 0);
    if( (direction == READING) && (unitP->start != 0) )
    {
        fseek(unitP->fileP, unitP->start, SEEK_SET);
    }
    return( 1 );
}

// Makes a unit ready for READING or WRITING.
// Returns its stream, or NULL when it cannot be opened or is open the other way.
// It does not allocate.
static FILE *
streamOf(struct unit *unitP, int direction)
{
    if( unitP->state == CONSOLE )
    {
        return( (direction == READING)? stdin: stdout );
    }
    if( (unitP->state == READY) && !openUnit(unitP, direction) )
    {
        return( NULL );
    }
    return( ((unitP->state == direction) || (unitP->state == BOTH))? unitP->fileP: NULL );
}

// Returns a C string as a value.
// It allocates.
static word
newText(const char *textP)
{
word block;
int length;

    length = (int)strlen(textP);
    if( length == 0 )
    {
        return( NULL_STRING );
    }
    block = allocate(STRING | (word)length);
    packText(BLOCK(block) + STRING_TEXT, textP);
    return( block );
}

// Returns where in machine.association a place is, or -1.
static int
associationOf(word block, word offset)
{
const word *placeP;
int at;

    placeP = machine.association;
    for( at = 0; at < machine.associations; at++ )
    {
        if( (placeP[0] == block) && (placeP[1] == offset) )
        {
            return( at );
        }
        placeP += 2;
    }
    return( -1 );
}

// Makes an assignment to a place in a block look for what is connected to it.
void
connectPlace(word block)
{
word *blockP;

    blockP = BLOCK(block);
    if( *blockP < STRING )
    {
        *blockP |= FLAGGED;
    }
    else
    {
        machine.placed++;
    }
}

// Undoes connectPlace for a place that has just lost its input and output or its trace.
// A name keeps its flag while it has the other.
void
freePlace(word block, word offset)
{
word *blockP;

    blockP = BLOCK(block);
    if( *blockP >= STRING )
    {
        machine.placed--;
    }
    else if( (associationOf(block, offset) < 0) && (findTrace(TRACE_VALUE, block, offset) == 0) )
    {
        *blockP &= ~FLAGGED;
    }
}

// Returns the association of a place, a new one when it has none.
static struct association *
associate(word block, word offset)
{
struct association *associationP;
int at;

    at = associationOf(block, offset);
    if( at >= 0 )
    {
        return( &associated[at] );
    }
    at = machine.associations;
    if( at == ASSOCIATIONS )
    {
        stopRun(TOO_LARGE);
    }
    machine.associations++;
    machine.association[at * 2] = block;
    machine.association[(at * 2) + 1] = offset;
    connectPlace(block);
    associationP = &associated[at];
    associationP->reader = 0;
    associationP->writer = 0;
    return( associationP );
}

// Takes one word of the start line, which is the program's file, a unit and its file as in 5=FILE, or -s.
// Returns 1, or 0 when it is none of these, or a second program.
// It allocates.
static int
takeWord(char *wordP)
{
struct unit *unitP;
const char *restP;
word name;
int number;

    if( console.typewriter )
    {
        for( restP = wordP; *restP != 0; restP++ )
        {
            wordP[restP - wordP] = (char)exchange(*restP);
        }
    }
    if( strcmp(wordP, "-s") == 0 )
    {
        machine.statistics = 1;
        return( 1 );
    }
    number = 0;
    for( restP = wordP; (*restP >= '0') && (*restP <= '9'); restP++ )
    {
        if( number <= LAST_UNIT )
        {
            number = (number * 10) + (*restP - '0');
        }
    }
    if( (restP != wordP) && (*restP == '=') )
    {
        restP++;
        if( (number == 0) || (number > LAST_UNIT) || (*restP == 0) )
        {
            return( 0 );
        }
    }
    else
    {
        restP = wordP;
        number = PROGRAM;
        if( findUnit(PROGRAM)->state != CONSOLE )
        {
            return( 0 );
        }
    }
    name = newText(restP);
    unitP = findUnit(number);
    if( unitP == NULL )
    {
        unitP = newUnit(number);
        if( unitP == NULL )
        {
            return( 0 );
        }
    }
    return( nameUnit(unitP, name) );
}

// Opens a file that is to be read, when there is one.
// Returns 1, or 0 when it cannot be opened, which it tells.
static int
openNamed(struct unit *unitP)
{
static struct text text;

    if( (unitP == NULL) || (streamOf(unitP, READING) != NULL) )
    {
        return( 1 );
    }
    tell("NO FILE ");
    textOf(*unitP->nameP, &text);
    tellText(&text);
    tellLine();
    return( 0 );
}

// Takes the words of the start line, and opens the program's file.
// Returns 1, or 0 when something is wrong, which it tells.
// It allocates.
int
startUnits(int count, char **wordPP)
{
int at;

    for( at = 0; at < UNITS; at++ )
    {
        units[at].nameP = &machine.fileName[at];
    }
    newUnit(PROGRAM);
    newUnit(PRINTER);
    nameUnit(newUnit(PUNCH), newText("ptp"));
    // OUTPUT is the frequent one, so it is the first to be found.
    associate(knownName("OUTPUT"), SMALL(NAME_VALUE))->writer = PRINTER;
    associate(knownName("PUNCH"), SMALL(NAME_VALUE))->writer = PUNCH;
    associate(knownName("INPUT"), SMALL(NAME_VALUE))->reader = READER;
    associated[2].longest = LARGEST_SMALL;
    for( ; count > 0; count-- )
    {
        if( !takeWord(*wordPP) )
        {
            tell("BAD START LINE, ");
            tell(*wordPP);
            tellLine();
            return( 0 );
        }
        wordPP++;
    }
    return( openNamed(findUnit(PROGRAM)) && openNamed(findUnit(READER)) );
}

// Reads as fgets does into a chunk, with the characters packed as in a string.
// The last line of a file gets the new line it may lack.
// Returns 0 at the end of the file.
static int
getChunk(FILE *fileP, word *chunkP)
{
#ifdef __c1__
char *lineP;

    // c1 packs its characters in the same way.
    lineP = (char *)chunkP;
#else
static char lineP[CHUNK_WORDS * 2];
int at;
#endif

    if( fgets(lineP, CHUNK + 1, fileP) == NULL )
    {
        return( 0 );
    }
    if( feof(fileP) )
    {
        lineP[strlen(lineP)] = '\n';
    }
#ifndef __c1__
    for( at = 0; at < CHUNK_WORDS; at++ )
    {
        chunkP[at] = ((word)(unsigned char)lineP[at * 2] << 9) | (word)(unsigned char)lineP[(at * 2) + 1];
    }
#endif
    return( 1 );
}

// Reads characters up to the end of a line, or as many as a chunk holds.
// Returns how many, or -1 at the end of the file.
// A CR that ends the line is dropped.
static int
readChunk(FILE *fileP, int typewriter, word *chunkP, int *endedP)
{
const word *wordP;
const word *endP;
word pair;
int next;
int length;
int at;

    *endedP = 1;
    if( !getChunk(fileP, chunkP) )
    {
        return( -1 );
    }
    // What is after the new line is left from other lines, so the first one counts.
    wordP = chunkP;
    endP = chunkP + (CHUNK / 2);
    length = CHUNK;
    while( wordP != endP )
    {
        pair = *wordP;
        if( (pair & LOW) == '\n' )
        {
            length = ((int)(wordP - chunkP) << 1) + ((pair & HIGH) != ((word)'\n' << 9));
            break;
        }
        if( (pair & HIGH) == ((word)'\n' << 9) )
        {
            length = (int)(wordP - chunkP) << 1;
            break;
        }
        wordP++;
    }
    if( length == 0 )
    {
        return( 0 );
    }

    pair = chunkP[(length - 1) >> 1];
    pair = ((length & 1) != 0)? (pair >> 9): (pair & LOW);
    if( length == CHUNK )
    {
        // The end of the line may come next.
        next = 0;
        if( pair == '\r' )
        {
            next = getc(fileP);
            if( (next != '\n') && (next != EOF) )
            {
                ungetc(next, fileP);
            }
        }
        *endedP = (next == '\n') || (next == EOF);
    }
    if( *endedP && (pair == '\r') )
    {
        length--;
    }
    if( typewriter )
    {
        for( at = 0; at < length; at++ )
        {
            pair = chunkP[at >> 1];
            chunkP[at >> 1] = ((at & 1) != 0)? ((pair & HIGH) | (word)exchange((int)(pair & LOW)))
                              : ((pair & LOW) | ((word)exchange((int)(pair >> 9)) << 9));
        }
    }
    return( length );
}

// Reads the next line of a unit, and cuts it to a length.
// Returns it, FAILURE at the end, or an error.
// It allocates.
static word
readUnit(struct unit *unitP, int longest)
{
static word chunk[CHUNK_WORDS];
FILE *fileP;
word line;
int length;
int kept;
int ended;
int some;

    if( unitP->over )
    {
        return( FAILURE );
    }
    fileP = streamOf(unitP, READING);
    if( fileP == NULL )
    {
        return( ERROR(READING_ERROR) );
    }
    // The line so far is kept on the stack.
    *machine.topP++ = NULL_STRING;
    line = NULL_STRING;
    kept = 0;
    some = 0;
    do
    {
        length = readChunk(fileP, unitP->typewriter, chunk, &ended);
        if( (length < 0) || ((unitP->state == CONSOLE) && !some && ended && (length == 2)
                             && (chunk[0] == (((word)'/' << 9) | '*'))) )
        {
            if( !some )
            {
                unitP->over = 1;
                line = FAILURE;
            }
            break;
        }
        some = 1;
        if( length > (longest - kept) )
        {
            length = longest - kept;
        }
        kept += length;
        if( (length > 0) && IS_VALUE(line) )
        {
            line = allocate(STRING | (word)length);
            copyText(BLOCK(line) + STRING_TEXT, 0, chunk, 0, length);
            *machine.topP++ = line;
            line = joinText(machine.topP - 2);
            machine.topP--;
            machine.topP[-1] = IS_VALUE(line)? line: NULL_STRING;
        }
    } while( !ended );
    machine.topP--;
    if( unitP->state != CONSOLE )
    {
        if( ferror(fileP) )
        {
            line = ERROR(READING_ERROR);
        }
        if( unitP->over && (unitP->state == READING) )
        {
            // c1 has few files, so one that is done with is not kept.
            closeFile(unitP);
        }
    }
    return( line );
}

// Reads the next line of the program, from the file that included this one when this one is at its end.
// Returns it, FAILURE at the end, or an error.
// It allocates.
word
readLine(void)
{
struct unit *unitP;
word line;

    for( ;; )
    {
        unitP = findUnit(reading);
        line = readUnit(unitP, LARGEST_SMALL);
        if( (line != FAILURE) || (reading == PROGRAM) )
        {
            return( line );
        }
        closeFile(unitP);
        unitP->number = 0;
        reading--;
    }
}

// Makes a file the one that readLine reads, until its end, unless it was included before.
// Returns 0, or the number of an error.
// It allocates.
int
includeFile(const word *nameP)
{
static struct text text;
static struct text other;
struct unit *unitP;
word *blockP;
word block;

    textOf(*nameP, &text);
    for( block = machine.root[INCLUDED]; block != 0; block = blockP[INCLUDED_NEXT] )
    {
        blockP = BLOCK(block);
        textOf(blockP[INCLUDED_NAME], &other);
        if( compareText(&text, &other) == 0 )
        {
            return( 0 );
        }
    }
    block = allocate(OTHER | INCLUDED_LENGTH);
    blockP = BLOCK(block);
    blockP[OTHER_TYPE] = INCLUDED_FILE;
    blockP[INCLUDED_NAME] = *nameP;
    blockP[INCLUDED_NEXT] = machine.root[INCLUDED];
    machine.root[INCLUDED] = block;

    // c1 has few files, so the one that includes this is closed when it can be opened again where it was.
    unitP = findUnit(reading);
    if( (unitP->state == READING) && !unitP->fixed )
    {
        unitP->start = ftell(unitP->fileP);
        closeFile(unitP);
        unitP->state = READY;
    }
    unitP = newUnit(reading + 1);
    if( unitP == NULL )
    {
        return( TOO_LARGE );
    }
    reading++;
    nameUnit(unitP, *nameP);
    return( (streamOf(unitP, READING) != NULL)? 0: NO_INCLUDE );
}

// Makes the lines after the program's END the data of INPUT, unless the start line gave it a file.
// They are those of the file that has the END.
// INPUT is the console when there are none.
void
endProgram(void)
{
struct unit *unitP;
struct unit *outerP;
long start;
int character;

    unitP = findUnit(reading);
    while( reading != PROGRAM )
    {
        // The files that include this one are done with.
        reading--;
        outerP = findUnit(reading);
        closeFile(outerP);
        outerP->number = 0;
    }
    if( findUnit(READER) != NULL )
    {
        closeFile(unitP);
        unitP->number = 0;
        return;
    }
    unitP->number = READER;
    if( unitP->state != CONSOLE )
    {
        start = ftell(unitP->fileP);
        character = getc(unitP->fileP);
        if( character == EOF )
        {
            nameUnit(unitP, NULL_STRING);
            return;
        }
        ungetc(character, unitP->fileP);
        unitP->start = (start < 0)? 0: start;
    }
}

// Returns the value of a place that has input or output, which is a new line when it has input.
// Returns FAILURE at the end of the data, or an error.
// It allocates.
word
readPlace(word block, word offset)
{
const struct association *associationP;
word value;
int at;

    at = associationOf(block, offset);
    associationP = (at < 0)? NULL: &associated[at];
    if( (associationP == NULL) || (associationP->reader == 0) || (machine.keyword[KEY_INPUT] == 0) )
    {
        return( BLOCK(block)[PLAIN(offset)] );
    }
    machine.root[0] = block;
    machine.reads++;
    value = readUnit(findUnit(associationP->reader), associationP->longest);
    if( !IS_VALUE(value) )
    {
        return( value );
    }
    if( machine.keyword[KEY_TRIM] != 0 )
    {
        machine.root[1] = value;
        value = trimText(&machine.root[1]);
    }
    if( (value != NULL_STRING) && ((int)(*BLOCK(value) & LENGTH) > machine.maxLength) )
    {
        return( TOO_LONG );
    }
    store(machine.root[0], PLAIN(offset), value);
    return( value );
}

// Writes characters to a unit's stream.
static void
writeText(const struct text *textP, const struct unit *unitP, FILE *fileP)
{
const word *wordP;
int character;
int at;

#ifdef __c1__
    if( !unitP->typewriter )
    {
        fwrite((const char *)textP->charsP, 1, (size_t)textP->length, fileP);
        return;
    }
#endif
    wordP = textP->charsP;
    for( at = 0; at < textP->length; at++ )
    {
        character = (int)(((at & 1) != 0)? (*wordP++ & 0377): ((*wordP >> 9) & 0377));
        putc(unitP->typewriter? exchange(character): character, fileP);
    }
}

// Gives a place that has input, output or a trace a value, and writes it when the place has output.
// Returns NULL_STRING, WANT_TRACE, or an error when it cannot be written.
// It does not allocate.
word
writePlace(word block, word offset, word value)
{
static struct text text;
const struct association *associationP;
struct unit *unitP;
FILE *fileP;
int at;

    store(block, PLAIN(offset), value);
    at = associationOf(block, offset);
    associationP = (at < 0)? NULL: &associated[at];
    if( (associationP == NULL) || (associationP->writer == 0) || (machine.keyword[KEY_OUTPUT] == 0) )
    {
        return( traceValue(block, offset) );
    }
    unitP = findUnit(associationP->writer);
    fileP = streamOf(unitP, WRITING);
    if( fileP == NULL )
    {
        return( ERROR(READING_ERROR) );
    }
    if( textOf(value, &text) )
    {
        writeText(&text, unitP, fileP);
    }
#ifndef __c1__
    else if( listingNodes && IS_BLOCK(value) && ((*BLOCK(value) & KIND) == PATTERN) )
    {
        listPattern(value);
    }
#endif
    else
    {
        describe(value, &text);
        writeText(&text, unitP, fileP);
    }
    machine.writes++;
    if( !associationP->prompts )
    {
        putc('\n', fileP);
    }
#ifndef __c1__
    else
    {
        fflush(fileP);
    }
#endif
    return( ferror(fileP)? ERROR(READING_ERROR): traceValue(block, offset) );
}

// Returns a character of a text, or 0 past its end.
static int
characterOf(const struct text *textP, int at)
{
word pair;

    if( at >= textP->length )
    {
        return( 0 );
    }
    pair = textP->charsP[at >> 1];
    return( (int)(((at & 1) != 0)? (pair & 0377): (pair >> 9)) );
}

// Returns the place after the digits in a text.
static int
passDigits(const struct text *textP, int at)
{
    while( (characterOf(textP, at) >= '0') && (characterOf(textP, at) <= '9') )
    {
        at++;
    }
    return( at );
}

// Returns APPENDS, PROMPTS, or 0 for the third argument of OUTPUT.
// A number, and a format such as (80A1) or (1X,132A1), only set a width, which is not used.
// Returns WRONG_FORM for any other, since a format can also print text or skip a page.
static int
formOf(word value)
{
static struct text text;
long number;
int at;

    if( toLong(value, &number) )
    {
        return( (number < 0)? WRONG_FORM: 0 );
    }
    textOf(value, &text);
    at = characterOf(&text, 0);
    if( (text.length == 1) && ((at == APPENDS) || (at == PROMPTS)) )
    {
        return( at );
    }
    if( at != '(' )
    {
        return( WRONG_FORM );
    }
    at = 1;
    if( (characterOf(&text, 1) == '1') && (characterOf(&text, 2) == 'X') && (characterOf(&text, 3) == ',') )
    {
        at = 4;
    }
    at = passDigits(&text, at);
    if( characterOf(&text, at) != 'A' )
    {
        return( WRONG_FORM );
    }
    at = passDigits(&text, at + 1);
    return( ((characterOf(&text, at) == ')') && ((at + 1) == text.length))? 0: WRONG_FORM );
}

// Does INPUT or OUTPUT, whose four arguments are on the stack.
// Returns NULL_STRING, FAILURE when the unit has no file or it cannot be opened, or an error.
// It allocates.
static word
connect(word *argumentP, int direction)
{
static struct text text;
struct association *associationP;
struct unit *unitP;
word value;
long number;
long longest;
int form;

    longest = 0;
    form = 0;
    if( !toLong(argumentP[1], &number) || !textOf(argumentP[2], &text) || !textOf(argumentP[3], &text) )
    {
        return( ILLEGAL_TYPE );
    }
    if( (number < 0) || (number > LAST_UNIT) )
    {
        return( BAD_UNIT );
    }
    if( direction == READING )
    {
        if( !toLong(argumentP[2], &longest) )
        {
            return( ILLEGAL_TYPE );
        }
        if( longest < 0 )
        {
            return( NEGATIVE_NUMBER );
        }
        if( (longest == 0) || (longest > LARGEST_SMALL) )
        {
            longest = LARGEST_SMALL;
        }
    }
    else
    {
        form = formOf(argumentP[2]);
        if( form == WRONG_FORM )
        {
            return( BAD_ARGUMENT );
        }
    }
    if( number == 0 )
    {
        number = (direction == READING)? READER: PRINTER;
    }
    // The place takes the first two arguments' words.
    value = toPlace(argumentP);
    if( !IS_VALUE(value) )
    {
        return( value );
    }
    if( IS_INTEGER(argumentP[0]) )
    {
        // It is a keyword.
        return( NOT_A_NAME );
    }

    textOf(argumentP[3], &text);
    unitP = findUnit((int)number);
    if( text.length != 0 )
    {
        if( unitP == NULL )
        {
            unitP = newUnit((int)number);
        }
        if( (unitP != NULL) && !nameUnit(unitP, argumentP[3]) )
        {
            return( ERROR(READING_ERROR) );
        }
    }
    if( unitP == NULL )
    {
        return( FAILURE );
    }
    if( unitP->state == CLOSED )
    {
        unitP->state = READY;
    }
    if( unitP->state == READY )
    {
        unitP->append = (form == APPENDS);
        if( !openUnit(unitP, direction) )
        {
            return( FAILURE );
        }
    }
    associationP = associate(argumentP[0], argumentP[1]);
    if( direction == READING )
    {
        associationP->reader = (unsigned char)number;
        associationP->longest = (int)longest;
    }
    else
    {
        associationP->writer = (unsigned char)number;
        associationP->prompts = (form == PROMPTS);
    }
    return( NULL_STRING );
}

// Does DETACH, which takes away the input and the output of what its argument names.
// Returns NULL_STRING or an error.
// It allocates.
static word
detach(word *argumentP)
{
word value;
int at;
int last;

    value = toPlace(argumentP);
    if( !IS_VALUE(value) || IS_INTEGER(argumentP[0]) )
    {
        return( IS_VALUE(value)? NOT_A_NAME: value );
    }
    at = associationOf(argumentP[0], argumentP[1]);
    if( at < 0 )
    {
        return( NULL_STRING );
    }
    // The last association takes its place.
    machine.associations--;
    last = machine.associations;
    associated[at] = associated[last];
    machine.association[at * 2] = machine.association[last * 2];
    machine.association[(at * 2) + 1] = machine.association[(last * 2) + 1];
    freePlace(argumentP[0], argumentP[1]);
    return( NULL_STRING );
}

// Does ENDFILE or REWIND, which both close a unit's file.
// Returns NULL_STRING or an error.
// Notes:
// - After REWIND the next read or write opens it again and starts at the beginning.
// - Neither does anything to the console, nor REWIND to another device that cannot go back.
static word
endUnit(word value, int state)
{
struct unit *unitP;
long number;

    if( !toLong(value, &number) )
    {
        return( ILLEGAL_TYPE );
    }
    if( (number <= 0) || (number > LAST_UNIT) )
    {
        return( BAD_UNIT );
    }
    unitP = findUnit((int)number);
    if( (unitP == NULL) || (unitP->state == CONSOLE) || (unitP->fixed && (state == READY)) )
    {
        return( NULL_STRING );
    }
    unitP->state = state;
    unitP->append = 0;
    unitP->over = (state == CLOSED);
    return( closeFile(unitP)? NULL_STRING: ERROR(READING_ERROR) );
}

// Calls a function that is about units, with its arguments on the stack.
// Returns NULL_STRING, FAILURE or an error.
// It allocates.
word
callUnits(int operation, word *argumentP)
{
    switch( operation )
    {
    case OP_INPUT:
        return( connect(argumentP, READING) );
    case OP_OUTPUT:
        return( connect(argumentP, WRITING) );
    case OP_DETACH:
        return( detach(argumentP) );
    default:
        return( endUnit(argumentP[0], (operation == OP_ENDFILE)? CLOSED: READY) );
    }
}

// Sends what tell and the others write to unit 6, for a listing, or back to the console.
void
tellListing(int listing)
{
    messageP = listing? findUnit(PRINTER): &console;
}

// Writes a part of a message.
void
tell(const char *textP)
{
FILE *fileP;

    fileP = streamOf(messageP, WRITING);
    if( fileP == NULL )
    {
        return;
    }
    if( !messageP->typewriter )
    {
        fputs(textP, fileP);
        return;
    }
    while( *textP != 0 )
    {
        putc(exchange(*textP), fileP);
        textP++;
    }
}

// Writes characters in a message.
void
tellText(const struct text *textP)
{
FILE *fileP;

    fileP = streamOf(messageP, WRITING);
    if( fileP != NULL )
    {
        writeText(textP, messageP, fileP);
    }
}

// Writes a number in a message.
// It must be no larger than LARGEST_SMALL.
void
tellNumber(int number)
{
static struct text text;

    textOf(SMALL(number), &text);
    tellText(&text);
}

// Ends a line of a message.
void
tellLine(void)
{
    tell("\n");
}
