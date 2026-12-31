// format.c - turns the text of a format declaration into the table the
// runtime library reads.
//
// The table is a row of integers, each operation and then its numbers.
// Lib/algol.h names the operations and says what each has.
// A number given as "*" is -1 there, and the library takes it from the list.

#include <string.h>

#include "format.h"

// How deep groups can be.
// The library keeps this many places, A_LEVELS in algol.h.
#define MAX_LEVELS 5

#define MAX_WIDTH 63
#define MAX_REPEAT 131071

// What a phrase's letter means.
typedef struct Phrase
{
    char letter;
    const char *nameP;              // its operation in algol.h
    bool hasDecimals;
} Phrase;

static const Phrase phrases[] =
{
    { 'I', "A_FI", false }, { 'L', "A_FL", false }, { 'A', "A_FA", false },
    { 'O', "A_FO", false }, { 'X', "A_FX", false }, { 'F', "A_FF", true },
    { 'E', "A_FE", true }, { 'R', "A_FR", true }
};

typedef struct Reader
{
    Compiler *compP;
    Lexer *lexP;
    Token token;                    // the next symbol
    Format *formatP;
    int level;
    int left;                       // parentheses read and not closed
    bool failed;
} Reader;

// Adds one word to the table and returns it.
static FormatWord *
addWord(Reader *readerP, const char *textP)
{
FormatWord *wordP;

    wordP = arenaAlloc(&readerP->compP->arena, sizeof(FormatWord));
    wordP->textP = textP;
    *readerP->formatP->lastWordPP = wordP;
    readerP->formatP->lastWordPP = &wordP->nextP;
    readerP->formatP->count++;
    return( wordP );
}

// Adds a number to the table.
static void
addNumber(Reader *readerP, long value)
{
    if( value < 0 )
    {
        readerP->formatP->takesValues = true;
    }
    addWord(readerP, arenaPrint(&readerP->compP->arena, "%ld", value));
}

// Reads the next symbol.
static void
nextSymbol(Reader *readerP)
{
    readerP->token = lexFormat(readerP->lexP);
    if( readerP->token.kind == TK_LPAREN )
    {
        readerP->left++;
    }
    else if( readerP->token.kind == TK_RPAREN )
    {
        readerP->left--;
    }
    else if( readerP->token.kind == TK_BAD )
    {
        readerP->failed = true;
    }
}

// Reports what is wrong at the next symbol, once for a format.
// Notes:
// - When the format ends too soon, only readFormat() reports it.
static void
formatError(Reader *readerP, const char *messageP)
{
    if( !readerP->failed && (readerP->token.kind != TK_SEMICOLON) && (readerP->token.kind != TK_EOF) )
    {
        reportError(readerP->compP, readerP->token.pos, "%s", messageP);
    }
    readerP->failed = true;
}

// Returns true if the next symbol is this letter, or a point.
static bool
isLetter(const Reader *readerP, char letter)
{
    return( (readerP->token.kind == TK_NAME) && (readerP->token.textP[0] == letter) );
}

// Reads a number or a "*".
// Returns -1 for the "*", and missing if neither is there.
static long
readNumber(Reader *readerP, long missing, long least, long most, const char *messageP)
{
long value;

    if( readerP->token.kind == TK_TIMES )
    {
        nextSymbol(readerP);
        return( -1 );
    }
    if( readerP->token.kind != TK_INTEGER )
    {
        return( missing );
    }
    value = readerP->token.intValue;
    if( (value < least) || (value > most) )
    {
        formatError(readerP, messageP);
    }
    nextSymbol(readerP);
    return( value );
}

// Reads a string into the table, two characters in a word.
static void
readText(Reader *readerP)
{
const char *textP;
size_t i;
int second;

    if( readerP->token.isBroken )
    {
        readerP->failed = true;
    }
    if( readerP->failed )
    {
        return;
    }
    textP = readerP->token.stringP;
    addWord(readerP, "A_FTEXT");
    addNumber(readerP, (long)readerP->token.stringLength);
    for( i = 0; i < readerP->token.stringLength; i += 2 )
    {
        second = ((i + 1) < readerP->token.stringLength)?textP[i + 1]:0;
        addNumber(readerP, (textP[i] * 512L) + second);
    }
    nextSymbol(readerP);
}

