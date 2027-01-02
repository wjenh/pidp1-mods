// console.c - whether the program uses the console.
// A signal that no handler deals with has a message only if the program already uses the
// console, since one call of putchar makes c1 link everything that the console needs.
// The C that the compiler writes calls none of c1's console functions by itself.
// The program's EXTERNAL names therefore show the use, and the C files on the command line
// are searched.

#include <ctype.h>
#include <string.h>

#include "bliss.h"
#include "console.h"

// What is known of the program so far.
typedef struct Use
{
    bool isUsed;
    bool isRefused;                 // the pragma console(none) is given, and c1 refuses any use
} Use;

// Returns true if a name of this length is one of c1's for the console, or a routine of the
// run-time library for terminal I/O.
static bool
isConsoleName(const char *nameP, size_t length)
{
static const char *const names[] =
{
    "putchar", "puts", "printf", "vprintf", "getchar", "gets", "scanf", "vscanf", "perror", "fiodec_puts",
    "stdin", "stdout", "stderr"
};
static const char *const starts[] = { "console_", "BlTty" };
size_t i;

    for( i = 0; i < (sizeof(starts) / sizeof(starts[0])); i++ )
    {
        if( (length >= strlen(starts[i])) && !memcmp(nameP, starts[i], strlen(starts[i])) )
        {
            return( true );
        }
    }
    for( i = 0; i < (sizeof(names) / sizeof(names[0])); i++ )
    {
        if( (strlen(names[i]) == length) && !memcmp(nameP, names[i], length) )
        {
            return( true );
        }
    }
    return( false );
}

// Returns the place after a comment or a quoted text that begins here, or this place if none does.
static const char *
skipQuoted(const char *atP)
{
const char *endP;
char quote;

    if( (atP[0] == '/') && (atP[1] == '/') )
    {
        return( atP + strcspn(atP, "\n") );
    }
    if( (atP[0] == '/') && (atP[1] == '*') )
    {
        endP = strstr(atP + 2, "*/");
        return( endP?(endP + 2):(atP + strlen(atP)) );
    }
    if( (*atP != '"') && (*atP != '\'') )
    {
        return( atP );
    }
    quote = *atP++;
    while( *atP && (*atP != quote) && (*atP != '\n') )
    {
        atP += ((atP[0] == '\\') && atP[1])?2:1;
    }
    return( *atP?(atP + 1):atP );
}

// Returns true if the text after a name that is "console" is "(none)".
static bool
isNoneNext(const char *atP)
{
static const char *const parts[] = { "(", "none", ")" };
size_t i;

    for( i = 0; i < (sizeof(parts) / sizeof(parts[0])); i++ )
    {
        atP += strspn(atP, " \t");
        if( strncmp(atP, parts[i], strlen(parts[i])) )
        {
            return( false );
        }
        atP += strlen(parts[i]);
    }
    return( true );
}

// Notes how a C text uses the console.
static void
searchText(const char *atP, Use *useP)
{
const char *endP;
size_t length;

    while( *atP )
    {
        if( (endP = skipQuoted(atP)) != atP )
        {
            atP = endP;
            continue;
        }
        if( !isalnum((unsigned char)*atP) && (*atP != '_') )
        {
            atP++;
            continue;
        }
        for( length = 1; isalnum((unsigned char)atP[length]) || (atP[length] == '_'); length++ )
        {
        }
        useP->isUsed = useP->isUsed || isConsoleName(atP, length);
        if( (length == strlen("console")) && !memcmp(atP, "console", length) )
        {
            useP->isRefused = useP->isRefused || isNoneNext(atP + length);
        }
        atP += length;
    }
}

// Notes how a module uses the console, once its C is written.
static void
searchModule(const Module *moduleP, Use *useP)
{
const Object *objectP;
const Pragma *pragmaP;

    for( objectP = moduleP->externalsP; objectP; objectP = objectP->nextExternalP )
    {
        if( objectP->isUsed && !objectP->isDefined && !objectP->definedP )
        {
            useP->isUsed = useP->isUsed || isConsoleName(objectP->cNameP, strlen(objectP->cNameP));
        }
    }
    for( pragmaP = moduleP->pragmasP; pragmaP; pragmaP = pragmaP->nextP )
    {
        searchText(pragmaP->textP, useP);
    }
}

// Returns true if the program uses the console, by its modules or by the C files among those
// of the command line.
// A file that cannot be read is left for c1 to report.
bool
usesConsole(Compiler *compP, const char *const *filesPP, int count)
{
const Module *moduleP;
const SourceFile *fileP;
const char *endP;
Use use = { 0 };
int i;

    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        searchModule(moduleP, &use);
    }
    for( i = 0; i < count; i++ )
    {
        endP = strrchr(filesPP[i], '.');
        if( !strcmp(endP, ".c") && (fileP = readSource(compP, filesPP[i])) )
        {
            searchText(fileP->textP, &use);
        }
    }
    return( use.isUsed && !use.isRefused );
}
