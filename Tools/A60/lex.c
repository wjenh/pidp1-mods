// lex.c - turns the source text into symbols.
// The parser asks for symbols one at a time and can look ahead.
// It also says when an "end" has been taken, because the text after "end"
// is a comment and must be passed over before any more is read.
//
// Keywords are written in one of two ways.
// Usually they are reserved words, in either case.
// With -marked they are in quotes, as 'begin', and blanks and line ends
// then mean nothing outside strings, even within a name or a number.
//
// Words added to the Report, such as "and" and "div", are not reserved.
// They come out as names that carry the operator they can also be, and the
// parser takes the operator only where an operator can stand.
//
// A definition's text is put in the place of its name among the symbols read
// ahead, by the parser, which knows what each name means.

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "lex.h"

// The range of a c1 int, which has a sign and 17 bits.
#define MAX_INTEGER 131071L

// The range of a c1 float, FLT_MAX and FLT_MIN in its float.h.
#define MAX_REAL 5.7896044e76
#define MIN_REAL 8.6361686e-78

typedef struct Word
{
    const char *textP;
    TokenKind kind;
} Word;

// Words that cannot be names, except with -marked.
static const Word reservedWords[] =
{
    { "begin", TK_BEGIN }, { "end", TK_END }, { "comment", TK_COMMENT },
    { "goto", TK_GOTO }, { "if", TK_IF }, { "then", TK_THEN },
    { "else", TK_ELSE }, { "for", TK_FOR }, { "do", TK_DO },
    { "step", TK_STEP }, { "until", TK_UNTIL }, { "while", TK_WHILE },
    { "true", TK_TRUE }, { "false", TK_FALSE }, { "own", TK_OWN },
    { "boolean", TK_BOOLEANWORD }, { "integer", TK_INTEGERWORD },
    { "real", TK_REALWORD }, { "array", TK_ARRAY }, { "switch", TK_SWITCH },
    { "procedure", TK_PROCEDURE }, { "string", TK_STRINGWORD },
    { "label", TK_LABEL }, { "value", TK_VALUE }, { NULL, TK_NONE }
};

// Words that are operators where an operator can stand.
static const Word operatorWords[] =
{
    { "div", TK_DIV }, { "leq", TK_LEQ }, { "geq", TK_GEQ },
    { "neq", TK_NEQ }, { "not", TK_NOT }, { "and", TK_AND },
    { "or", TK_OR }, { "imp", TK_IMP }, { "eqv", TK_EQV }, { "mod", TK_MOD },
    { NULL, TK_NONE }
};

// Other words a60 adds, keywords where one can stand.
static const Word addedWords[] =
{
    { "file", TK_FILE }, { "format", TK_FORMAT }, { "list", TK_LISTWORD },
    { "device", TK_DEVICE }, { "in", TK_IN }, { "out", TK_OUT },
    { "define", TK_DEFINE }, { "forward", TK_FORWARD }, { "long", TK_LONG },
    { "case", TK_CASE }, { "of", TK_OF }, { "fill", TK_FILL },
    { "with", TK_WITH }, { "include", TK_INCLUDE }, { "external", TK_EXTERNAL },
    { "asm", TK_ASM }, { "interrupt", TK_INTERRUPT }, { NULL, TK_NONE }
};

// More words older compilers used, understood only with -marked.
static const Word markedWords[] =
{
    { "power", TK_POWER }, { "lt", TK_LESS }, { "le", TK_LEQ },
    { "eq", TK_EQUAL }, { "ge", TK_GEQ }, { "gt", TK_GREATER },
    { "ne", TK_NEQ }, { "impl", TK_IMP }, { "equiv", TK_EQV }, { NULL, TK_NONE }
};

// Signs, the longer ones before those they begin with.
static const Word signs[] =
{
    { ":=", TK_ASSIGN }, { "**", TK_POWER }, { "<=", TK_LEQ },
    { ">=", TK_GEQ }, { "!=", TK_NEQ }, { "==", TK_EQV },
    { "->", TK_IMP }, { "/\\", TK_AND }, { "\\/", TK_OR },
    { "+", TK_PLUS }, { "-", TK_MINUS }, { "*", TK_TIMES },
    { "/", TK_SLASH }, { "%", TK_DIV }, { "^", TK_POWER },
    { "<", TK_LESS }, { "=", TK_EQUAL }, { ">", TK_GREATER },
    { "|", TK_OR }, { "!", TK_NOT }, { "&", TK_JOIN }, { ",", TK_COMMA },
    { ":", TK_COLON }, { ";", TK_SEMICOLON }, { "(", TK_LPAREN },
    { ")", TK_RPAREN }, { "[", TK_LBRACKET }, { "]", TK_RBRACKET },
    { "×", TK_TIMES }, { "÷", TK_DIV }, { "↑", TK_POWER },
    { "≤", TK_LEQ }, { "≥", TK_GEQ }, { "≠", TK_NEQ }, { "¬", TK_NOT },
    { "∧", TK_AND }, { "∨", TK_OR }, { "⊃", TK_IMP }, { "≡", TK_EQV },
    { NULL, TK_NONE }
};