// Reads a phrase from its letter on.
static void
readPhrase(Reader *readerP, long repeat)
{
const Phrase *phraseP;
size_t i;
long width;
long decimals;

    phraseP = NULL;
    for( i = 0; i < (sizeof(phrases) / sizeof(phrases[0])); i++ )
    {
        if( isLetter(readerP, phrases[i].letter) )
        {
            phraseP = &phrases[i];
        }
    }
    if( !phraseP )
    {
        formatError(readerP, (readerP->token.kind == TK_NAME)?
            "a format's phrase begins with I, F, E, R, L, A, O or X":"expected a phrase of a format");
        return;
    }
    nextSymbol(readerP);
    width = readNumber(readerP, -2, 1, MAX_WIDTH, "a field's width must be from 1 to 63");
    if( width == -2 )
    {
        formatError(readerP, "expected the field's width");
    }
    addWord(readerP, phraseP->nameP);
    addNumber(readerP, repeat);
    addNumber(readerP, width);
    if( !phraseP->hasDecimals )
    {
        return;
    }
    readerP->formatP->hasReals = true;
    if( !isLetter(readerP, '.') )
    {
        formatError(readerP, "expected '.' and the number of decimal places");
        return;
    }
    nextSymbol(readerP);
    decimals = readNumber(readerP, -2, 0, MAX_WIDTH, "a field has at most 63 decimal places");
    if( decimals == -2 )
    {
        formatError(readerP, "expected the number of decimal places");
    }
    else if( (decimals >= 0) && (width >= 0) && (decimals >= width) )
    {
        formatError(readerP, "a field must be wider than its decimal places");
    }
    addNumber(readerP, decimals);
}

// Reads the phrases up to a closing parenthesis, which is not taken.
static void
readPhrases(Reader *readerP)
{
FormatWord *skipP;
long repeat;
int start;
bool needsComma;
bool counted;

    needsComma = false;
    while( !readerP->failed && (readerP->token.kind != TK_RPAREN) )
    {
        if( readerP->token.kind == TK_SLASH )
        {
            addWord(readerP, "A_FLINE");
            nextSymbol(readerP);
            needsComma = false;
            continue;
        }
        if( needsComma )
        {
            if( readerP->token.kind != TK_COMMA )
            {
                formatError(readerP, "expected ',', '/' or ')' in a format");
                return;
            }
            nextSymbol(readerP);
        }
        needsComma = true;
        if( readerP->token.kind == TK_STRING )
        {
            readText(readerP);
            continue;
        }
        counted = (readerP->token.kind == TK_INTEGER) || (readerP->token.kind == TK_TIMES);
        repeat = readNumber(readerP, 1, 1, MAX_REPEAT, "a repeat count must be at least 1");
        if( readerP->token.kind != TK_LPAREN )
        {
            if( counted && ((readerP->token.kind == TK_STRING) || (readerP->token.kind == TK_SLASH)) )
            {
                formatError(readerP, "text or '/' must be in parentheses to be repeated");
                return;
            }
            readPhrase(readerP, repeat);
            continue;
        }
        if( readerP->level == MAX_LEVELS )
        {
            formatError(readerP, "a format's groups can be only 5 deep");
            return;
        }
        readerP->level++;
        nextSymbol(readerP);
        if( readerP->token.kind == TK_RPAREN )
        {
            formatError(readerP, "a group of a format is empty");
        }
        addWord(readerP, "A_FOPEN");
        addNumber(readerP, repeat);
        skipP = addWord(readerP, "0");
        start = readerP->formatP->count;
        readPhrases(readerP);
        addWord(readerP, "A_FCLOSE");
        skipP->textP = arenaPrint(&readerP->compP->arena, "%d", readerP->formatP->count - start);
        readerP->level--;
        if( !readerP->failed )
        {
            nextSymbol(readerP);
        }
    }
}

// Reads a format's text from after its opening parenthesis up to and with
// the closing one, and returns its table.
// Only the first thing wrong in it is reported.
Format *
readFormat(Lexer *lexP, SourcePos openPos)
{
Reader reader;

    memset(&reader, 0, sizeof(reader));
    reader.compP = lexP->compP;
    reader.lexP = lexP;
    reader.formatP = arenaAlloc(&lexP->compP->arena, sizeof(Format));
    reader.formatP->lastWordPP = &reader.formatP->wordsP;
    reader.left = 1;
    nextSymbol(&reader);
    if( reader.token.kind == TK_RPAREN )
    {
        formatError(&reader, "a format cannot be empty");
    }
    readPhrases(&reader);
    addWord(&reader, "A_FEND");
    while( reader.left && !reader.token.isBroken && (reader.token.kind != TK_EOF)
        && (reader.token.kind != TK_SEMICOLON) )
    {
        nextSymbol(&reader);
    }
    // A string with no end took the rest of its line.
    if( reader.left && !reader.token.isBroken )
    {
        reportError(lexP->compP, openPos, "this format has no ')' to end it");
    }
    return( reader.formatP );
}
