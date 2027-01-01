// dump.c - DUMP, and what is written when a run ends, which is the dump that &DUMP asks for and the statistics.
//
// A dump goes where OUTPUT does, and the statistics go to the console as messages do.
// Nothing allocates while they are written.
#include <string.h>
#include "snobol.h"

// Writes a line for each name of a chain that has a value other than the null string.
// A name with input is not read.
static void
tellNames(word name)
{
const word *nameP;

    for( ; name != 0; name = nameP[NAME_NEXT] )
    {
        nameP = BLOCK(name);
        if( nameP[NAME_VALUE] != NULL_STRING )
        {
            tellValue(name, 0);
            tell(" = ");
            tellValue(nameP[NAME_VALUE], 1);
            tellLine();
        }
    }
}

// Does DUMP, whose argument is on the stack.
// Returns NULL_STRING, or an error when the argument is not an integer.
word
dumpNames(word value)
{
long wanted;
int bin;

    if( !toLong(value, &wanted) )
    {
        return( ILLEGAL_TYPE );
    }
    if( wanted != 0 )
    {
        tellListing(1);
        for( bin = 0; bin < BINS; bin++ )
        {
            tellNames(machine.bin[bin]);
        }
        tellListing(0);
    }
    return( NULL_STRING );
}

// Joins two chains of names, each in the order of its characters, into one.
// Returns its first name.
static word
mergeNames(word one, word other)
{
static struct text oneText;
static struct text otherText;
word first;
word lesser;
word *linkP;

    linkP = &first;
    while( (one != 0) && (other != 0) )
    {
        textOf(one, &oneText);
        textOf(other, &otherText);
        if( compareText(&oneText, &otherText) < 0 )
        {
            lesser = one;
            one = BLOCK(one)[NAME_NEXT];
        }
        else
        {
            lesser = other;
            other = BLOCK(other)[NAME_NEXT];
        }
        *linkP = lesser;
        linkP = BLOCK(lesser) + NAME_NEXT;
    }
    *linkP = (one != 0)? one: other;
    return( first );
}

// Puts all of the names in the first bin, in the order of their characters.
// Notes:
// - Only a run that has ended can do this, since no name can be found or collected afterward.
static void
orderNames(void)
{
word name;
word next;
word ordered;
int bin;
int half;

    for( bin = 0; bin < BINS; bin++ )
    {
        ordered = 0;
        for( name = machine.bin[bin]; name != 0; name = next )
        {
            next = BLOCK(name)[NAME_NEXT];
            BLOCK(name)[NAME_NEXT] = 0;
            ordered = mergeNames(name, ordered);
        }
        machine.bin[bin] = ordered;
    }
    for( half = BINS / 2; half > 0; half >>= 1 )
    {
        for( bin = 0; bin < half; bin++ )
        {
            machine.bin[bin] = mergeNames(machine.bin[bin], machine.bin[bin + half]);
        }
    }
}

// Writes the variables and the keywords a program can change, when &DUMP is not 0.
// The run has ended.
static void
dumpAtEnd(void)
{
const char *nameP;
int keyword;

    if( machine.keyword[KEY_DUMP] == 0 )
    {
        return;
    }
    orderNames();
    tellListing(1);
    tell("DUMP OF VARIABLES AT TERMINATION\n\nNATURAL VARIABLES\n\n");
    tellNames(machine.bin[0]);
    tell("\nUNPROTECTED KEYWORDS\n\n");
    nameP = keywordNames;
    for( keyword = 0; keyword < FIRST_PROTECTED; keyword++ )
    {
        tell("&");
        tell(nameP);
        tell(" = ");
        tellLong(machine.keyword[keyword]);
        tellLine();
        nameP += strlen(nameP) + 1;
    }
    tellListing(0);
}

// Writes one count of the statistics, and what it counts.
static void
tellCount(long number, const char *whatP)
{
    tellLong(number);
    tell(whatP);
}

// Writes what is to be told when a run has ended, in any way.
void
reportEnd(void)
{
long compiling;
long running;
long statements;
long hundredths;

    running = milliseconds();
    dumpAtEnd();
    if( !machine.statistics )
    {
        return;
    }
    if( machine.compiled < 0 )
    {
        // The run ended while the program was compiled.
        machine.compiled = running;
    }
    compiling = machine.compiled - machine.started;
    running -= machine.compiled;
    gatherCounts();
    statements = statementCount();
    hundredths = (statements == 0)? 0: (((running * 100) + (statements / 2)) / statements);
    tell("SNOBOL4 STATISTICS SUMMARY-\n");
    tellCount(compiling, " MS. COMPILATION TIME\n");
    tellCount(running, " MS. EXECUTION TIME\n");
    tellCount(statements, " STATEMENTS EXECUTED, ");
    tellCount(failureCount(), " FAILED\n");
    tellCount(machine.arithmeticBefore, " ARITHMETIC OPERATIONS PERFORMED\n");
    tellCount(machine.matchesBefore, " PATTERN MATCHES PERFORMED\n");
    tellCount((long)machine.youngCollections + machine.fullCollections, " REGENERATIONS OF DYNAMIC STORAGE\n");
    tellCount(machine.reads, " READS PERFORMED\n");
    tellCount(machine.writes, " WRITES PERFORMED\n");
    tellCount(hundredths / 100, ".");
    tellLong((hundredths / 10) % 10);
    tellCount(hundredths % 10, " MS. AVERAGE PER STATEMENT EXECUTED\n");
}