// The Report's ten below the line, which begins an exponent.
static const char tenSign[] = "⏨";

// Returns the word's kind in the table, or TK_NONE.
// The case of the letters does not matter.
static TokenKind
findWord(const Word *tableP, const char *textP)
{
    for( ; tableP->textP; tableP++ )
    {
        if( !strcasecmp(tableP->textP, textP) )
        {
            return( tableP->kind );
        }
    }
    return( TK_NONE );
}

// Returns the text a message shows for a symbol of the kind.
const char *
lexKindText(TokenKind kind)
{
const Word *wordP;

    switch( kind )
    {
    case TK_EOF:
        return( "the end of the file" );
    case TK_NAME:
        return( "a name" );
    case TK_INTEGER:
    case TK_REAL:
        return( "a number" );
    case TK_STRING:
        return( "a string" );
    case TK_MOD:
        return( "mod" );
    case TK_MAX:
        return( "max" );
    case TK_MIN:
        return( "min" );
    case TK_DOT:
        return( "." );
    case TK_HASH:
        return( "#" );
    default:
        break;
    }
    for( wordP = reservedWords; wordP->textP; wordP++ )
    {
        if( wordP->kind == kind )
        {
            return( wordP->textP );
        }
    }
    for( wordP = addedWords; wordP->textP; wordP++ )
    {
        if( wordP->kind == kind )
        {
            return( wordP->textP );
        }
    }
    for( wordP = signs; wordP->textP; wordP++ )
    {
        if( wordP->kind == kind )
        {
            return( wordP->textP );
        }
    }
    return( "a symbol" );
}

// Returns true if the symbol is written as a word, a keyword or a name.
bool
lexIsWord(const Token *tokenP)
{
    return( (tokenP->kind == TK_NAME) || (tokenP->kind >= TK_BEGIN) );
}

// Returns the operator a word is, or TK_NONE.
static TokenKind
findOperator(const Lexer *lexP, const char *textP)
{
TokenKind kind;

    kind = findWord(operatorWords, textP);
    return( (lexP->compP->strict && (kind == TK_MOD))?TK_NONE:kind );
}

// Returns the keyword that an added word is, or TK_NONE.
static TokenKind
findAdded(const Lexer *lexP, const char *textP)
{
    return( lexP->compP->strict?TK_NONE:findWord(addedWords, textP) );
}

// Returns true for a character that only separates symbols.
static bool
isBlank(char c)
{
    return( (c == ' ') || (c == '\t') || (c == '\r') || (c == '\n') || (c == '\f') );
}

// Moves past one character, counting lines.
static void
advance(Lexer *lexP)
{
    if( *lexP->atP == '\n' )
    {
        lexP->line++;
    }
    lexP->atP++;
}

// Moves past blanks and line ends.
static void
skipBlanks(Lexer *lexP)
{
    while( (lexP->atP < lexP->endP) && isBlank(*lexP->atP) )
    {
        advance(lexP);
    }
}

// Moves past blanks where they may stand within a symbol, that is, with
// -marked.
static void
skipInner(Lexer *lexP)
{
    if( lexP->marked )
    {
        skipBlanks(lexP);
    }
}

// Returns true and moves past the sign if it is next.
// Otherwise nothing moves.
static bool
matchSign(Lexer *lexP, const char *signP)
{
const char *startP;
int startLine;

    startP = lexP->atP;
    startLine = lexP->line;
    while( *signP )
    {
        if( (lexP->atP >= lexP->endP) || (*lexP->atP != *signP) )
        {
            lexP->atP = startP;
            lexP->line = startLine;
            return( false );
        }
        lexP->atP++;
        signP++;
        // The bytes of one UTF-8 character are never apart.
        if( *signP && ((*signP & 0x80) == 0) )
        {
            skipInner(lexP);
        }
    }
    return( true );
}

// Returns the place the lexer has reached.
static SourcePos
herePos(Lexer *lexP)
{
SourcePos pos = { 0 };

    pos.fileP = lexP->fileP;
    pos.line = lexP->line;
    return( pos );
}

// Reads letters and digits as one word, without the blanks -marked allows.
// Returns it in the arena.
static const char *
scanWord(Lexer *lexP)
{
char *bufferP;
size_t capacity;
size_t length;
const char *wordP;

    bufferP = NULL;
    capacity = 0;
    length = 0;
    while( (lexP->atP < lexP->endP) && isalnum((unsigned char)*lexP->atP) )
    {
        bufferP = growArray(bufferP, &capacity, length + 1, 1);
        bufferP[length++] = *lexP->atP++;
        skipInner(lexP);
    }
    wordP = arenaText(&lexP->compP->arena, bufferP?bufferP:"", length);
    free(bufferP);
    return( wordP );
}

// Reads a word in quotes, with -marked.
// Returns the word without its blanks, or NULL if this is not one, and then
// nothing moves.
static const char *
scanMarked(Lexer *lexP)
{
const char *startP;
const char *wordP;
int startLine;

    startP = lexP->atP;
    startLine = lexP->line;
    lexP->atP++;
    skipBlanks(lexP);
    wordP = scanWord(lexP);
    if( *wordP && (lexP->atP < lexP->endP) && (*lexP->atP == '\'') )
    {
        lexP->atP++;
        return( wordP );
    }
    lexP->atP = startP;
    lexP->line = startLine;
    return( NULL );
}

// Moves past the text of a comment up to a semicolon.
// Returns false if the file ends first.
static bool
skipToSemicolon(Lexer *lexP)
{
    while( (lexP->atP < lexP->endP) && (*lexP->atP != ';') )
    {
        advance(lexP);
    }
    return( lexP->atP < lexP->endP );
}

// Appends the digits that come next to the buffer.
// Returns how many there were.
static size_t
scanDigits(Lexer *lexP, char **bufferPP, size_t *capacityP, size_t *lengthP)
{
size_t digits;

    digits = 0;
    skipInner(lexP);
    while( (lexP->atP < lexP->endP) && isdigit((unsigned char)*lexP->atP) )
    {
        *bufferPP = growArray(*bufferPP, capacityP, *lengthP + 1, 1);
        (*bufferPP)[(*lengthP)++] = *lexP->atP++;
        digits++;
        skipInner(lexP);
    }
    return( digits );
}

// Appends one character to the buffer.
static void
addChar(char **bufferPP, size_t *capacityP, size_t *lengthP, char c)
{
    *bufferPP = growArray(*bufferPP, capacityP, *lengthP + 1, 1);
    (*bufferPP)[(*lengthP)++] = c;
}

// Returns true and moves past the sign that begins an exponent, if one does.
// Notes:
// - "e" begins one only after digits and before a digit or a sign with a
//   digit, so "1else" is still a number and a keyword.
static bool
matchExponent(Lexer *lexP, bool afterDigits)
{
const char *startP;
const char *wordP;
int startLine;
bool found;

    if( matchSign(lexP, tenSign) )
    {
        return( true );
    }
    startP = lexP->atP;
    startLine = lexP->line;
    if( lexP->marked && (lexP->atP < lexP->endP) && (*lexP->atP == '\'') )
    {
        if( (wordP = scanMarked(lexP)) && !strcmp(wordP, "10") )
        {
            return( true );
        }
        lexP->atP = startP;
        lexP->line = startLine;
        return( false );
    }
    if( !afterDigits || (lexP->atP >= lexP->endP) || ((*lexP->atP != 'e') && (*lexP->atP != 'E')) )
    {
        return( false );
    }
    lexP->atP++;
    skipInner(lexP);
    if( (*lexP->atP == '+') || (*lexP->atP == '-') )
    {
        lexP->atP++;
        skipInner(lexP);
    }
    // The text ends in a zero byte, so looking one past it is safe.
    found = isdigit((unsigned char)*lexP->atP);
    lexP->atP = startP;
    lexP->line = startLine;
    if( found )
    {
        lexP->atP++;
    }
    return( found );
}

// Gives the symbol the value of the number in textP.
// Returns false after reporting a number too large for the PDP-1, else true.
static bool
setNumber(Lexer *lexP, Token *tokenP, const char *textP, bool isReal)
{
const char *digitP;
bool zero;

    tokenP->textP = textP;
    if( !isReal )
    {
        tokenP->kind = TK_INTEGER;
        errno = 0;
        tokenP->intValue = strtol(textP, NULL, 10);
        if( errno || (tokenP->intValue > MAX_INTEGER) )
        {
            reportError(lexP->compP, tokenP->pos, "the integer %s is more than %ld", textP, MAX_INTEGER);
            tokenP->intValue = 0;
            return( false );
        }
        return( true );
    }
    tokenP->kind = TK_REAL;
    tokenP->realValue = strtod(textP, NULL);
    zero = true;
    for( digitP = textP; *digitP && (*digitP != 'e'); digitP++ )
    {
        if( (*digitP >= '1') && (*digitP <= '9') )
        {
            zero = false;
        }
    }
    if( tokenP->realValue > MAX_REAL )
    {
        reportError(lexP->compP, tokenP->pos, "the real number %s is too large", textP);
        tokenP->realValue = 0.0;
        return( false );
    }
    if( !zero && (tokenP->realValue < MIN_REAL) )
    {
        reportError(lexP->compP, tokenP->pos, "the real number %s is too small to be told from zero", textP);
        tokenP->realValue = 0.0;
        return( false );
    }
    return( true );
}

// Reads a number.
// A malformed one is reported and becomes TK_BAD.
static void
scanNumber(Lexer *lexP, Token *tokenP)
{
char *bufferP;
size_t capacity;
size_t length;
bool isReal;
const char *problemP;
size_t digits;

    bufferP = NULL;
    capacity = 0;
    length = 0;
    isReal = false;
    problemP = NULL;
    digits = scanDigits(lexP, &bufferP, &capacity, &length);
    if( (lexP->atP < lexP->endP) && (*lexP->atP == '.') )
    {
        lexP->atP++;
        isReal = true;
        addChar(&bufferP, &capacity, &length, '.');
        if( !scanDigits(lexP, &bufferP, &capacity, &length) )
        {
            problemP = "a decimal point must have a digit after it";
        }
        digits++;
    }
    if( matchExponent(lexP, digits > 0) )
    {
        isReal = true;
        if( !digits )
        {
            addChar(&bufferP, &capacity, &length, '1');
        }
        addChar(&bufferP, &capacity, &length, 'e');
        skipInner(lexP);
        if( (*lexP->atP == '+') || (*lexP->atP == '-') )
        {
            addChar(&bufferP, &capacity, &length, *lexP->atP++);
        }
        if( !scanDigits(lexP, &bufferP, &capacity, &length) && !problemP )
        {
            problemP = "an exponent must be an integer, written in digits";
        }
    }
    addChar(&bufferP, &capacity, &length, 0);
    if( problemP )
    {
        reportError(lexP->compP, tokenP->pos, "%s", problemP);
        tokenP->kind = TK_BAD;
    }
    else
    {
        setNumber(lexP, tokenP, arenaText(&lexP->compP->arena, bufferP, length - 1), isReal);
    }
    free(bufferP);
}

// Reads an octal integer, "@177".
static void
scanOctal(Lexer *lexP, Token *tokenP)
{
char *bufferP;
size_t capacity;
size_t length;
char *stopP;

    bufferP = NULL;
    capacity = 0;
    length = 0;
    lexP->atP++;
    scanDigits(lexP, &bufferP, &capacity, &length);
    addChar(&bufferP, &capacity, &length, 0);
    tokenP->kind = TK_INTEGER;
    tokenP->textP = arenaPrint(&lexP->compP->arena, "@%s", bufferP);
    errno = 0;
    tokenP->intValue = strtol(bufferP, &stopP, 8);
    if( (length == 1) || *stopP )
    {
        reportError(lexP->compP, tokenP->pos, "'@' must have octal digits after it, 0 to 7");
        tokenP->kind = TK_BAD;
    }
    else if( errno || (tokenP->intValue > 0777777) )
    {
        reportError(lexP->compP, tokenP->pos, "the octal integer %s is more than @777777", tokenP->textP);
        tokenP->intValue = 0;
    }
    free(bufferP);
}

// Returns the closing quote that matches the opening one at openP, or NULL if
// there is none before stopP.
static const char *
findClosingQuote(const char *openP, const char *stopP)
{
int depth;

    depth = 0;
    for( ; openP < stopP; openP++ )
    {
        if( *openP == '`' )
        {
            depth++;
        }
        else if( (*openP == '\'') && (--depth == 0) )
        {
            return( openP );
        }
    }
    return( NULL );
}

// Returns the character an inner string stands for, or -1 if it stands for
// itself.
// The text is what is between its quotes.
static int
innerCharacter(const char *textP, size_t length)
{
static const struct { const char *nameP; int value; } names[] =
    { { "NL", '\n' }, { "TAB", '\t' }, { "FF", '\f' }, { "BEL", '\a' } };
size_t i;
int value;

    for( i = 0; i < (sizeof(names) / sizeof(names[0])); i++ )
    {
        if( (strlen(names[i].nameP) == length) && !memcmp(names[i].nameP, textP, length) )
        {
            return( names[i].value );
        }
    }
    if( length != 3 )
    {
        return( -1 );
    }
    value = 0;
    for( i = 0; i < length; i++ )
    {
        if( (textP[i] < '0') || (textP[i] > '7') )
        {
            return( -1 );
        }
        value = (value * 8) + (textP[i] - '0');
    }
    return( value );
}

// Adds a character of a string to its text, or "?" if no string can hold it.
// Returns false for one of those.
static bool
addStringChar(char **bufferPP, size_t *capacityP, size_t *lengthP, int value)
{
bool isRight;

    // A c1 string ends at a zero, and a character has 7 bits.
    isRight = (value > 0) && (value <= 0177);
    addChar(bufferPP, capacityP, lengthP, isRight?(char)value:'?');
    return( isRight );
}

// Gives the symbol the characters of the string between textP and stopP.
// Characters it cannot hold are one error, since a letter with an accent is
// two of them in the file.
// Notes:
// - A string can cross lines only with -marked.
//   The end of a line is not a character of the string or of an inner string.
static void
setString(Lexer *lexP, Token *tokenP, const char *textP, const char *stopP)
{
char *bufferP;
char *joinedP;
size_t capacity;
size_t length;
const char *closeP;
int value;
bool isRight;

    joinedP = arenaAlloc(&lexP->compP->arena, (size_t)(stopP - textP) + 1);
    length = 0;
    for( ; textP < stopP; textP++ )
    {
        if( (*textP != '\n') && (*textP != '\r') )
        {
            joinedP[length++] = *textP;
        }
    }
    textP = joinedP;
    stopP = joinedP + length;
    bufferP = NULL;
    capacity = 0;
    length = 0;
    isRight = true;
    while( textP < stopP )
    {
        if( (*textP == '`') && (closeP = findClosingQuote(textP, stopP)) )
        {
            value = innerCharacter(textP + 1, (size_t)(closeP - textP) - 1);
            if( value >= 0 )
            {
                isRight &= addStringChar(&bufferP, &capacity, &length, value);
            }
            while( (value < 0) && (textP <= closeP) )
            {
                isRight &= addStringChar(&bufferP, &capacity, &length, (unsigned char)*textP++);
            }
            textP = closeP + 1;
            continue;
        }
        isRight &= addStringChar(&bufferP, &capacity, &length, (unsigned char)*textP++);
    }
    if( !isRight )
    {
        reportError(lexP->compP, tokenP->pos, "a character in a string must be from 001 to 177");
    }
    tokenP->kind = TK_STRING;
    tokenP->stringP = arenaText(&lexP->compP->arena, bufferP?bufferP:"", length);
    tokenP->stringLength = length;
    tokenP->textP = "a string";
    free(bufferP);
}

// Reads a string in either form.
static void
scanString(Lexer *lexP, Token *tokenP)
{
const char *textP;
const char *stopP;
const char *limitP;

    limitP = lexP->endP;
    if( !lexP->marked )
    {
        limitP = memchr(lexP->atP, '\n', (size_t)(lexP->endP - lexP->atP));
        limitP = limitP?limitP:lexP->endP;
    }
    textP = lexP->atP + 1;
    if( *lexP->atP == '"' )
    {
        stopP = memchr(textP, '"', (size_t)(limitP - textP));
    }
    else
    {
        stopP = findClosingQuote(lexP->atP, limitP);
    }
    if( !stopP )
    {
        reportError(lexP->compP, tokenP->pos, lexP->marked?"the string that begins here has no end":
            "a string must end on the line it begins on");
        stopP = limitP;
        tokenP->isBroken = true;
    }
    setString(lexP, tokenP, textP, stopP);
    while( lexP->atP < stopP )
    {
        advance(lexP);
    }
    if( stopP < limitP )
    {
        lexP->atP++;
    }
}

// Returns true and moves past the next word if the word is "to", which is in
// quotes with -marked.
// Returns false and moves past nothing if it is not.
static bool
matchTo(Lexer *lexP)
{
const char *startP;
const char *wordP;
int startLine;

    startP = lexP->atP;
    startLine = lexP->line;
    skipBlanks(lexP);
    if( !lexP->marked )
    {
        wordP = scanWord(lexP);
    }
    else
    {
        wordP = ((lexP->atP < lexP->endP) && (*lexP->atP == '\''))?scanMarked(lexP):NULL;
    }
    if( wordP && !strcasecmp(wordP, "to") )
    {
        return( true );
    }
    lexP->atP = startP;
    lexP->line = startLine;
    return( false );
}

// Reads a word that is not in quotes.
static void
scanName(Lexer *lexP, Token *tokenP)
{
    tokenP->textP = scanWord(lexP);
    tokenP->kind = TK_NAME;
    if( lexP->marked )
    {
        return;
    }
    tokenP->wordKind = findOperator(lexP, tokenP->textP);
    tokenP->addedKind = findAdded(lexP, tokenP->textP);
    if( (tokenP->kind = findWord(reservedWords, tokenP->textP)) != TK_NONE )
    {
        return;
    }
    tokenP->kind = TK_NAME;
    // "go to" is one symbol.
    // Either word alone is a name.
    if( !strcasecmp(tokenP->textP, "go") && matchTo(lexP) )
    {
        tokenP->kind = TK_GOTO;
        tokenP->textP = "go to";
    }
}

// Reads a keyword in quotes, with -marked.
static void
scanKeyword(Lexer *lexP, Token *tokenP)
{
const char *wordP;

    if( !(wordP = scanMarked(lexP)) )
    {
        reportError(lexP->compP, tokenP->pos, "a quote must begin a keyword, as in 'begin'");
        tokenP->kind = TK_BAD;
        lexP->atP++;
        return;
    }
    tokenP->textP = wordP;
    // "go to" can be one keyword in quotes or two.
    if( !strcasecmp(wordP, "go") )
    {
        if( matchTo(lexP) )
        {
            tokenP->kind = TK_GOTO;
            tokenP->textP = "go to";
            return;
        }
        reportError(lexP->compP, tokenP->pos, "'go' must have 'to' after it");
        tokenP->kind = TK_BAD;
        return;
    }
    if( ((tokenP->kind = findWord(reservedWords, wordP)) == TK_NONE)
        && ((tokenP->kind = findOperator(lexP, wordP)) == TK_NONE)
        && ((tokenP->kind = findAdded(lexP, wordP)) == TK_NONE)
        && ((tokenP->kind = findWord(markedWords, wordP)) == TK_NONE) )
    {
        reportError(lexP->compP, tokenP->pos, "'%s' is not a keyword", wordP);
        tokenP->kind = TK_BAD;
    }
}

// Reads a sign, or reports a character that begins no symbol.
static void
scanSign(Lexer *lexP, Token *tokenP)
{
const Word *signP;
const char *startP;

    for( signP = signs; signP->textP; signP++ )
    {
        if( matchSign(lexP, signP->textP) )
        {
            tokenP->kind = signP->kind;
            tokenP->textP = signP->textP;
            return;
        }
    }
    // The whole of a UTF-8 character goes into the message.
    startP = lexP->atP++;
    while( (lexP->atP < lexP->endP) && ((*lexP->atP & 0xC0) == 0x80) )
    {
        lexP->atP++;
    }
    tokenP->kind = TK_BAD;
    if( isprint((unsigned char)*startP) || (*startP & 0x80) )
    {
        reportError(lexP->compP, tokenP->pos, "'%.*s' is not a symbol of ALGOL", (int)(lexP->atP - startP), startP);
    }
    else
    {
        reportError(lexP->compP, tokenP->pos, "the character with code %d is not a symbol of ALGOL",
            (unsigned char)*startP);
    }
}

// Returns true if the ten in quotes that begins an exponent is next.
// Nothing moves.
static bool
tenIsNext(Lexer *lexP)
{
const char *startP;
const char *wordP;
int startLine;

    startP = lexP->atP;
    startLine = lexP->line;
    wordP = scanMarked(lexP);
    lexP->atP = startP;
    lexP->line = startLine;
    return( wordP && !strcmp(wordP, "10") );
}

// Returns true if the point that is next is before a slice's field, and is not
// a number's.
// Nothing moves.
// Notes:
// - A letter can follow it when a definition gives the field, as in "w.sign".
//   Only after what can have a slice, so ".e5" is still a wrong number.
static bool
dotIsNext(const Lexer *lexP)
{
const char *afterP;

    if( lexP->compP->strict )
    {
        return( false );
    }
    for( afterP = lexP->atP + 1; (afterP < lexP->endP) && isBlank(*afterP); afterP++ )
    {
    }
    // The text ends in a zero byte, so looking one past it is safe.
    if( *afterP == '[' )
    {
        return( true );
    }
    return( ((lexP->lastKind == TK_NAME) || (lexP->lastKind == TK_RPAREN) || (lexP->lastKind == TK_RBRACKET))
        && isalpha((unsigned char)*afterP) );
}

// Reads one symbol, which can be a comment.
static void
scanToken(Lexer *lexP, Token *tokenP)
{
char c;

    memset(tokenP, 0, sizeof(*tokenP));
    skipBlanks(lexP);
    tokenP->pos = herePos(lexP);
    tokenP->textP = "";
    if( lexP->atP >= lexP->endP )
    {
        tokenP->kind = TK_EOF;
        tokenP->textP = "the end of the file";
        return;
    }
    c = *lexP->atP;
    if( isalpha((unsigned char)c) )
    {
        scanName(lexP, tokenP);
    }
    else if( ((c == '.') && dotIsNext(lexP)) || ((c == '#') && lexP->inText) )
    {
        tokenP->kind = (c == '.')?TK_DOT:TK_HASH;
        tokenP->textP = lexKindText(tokenP->kind);
        lexP->atP++;
    }
    else if( isdigit((unsigned char)c) || (c == '.') || !strncmp(lexP->atP, tenSign, strlen(tenSign)) )
    {
        scanNumber(lexP, tokenP);
    }
    else if( (c == '"') || ((c == '`') && !lexP->marked) )
    {
        scanString(lexP, tokenP);
    }
    else if( (c == '@') && !lexP->compP->strict )
    {
        scanOctal(lexP, tokenP);
    }
    else if( (c == '\'') && lexP->marked )
    {
        if( tenIsNext(lexP) )
        {
            scanNumber(lexP, tokenP);
        }
        else
        {
            scanKeyword(lexP, tokenP);
        }
    }
    else
    {
        scanSign(lexP, tokenP);
    }
}

// Reads the next symbol that is not a comment.
static void
readToken(Lexer *lexP, Token *tokenP)
{
bool allowed;

    for( ; ; )
    {
        scanToken(lexP, tokenP);
        if( tokenP->kind != TK_COMMENT )
        {
            break;
        }
        // The Report allows a comment only after ";" and "begin".
        // One is also allowed at the start of the file.
        allowed = (lexP->lastKind == TK_NONE) || (lexP->lastKind == TK_SEMICOLON) || (lexP->lastKind == TK_BEGIN);
        if( !allowed )
        {
            reportError(lexP->compP, tokenP->pos, "a comment can stand only after ';' or 'begin'");
        }
        if( !skipToSemicolon(lexP) )
        {
            reportError(lexP->compP, tokenP->pos, "the comment that begins here has no ';' to end it");
        }
        else if( allowed )
        {
            lexP->atP++;
        }
    }
    lexP->lastKind = tokenP->kind;
}

// Makes the lexer ready to read the file from its start.
void
lexStart(Lexer *lexP, Compiler *compP, SourceFile *fileP)
{
static const char byteOrderMark[] = "\xEF\xBB\xBF";

    memset(lexP, 0, sizeof(*lexP));
    lexP->compP = compP;
    lexP->fileP = fileP;
    lexP->marked = compP->marked && !fileP->isBuiltIn;
    lexP->atP = fileP->textP;
    lexP->endP = fileP->textP + fileP->length;
    lexP->line = 1;
    lexP->lastKind = TK_NONE;
    matchSign(lexP, byteOrderMark);
}

// Frees what the lexer holds.
void
lexStop(Lexer *lexP)
{
    free(lexP->aheadP);
    lexP->aheadP = NULL;
}

// Moves the symbols read ahead to a new ring with room for so many.
static void
moveAhead(Lexer *lexP, size_t room)
{
Token *newP;
size_t capacity;
size_t i;

    capacity = 0;
    newP = growArray(NULL, &capacity, room, sizeof(Token));
    for( i = 0; i < lexP->count; i++ )
    {
        newP[i] = lexP->aheadP[(lexP->first + i) % lexP->capacity];
    }
    free(lexP->aheadP);
    lexP->aheadP = newP;
    lexP->capacity = capacity;
    lexP->first = 0;
}

// Returns a symbol that has not been taken yet, 0 for the next one.
// Notes:
// - The pointer is good only until the next call of lexPeek() or lexNext().
// - Never look past an "end", since what follows it may be a comment.
Token *
lexPeek(Lexer *lexP, size_t ahead)
{
    while( lexP->count <= ahead )
    {
        if( lexP->count == lexP->capacity )
        {
            moveAhead(lexP, lexP->count + 1);
        }
        readToken(lexP, &lexP->aheadP[(lexP->first + lexP->count) % lexP->capacity]);
        lexP->count++;
    }
    return( &lexP->aheadP[(lexP->first + ahead) % lexP->capacity] );
}

// Takes the next symbol and returns it.
// The end of the file is returned again each time.
Token
lexNext(Lexer *lexP)
{
Token token;

    token = *lexPeek(lexP, 0);
    if( token.kind != TK_EOF )
    {
        lexP->first = (lexP->first + 1) % lexP->capacity;
        lexP->count--;
    }
    return( token );
}

// Puts other symbols in the place of some that have been read ahead.
// at is the first one's place, as for lexPeek(), and all of them must have
// been read.
void
lexReplace(Lexer *lexP, size_t at, size_t removed, const Token *tokensP, size_t count)
{
size_t after;

    after = lexP->count - (at + removed);
    moveAhead(lexP, lexP->count + count + 1);
    memmove(&lexP->aheadP[at + count], &lexP->aheadP[at + removed], after * sizeof(Token));
    if( count )
    {
        memcpy(&lexP->aheadP[at], tokensP, count * sizeof(Token));
    }
    lexP->count = at + count + after;
}

// Reads one symbol of a format's text and returns it.
// Notes:
// - A letter is a TK_NAME by itself, in upper case, and a number is only its
//   digits, since "3E12.4" is a phrase there.
// - A point is a TK_NAME too.
// - No symbol may be waiting, since one would have been read by the rules of
//   the program.
Token
lexFormat(Lexer *lexP)
{
Token token;
char *bufferP;
size_t capacity;
size_t length;
char c;

    memset(&token, 0, sizeof(token));
    skipBlanks(lexP);
    token.pos = herePos(lexP);
    token.textP = "";
    c = (lexP->atP < lexP->endP)?*lexP->atP:0;
    if( isalpha((unsigned char)c) || (c == '.') )
    {
        token.kind = TK_NAME;
        token.textP = arenaPrint(&lexP->compP->arena, "%c", toupper((unsigned char)c));
        lexP->atP++;
    }
    else if( isdigit((unsigned char)c) )
    {
        bufferP = NULL;
        capacity = 0;
        length = 0;
        scanDigits(lexP, &bufferP, &capacity, &length);
        addChar(&bufferP, &capacity, &length, 0);
        if( !setNumber(lexP, &token, arenaText(&lexP->compP->arena, bufferP, length - 1), false) )
        {
            token.kind = TK_BAD;
        }
        free(bufferP);
    }
    else if( c == ';' )
    {
        // No format has one, so it is left for what follows the format.
        token.kind = TK_SEMICOLON;
    }
    else
    {
        // The rest are symbols of the program.
        scanToken(lexP, &token);
    }
    return( token );
}

// Passes over the rest of the file, so that the next symbol is its end.
void
lexAbandon(Lexer *lexP)
{
    lexP->atP = lexP->endP;
    lexP->count = 0;
}

// Reads one word of the text after "end", or the two words of "go to".
// Returns its keyword, or TK_NONE.
static TokenKind
scanCommentWord(Lexer *lexP)
{
const char *wordP;

    if( !lexP->marked )
    {
        wordP = scanWord(lexP);
    }
    else
    {
        wordP = (*lexP->atP == '\'')?scanMarked(lexP):NULL;
    }
    if( !wordP )
    {
        lexP->atP++;
        return( TK_NONE );
    }
    return( (!strcasecmp(wordP, "go") && matchTo(lexP))?TK_GOTO:findWord(reservedWords, wordP) );
}

// Passes over the comment after an "end", up to "end", "else" or ";".
// Call it as soon as the "end" has been taken.
// Notes:
// - It stops at "until" too if atUntil is set, for the body of a "do", and at
//   the "#" of a definition's text.
// - A forgotten ";" makes the next statement part of the comment.
//   Text that looks like a statement gets a warning.
//   "end for i and k" is the Report's example, so "for" and "if" alone do not
//   count.
void
lexEndComment(Lexer *lexP, SourcePos endPos, bool atUntil)
{
const char *startP;
int startLine;
TokenKind kind;
bool suspicious;
char c;

    suspicious = false;
    while( (lexP->atP < lexP->endP) && (*lexP->atP != ';') && !(lexP->inText && (*lexP->atP == '#')) )
    {
        c = *lexP->atP;
        startP = lexP->atP;
        startLine = lexP->line;
        if( isalpha((unsigned char)c) || ((c == '\'') && lexP->marked) )
        {
            kind = scanCommentWord(lexP);
            if( (kind == TK_END) || (kind == TK_ELSE) || (atUntil && (kind == TK_UNTIL)) )
            {
                lexP->atP = startP;
                lexP->line = startLine;
                break;
            }
            if( (kind == TK_BEGIN) || (kind == TK_GOTO) || (kind == TK_THEN) || (kind == TK_DO)
                || (kind == TK_COMMENT) )
            {
                suspicious = true;
            }
            continue;
        }
        if( (c == '(') || matchSign(lexP, ":=") )
        {
            suspicious = true;
        }
        if( lexP->atP == startP )
        {
            advance(lexP);
        }
    }
    if( suspicious )
    {
        reportWarning(lexP->compP, endPos,
            "the text after this 'end' is a comment but looks like a statement, is a ';' missing?");
    }
}

// Prints every symbol of the file, one to a line.
void
lexDump(Compiler *compP, SourceFile *fileP, FILE *outP)
{
Lexer lexer;
Token token;
TokenKind lastKind;
size_t i;

    token.kind = TK_NONE;
    lexStart(&lexer, compP, fileP);
    do
    {
        lastKind = token.kind;
        token = lexNext(&lexer);
        // The definitions of one declaration are in a row, each with its "#".
        if( (token.kind == TK_DEFINE) || (token.addedKind == TK_DEFINE) )
        {
            lexer.inText = true;
        }
        else if( (lastKind == TK_HASH) && (token.kind == TK_SEMICOLON) )
        {
            lexer.inText = false;
        }
        fprintf(outP, "%d ", token.pos.line);
        switch( token.kind )
        {
        case TK_NAME:
            fprintf(outP, "name %s\n", token.textP);
            break;
        case TK_INTEGER:
            fprintf(outP, "integer %ld\n", token.intValue);
            break;
        case TK_REAL:
            fprintf(outP, "real %s\n", token.textP);
            break;
        case TK_STRING:
            fprintf(outP, "string \"");
            for( i = 0; i < token.stringLength; i++ )
            {
                if( iscntrl((unsigned char)token.stringP[i]) )
                {
                    fprintf(outP, "\\%03o", (unsigned char)token.stringP[i]);
                }
                else
                {
                    fputc(token.stringP[i], outP);
                }
            }
            fprintf(outP, "\"\n");
            break;
        case TK_BAD:
            fprintf(outP, "bad\n");
            break;
        case TK_EOF:
            fprintf(outP, "end of file\n");
            break;
        default:
            fprintf(outP, "symbol %s\n", lexKindText(token.kind));
            break;
        }
        if( token.kind == TK_END )
        {
            lexEndComment(&lexer, token.pos, false);
        }
    } while( token.kind != TK_EOF );
    lexStop(&lexer);
}
