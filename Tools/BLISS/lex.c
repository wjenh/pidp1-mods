// lex.c - converts characters to lexemes.
// The parser asks for one lexeme at a time, since what a name means depends on the
// declarations before it.
// Lexemes come from the top of a stack of streams.
// A required file is a stream put on top of the stream that requires it.
// A macro's body, each actual in the body, and the result of a lexical function are also
// streams.
//
// lexRead() gives a lexeme as it is written, as the body of a macro is kept.
// lexNext() gives one after expanding macros and lexical functions.
// lexNext() serves both of the language's lower quote levels.
// They expand the same things, and the parser finds what a name is bound to when it uses the
// name.
// lexAdvance() gives the parser its next lexeme.

#include <ctype.h>
#include <errno.h>
#include <string.h>

#include "bliss.h"
#include "lexfunc.h"
#include "macro.h"
#include "symbols.h"

#define NAME_BUCKETS 1024
#define MAX_REQUIRES 100            // files open simultaneously, and more means a file requires itself

typedef struct ReservedWord
{
    const char *textP;
    int code;
} ReservedWord;

static const ReservedWord gReservedWords[] =
{
#define X(word) { #word, KW_##word },
    KEYWORDS(X)
#undef X
#define X(word) { "%" #word, PC_##word },
    PERCENT_WORDS(X)
#undef X
};

// Returns a name's entry in the table, which is added if the name is new.
static NameEntry *
findName(Compiler *compP, const char *textP)
{
unsigned int hash;
const char *atP;
NameEntry **entryPP;
NameEntry *entryP;

    hash = 5381;
    for( atP = textP; *atP; atP++ )
    {
        hash = (hash * 33) ^ (unsigned char)*atP;
    }
    for( entryPP = &compP->lexer.namesPP[hash % NAME_BUCKETS]; *entryPP; entryPP = &(*entryPP)->nextP )
    {
        if( !strcmp((*entryPP)->textP, textP) )
        {
            return( *entryPP );
        }
    }
    entryP = arenaAlloc(&compP->arena, sizeof(NameEntry));
    entryP->textP = arenaText(&compP->arena, textP, strlen(textP));
    entryP->code = LEX_NAME;
    *entryPP = entryP;
    return( entryP );
}

// Returns the one copy of a name, so that equal names have equal pointers.
const char *
lexIntern(Compiler *compP, const char *textP)
{
    return( findName(compP, textP)->textP );
}

// Prepares the lexer, with the reserved words in its table.
void
lexStart(Compiler *compP)
{
size_t i;

    compP->lexer.endTextP = "the end of the file";
    compP->lexer.namesPP = arenaAlloc(&compP->arena, NAME_BUCKETS * sizeof(NameEntry *));
    for( i = 0; i < (sizeof(gReservedWords) / sizeof(gReservedWords[0])); i++ )
    {
        findName(compP, gReservedWords[i].textP)->code = gReservedWords[i].code;
    }
}

// Makes a file the source of the lexemes after the current one.
// The stream under it goes on when the file ends.
void
lexPush(Compiler *compP, SourceFile *fileP)
{
Stream *streamP;

    streamP = arenaAlloc(&compP->arena, sizeof(Stream));
    streamP->fileP = fileP;
    streamP->line = 1;
    streamP->belowP = compP->lexer.streamP;
    compP->lexer.streamP = streamP;
}

// Makes kept lexemes the source of those after the current one.
// callP is the macro call whose body they are, or NULL.
void
lexPushTokens(Compiler *compP, const Token *tokensP, MacroCall *callP)
{
Stream *streamP;

    streamP = arenaAlloc(&compP->arena, sizeof(Stream));
    streamP->tokensP = tokensP;
    streamP->callP = callP;
    streamP->belowP = compP->lexer.streamP;
    compP->lexer.streamP = streamP;
}

// Returns a lexeme with nothing known of it but its code and place.
Token
newToken(int code, SourcePos pos)
{
Token token;

    memset(&token, 0, sizeof(token));
    token.code = code;
    token.pos = pos;
    token.nameP = lexWord(code);
    return( token );
}

// Puts a lexeme back, to be read again as it is.
void
lexUnread(Compiler *compP, const Token *tokenP)
{
Token *copyP;

    if( tokenP->code == LEX_END )
    {
        return;
    }
    copyP = arenaAlloc(&compP->arena, 2 * sizeof(Token));
    copyP[0] = *tokenP;
    copyP[0].isQuoted = true;
    copyP[1] = newToken(LEX_END, tokenP->pos);
    lexPushTokens(compP, copyP, NULL);
}

// Returns the innermost file that is being read, or NULL if kept lexemes stop before one.
const Stream *
lexFileStream(const Compiler *compP)
{
const Stream *streamP;

    for( streamP = compP->lexer.streamP; streamP && !streamP->fileP; streamP = streamP->belowP )
    {
    }
    return( streamP );
}

// Puts a required file on the stack.
// Reports a file that cannot be read, or one that is required in the expansion of a macro.
void
lexRequire(Compiler *compP, SourcePos pos, const char *nameP)
{
SourceFile *fileP;
const Stream *streamP;
int depth;

    depth = 0;
    for( streamP = compP->lexer.streamP; streamP; streamP = streamP->belowP )
    {
        depth += streamP->fileP?1:0;
        if( streamP->callP )
        {
            reportError(compP, pos, "'%s' cannot be required in the expansion of a macro", nameP);
            return;
        }
    }
    if( depth > MAX_REQUIRES )
    {
        reportError(compP, pos, "too many files are open, so '%s' must require itself", nameP);
        return;
    }
    if( !(fileP = findSource(compP, pos.fileP, nameP)) )
    {
        reportError(compP, pos, "'%s' cannot be read, %s", nameP, strerror(errno));
        return;
    }
    lexPush(compP, fileP);
}

// Returns true if a character can be in a name.
static bool
isNameChar(int c)
{
    return( isalnum(c) || (c == '$') || (c == '_') );
}

// Returns a place in a stream.
static SourcePos
streamPos(const Stream *streamP)
{
SourcePos pos;

    pos.fileP = streamP->fileP;
    pos.line = streamP->line;
    pos.useP = NULL;
    return( pos );
}

// Skips a comment between percent signs and parentheses.
static void
skipEmbedded(Compiler *compP, Stream *streamP)
{
const char *textP;
SourcePos pos;

    textP = streamP->fileP->textP;
    pos = streamPos(streamP);
    for( streamP->at += 2; streamP->at < streamP->fileP->length; streamP->at++ )
    {
        if( (textP[streamP->at] == ')') && (textP[streamP->at + 1] == '%') )
        {
            streamP->at += 2;
            return;
        }
        if( textP[streamP->at] == '\n' )
        {
            streamP->line++;
        }
    }
    reportError(compP, pos, "the comment has no ')%%' in this file");
    compP->isRecovering = true;
}

// Skips spaces and comments.
static void
skipBlanks(Compiler *compP, Stream *streamP)
{
const char *textP;
int c;

    textP = streamP->fileP->textP;
    while( streamP->at < streamP->fileP->length )
    {
        c = (unsigned char)textP[streamP->at];
        if( c == '!' )
        {
            while( (streamP->at < streamP->fileP->length) && (textP[streamP->at] != '\n') )
            {
                streamP->at++;
            }
        }
        else if( (c == '%') && (textP[streamP->at + 1] == '(') )
        {
            skipEmbedded(compP, streamP);
        }
        else if( isspace(c) || (c == 0) )
        {
            if( c == '\n' )
            {
                streamP->line++;
            }
            streamP->at++;
        }
        else
        {
            return;
        }
    }
}

// Reads a name or a reserved word.
static void
readName(Compiler *compP, Stream *streamP, Token *tokenP)
{
const char *startP;
char *copyP;
NameEntry *entryP;
size_t length;
size_t i;

    startP = streamP->fileP->textP + streamP->at;
    for( length = 1; isNameChar((unsigned char)startP[length]); length++ )
    {
    }
    streamP->at += length;
    copyP = arenaText(&compP->arena, startP, length);
    for( i = 0; i < length; i++ )
    {
        copyP[i] = (char)toupper((unsigned char)copyP[i]);
    }
    if( length > MAX_NAME )
    {
        reportError(compP, tokenP->pos, "the name '%s' has more than %d characters", copyP, MAX_NAME);
    }
    entryP = findName(compP, copyP);
    tokenP->nameP = entryP->textP;
    tokenP->code = entryP->code;
    if( (*copyP == '%') && (entryP->code == LEX_NAME) )
    {
        // An unknown word is not an error in text that is skipped.
        tokenP->code = LEX_UNKNOWN;
    }
}

// Reads a string between apostrophes, where two of them stand for one.
static void
readString(Compiler *compP, Stream *streamP, Token *tokenP)
{
const char *textP;
char *copyP;
size_t end;
size_t length;

    textP = streamP->fileP->textP;
    end = streamP->at + 1;
    while( (end < streamP->fileP->length) && (textP[end] != '\n') )
    {
        end++;
    }
    copyP = arenaAlloc(&compP->arena, end - streamP->at);
    length = 0;
    for( streamP->at++; streamP->at < end; streamP->at++ )
    {
        if( textP[streamP->at] == '\'' )
        {
            if( textP[streamP->at + 1] != '\'' )
            {
                break;
            }
            streamP->at++;
        }
        copyP[length++] = textP[streamP->at];
    }
    if( streamP->at == end )
    {
        reportError(compP, tokenP->pos, "the string has no closing apostrophe on its line");
        length = 0;
        compP->isRecovering = true;
    }
    else
    {
        streamP->at++;
    }
    tokenP->code = LEX_STRING;
    tokenP->textP = copyP;
    tokenP->length = length;
}

// Reads a decimal number.
static void
readNumber(Compiler *compP, Stream *streamP, Token *tokenP)
{
const char *textP;
long value;

    textP = streamP->fileP->textP;
    value = 0;
    for( ; isdigit((unsigned char)textP[streamP->at]); streamP->at++ )
    {
        if( value <= MAX_SIGNED )
        {
            value = (value * 10) + (textP[streamP->at] - '0');
        }
    }
    if( value > MAX_SIGNED )
    {
        reportError(compP, tokenP->pos, "the number is too large, the largest is %d", MAX_SIGNED);
        value = MAX_SIGNED;
    }
    tokenP->code = LEX_NUMBER;
    tokenP->value = (int)value;
}

// Reads the next lexeme of a file, which is LEX_END at its end.
static void
readLexeme(Compiler *compP, Stream *streamP, Token *tokenP)
{
static const char punctuation[] = ".^*/+-=()<>[],;:%";
const char *textP;
int c;

    memset(tokenP, 0, sizeof(Token));
    textP = streamP->fileP->textP;
    for( ; ; )
    {
        skipBlanks(compP, streamP);
        tokenP->pos = streamPos(streamP);
        if( streamP->at >= streamP->fileP->length )
        {
            tokenP->code = LEX_END;
            return;
        }
        c = (unsigned char)textP[streamP->at];
        if( isdigit(c) )
        {
            readNumber(compP, streamP, tokenP);
            return;
        }
        if( isNameChar(c) || ((c == '%') && isalpha((unsigned char)textP[streamP->at + 1])) )
        {
            readName(compP, streamP, tokenP);
            return;
        }
        if( c == '\'' )
        {
            readString(compP, streamP, tokenP);
            return;
        }
        streamP->at++;
        if( strchr(punctuation, c) )
        {
            tokenP->code = c;
            return;
        }
        compP->isRecovering = true;
        if( isprint(c) )
        {
            reportError(compP, tokenP->pos, "the character '%c' has no meaning here", c);
        }
        else
        {
            reportError(compP, tokenP->pos, "the character with code %d has no meaning here", c);
        }
    }
}

// Reads the next lexeme of one stream, which is LEX_END at its end.
// A formal is left as it is.
void
lexReadStream(Compiler *compP, Stream *streamP, Token *tokenP)
{
    if( streamP->fileP )
    {
        readLexeme(compP, streamP, tokenP);
        return;
    }
    *tokenP = streamP->tokensP[streamP->at];
    if( tokenP->code != LEX_END )
    {
        streamP->at++;
    }
    if( streamP->pos.fileP )
    {
        tokenP->pos = streamP->pos;
    }
    // Lexemes that are parsed again were expanded when they were kept.
    tokenP->isQuoted = tokenP->isQuoted || streamP->isWall;
    if( streamP->callP )
    {
        tokenP->pos.useP = &streamP->callP->use;
    }
}

// Reads the next lexeme without expanding it, except that a formal is replaced by its actual.
// The lexeme is LEX_END at the end of the last file, or of a stream that is not to be passed.
void
lexRead(Compiler *compP, Token *tokenP)
{
Stream *streamP;

    for( ; ; )
    {
        streamP = compP->lexer.streamP;
        lexReadStream(compP, streamP, tokenP);
        if( tokenP->code == LEX_FORMAL )
        {
            pushActual(compP, streamP->callP, tokenP->value);
            continue;
        }
        if( tokenP->code != LEX_END )
        {
            return;
        }
        if( streamP->ifs )
        {
            reportError(compP, streamP->ifPos, "the %%IF has no %%FI in this %s", streamP->fileP?"file":"macro");
            streamP->ifs = 0;
        }
        if( streamP->callP && endIteration(streamP, tokenP) )
        {
            return;
        }
        if( streamP->isWall || !streamP->belowP || (streamP == compP->lexer.holdP) )
        {
            return;
        }
        compP->lexer.streamP = streamP->belowP;
    }
}

// Makes the zero that ends a %ASCIZ string one of its characters, for a use of the
// characters.
void
makeAscii(Compiler *compP, Token *tokenP)
{
char *copyP;

    if( tokenP->stringKind == STRING_ASCIZ )
    {
        copyP = arenaAlloc(&compP->arena, tokenP->length + 2);
        memcpy(copyP, tokenP->textP, tokenP->length);
        tokenP->textP = copyP;
        tokenP->length++;
    }
    tokenP->stringKind = STRING_PLAIN;
}

// Returns true after reading the string that a word such as %O needs.
// It returns false after printing an error if there is none, with the word made a 0.
// If the macro that the word is in was ended, the word is made LEX_NOTHING.
static bool
readOperand(Compiler *compP, Token *tokenP)
{
Token word;

    word = *tokenP;
    lexNext(compP, tokenP);
    if( (tokenP->code == LEX_STRING) && (tokenP->stringKind != STRING_FIODEC) && (tokenP->stringKind != STRING_RAD50) )
    {
        makeAscii(compP, tokenP);
        return( true );
    }
    if( tokenP->code == LEX_NOTHING )
    {
        return( false );
    }
    lexUnread(compP, tokenP);
    reportError(compP, word.pos, "'%s' needs a string after it", word.nameP);
    compP->isRecovering = true;
    *tokenP = newToken(LEX_NUMBER, word.pos);
    return( false );
}

// Converts a string of digits to a number.
// Returns false after reporting a string that is not a number, with the result made 0.
static bool
convertDigits(Compiler *compP, Token *tokenP, const char *nameP, int radix)
{
const char *textP;
size_t i;
long value;
long limit;
int digit;
bool isGood;

    textP = tokenP->textP;
    i = ((*textP == '-') || (*textP == '+'))?1:0;
    tokenP->isNegative = (*textP == '-');
    isGood = (i < tokenP->length);
    value = 0;
    for( ; isGood && (i < tokenP->length); i++ )
    {
        digit = toupper((unsigned char)textP[i]);
        digit = isdigit(digit)?(digit - '0'):(isalpha(digit)?((digit - 'A') + 10):radix);
        isGood = (digit < radix);
        if( value <= WORD_MASK )
        {
            value = (value * radix) + digit;
        }
    }
    // A number in another radix than ten can be any 18 bits.
    limit = ((radix == 10) || tokenP->isNegative)?MAX_SIGNED:WORD_MASK;
    if( !isGood )
    {
        reportError(compP, tokenP->pos, "'%s' is not a number for %s", textP, nameP);
        value = 0;
    }
    else if( value > limit )
    {
        reportError(compP, tokenP->pos, "the number '%s' does not fit in 18 bits", textP);
        value = 0;
        isGood = false;
    }
    tokenP->isNegative = tokenP->isNegative && (value != 0);
    tokenP->code = LEX_NUMBER;
    tokenP->value = (int)(tokenP->isNegative?(~value & WORD_MASK):value);
    return( isGood );
}

// Converts a string of decimal digits to a number, for the function of this name.
// Returns false after reporting a string that is not a number.
bool
readDecimal(Compiler *compP, Token *tokenP, const char *nameP)
{
    return( convertDigits(compP, tokenP, nameP, 10) );
}

// Converts a radix word and its string to a number.
static void
convertNumber(Compiler *compP, Token *tokenP, int radix)
{
const char *nameP;

    nameP = tokenP->nameP;
    if( readOperand(compP, tokenP) )
    {
        convertDigits(compP, tokenP, nameP, radix);
    }
}

// Converts a type word and its string to one string.
static void
convertString(Compiler *compP, Token *tokenP, StringKind kind)
{
    if( ((kind == STRING_FIODEC) || (kind == STRING_RAD50)) && compP->scopeP->isCommon )
    {
        reportWarning(compP, tokenP->pos, "'%s' is only in BLISS-18, and the LANGUAGE here is COMMON", tokenP->nameP);
    }
    if( readOperand(compP, tokenP) )
    {
        tokenP->stringKind = kind;
    }
}

// Converts %C and its string to a number.
static void
convertCharacter(Compiler *compP, Token *tokenP)
{
    if( !readOperand(compP, tokenP) )
    {
        return;
    }
    if( tokenP->length != 1 )
    {
        reportError(compP, tokenP->pos, "%%C needs exactly one character");
    }
    tokenP->code = LEX_NUMBER;
    tokenP->value = tokenP->length?(unsigned char)*tokenP->textP:0;
}

// Reports a word that this compiler does not support, and reads the string after it.
static void
refuseString(Compiler *compP, Token *tokenP, const char *reasonP)
{
SourcePos pos;

    pos = tokenP->pos;
    reportError(compP, pos, "'%s' %s", tokenP->nameP, reasonP);
    if( readOperand(compP, tokenP) )
    {
        *tokenP = newToken(LEX_NUMBER, pos);
    }
}

// Expands a word that begins with a percent sign.
// The lexeme is replaced by the result, if that is one lexeme.
LexResult
lexPercent(Compiler *compP, Token *tokenP)
{
    switch( tokenP->code )
    {
    case PC_B:
        convertNumber(compP, tokenP, 2);
        break;
    case PC_O:
        convertNumber(compP, tokenP, 8);
        break;
    case PC_DECIMAL:
        convertNumber(compP, tokenP, 10);
        break;
    case PC_X:
        convertNumber(compP, tokenP, 16);
        break;
    case PC_C:
        convertCharacter(compP, tokenP);
        break;
    case PC_ASCII:
        convertString(compP, tokenP, STRING_ASCII);
        break;
    case PC_ASCIZ:
        convertString(compP, tokenP, STRING_ASCIZ);
        break;
    case PC_FIODEC:
        convertString(compP, tokenP, STRING_FIODEC);
        break;
    case PC_RAD50_18:
        convertString(compP, tokenP, STRING_RAD50);
        break;
    case PC_SIXBIT:
        refuseString(compP, tokenP, "is not in BLISS-18, which has %FIODEC in its place");
        break;
    case PC_RAD50_10:
    case PC_RAD50_11:
        refuseString(compP, tokenP, "is not in BLISS-18, which has %RAD50_18 in its place");
        break;
    case PC_ASCIC:
        refuseString(compP, tokenP, "is only in BLISS-16 and BLISS-32");
        break;
    case PC_P:
        refuseString(compP, tokenP, "is only in BLISS-32");
        break;
    case PC_ASCID:
        refuseString(compP, tokenP, "is not in BLISS-18, which has no string descriptors");
        break;
    case PC_D:
    case PC_E:
    case PC_G:
    case PC_H:
        refuseString(compP, tokenP, "is not in BLISS-18, which has no floating point");
        break;
    case PC_BPVAL:
        *tokenP = newToken(LEX_NUMBER, tokenP->pos);
        tokenP->value = BITS_PER_VALUE;
        break;
    case PC_BPUNIT:
        *tokenP = newToken(LEX_NUMBER, tokenP->pos);
        tokenP->value = BITS_PER_UNIT;
        break;
    case PC_BPADDR:
        *tokenP = newToken(LEX_NUMBER, tokenP->pos);
        tokenP->value = BITS_PER_ADDRESS;
        break;
    case PC_UPVAL:
        *tokenP = newToken(LEX_NUMBER, tokenP->pos);
        tokenP->value = UNITS_PER_VALUE;
        break;
    case PC_REF:
        break;
    default:
        return( expandFunction(compP, tokenP) );
    }
    return( (tokenP->code == LEX_NOTHING)?RESULT_CUT:RESULT_LEXEME );
}

// Notes a lexeme for the default punctuation of a macro after it.
void
lexNote(Compiler *compP, int code)
{
LexContext *contextP;

    contextP = &compP->lexer.context;
    contextP->isRepeat = (code == KW_REP) || (contextP->isRepeat && (contextP->last != KW_OF));
    contextP->beforeLast = contextP->last;
    contextP->last = code;
}

// Reads the next lexeme after expanding what is in front of it.
// The lexeme is LEX_NOTHING if the expansion ended the macro being read.
void
lexNext(Compiler *compP, Token *tokenP)
{
const Symbol *symbolP;
LexResult result;

    do
    {
        lexRead(compP, tokenP);
        result = RESULT_LEXEME;
        if( tokenP->code == LEX_UNKNOWN )
        {
            reportError(compP, tokenP->pos, "'%s' is not a BLISS-18 word", tokenP->nameP);
            *tokenP = newToken(LEX_NUMBER, tokenP->pos);
        }
        if( tokenP->isQuoted )
        {
            break;
        }
        if( tokenP->code == LEX_NAME )
        {
            symbolP = findTokenSymbol(compP, tokenP);
            if( symbolP && (symbolP->kind == SYM_MACRO) )
            {
                result = callMacro(compP, tokenP, symbolP->macroP);
            }
        }
        else if( isPercentWord(tokenP->code) )
        {
            result = lexPercent(compP, tokenP);
        }
    } while( result == RESULT_NONE );
    if( result == RESULT_CUT )
    {
        *tokenP = newToken(LEX_NOTHING, tokenP->pos);
        return;
    }
    lexNote(compP, tokenP->code);
}

// Makes kept lexemes the source and the first of them current, and saves where the lexer was.
// The lexemes keep their places, or all get the place pos if that has a file.
void
lexReplay(Compiler *compP, const Token *tokensP, SourcePos pos, LexState *savedP)
{
Lexer *lexP;
Stream *streamP;

    lexP = &compP->lexer;
    savedP->token = lexP->token;
    savedP->lastPos = lexP->lastPos;
    savedP->parens = lexP->parens;
    savedP->streamP = lexP->streamP;
    savedP->holdP = lexP->holdP;
    savedP->context = lexP->context;
    streamP = arenaAlloc(&compP->arena, sizeof(Stream));
    streamP->tokensP = tokensP;
    streamP->pos = pos;
    streamP->isWall = true;
    lexP->streamP = streamP;
    lexAdvance(compP);
}

// Takes the lexer back to where it was before lexReplay().
void
lexRestore(Compiler *compP, const LexState *savedP)
{
    compP->lexer.token = savedP->token;
    compP->lexer.lastPos = savedP->lastPos;
    compP->lexer.parens = savedP->parens;
    compP->lexer.streamP = savedP->streamP;
    compP->lexer.holdP = savedP->holdP;
    compP->lexer.context = savedP->context;
}

// Makes a lexeme the current one.
void
lexSetToken(Compiler *compP, const Token *tokenP)
{
    compP->lexer.token = *tokenP;
    compP->lexer.token.isQuoted = false;
    if( tokenP->code == '(' )
    {
        compP->lexer.parens++;
    }
    else if( tokenP->code == ')' )
    {
        compP->lexer.parens--;
    }
}

// Makes the next lexeme the current one, with macros and lexical functions expanded.
// A word that takes a string becomes one lexeme with the string.
// %UNQUOTE only says what a name is bound to here, so a macro after it is still expanded.
void
lexAdvance(Compiler *compP)
{
Token token;
LexContext context;
bool isCall;

    compP->lexer.lastPos = compP->lexer.token.pos;
    do
    {
        context = compP->lexer.context;
        lexNext(compP, &token);
        isCall = (token.code == LEX_NAME) && token.symbolP && (token.symbolP->kind == SYM_MACRO);
        if( isCall )
        {
            compP->lexer.context = context;
            callMacro(compP, &token, token.symbolP->macroP);
        }
    } while( isCall || (token.code == LEX_NOTHING) );
    lexSetToken(compP, &token);
}

// Returns true if a lexeme code is a word that begins with a percent sign.
bool
isPercentWord(int code)
{
    return( code >= PC_ALLOCATION );
}

// Returns a reserved word's text, or NULL if the code is of something else.
const char *
lexWord(int code)
{
size_t i;

    for( i = 0; i < (sizeof(gReservedWords) / sizeof(gReservedWords[0])); i++ )
    {
        if( gReservedWords[i].code == code )
        {
            return( gReservedWords[i].textP );
        }
    }
    return( NULL );
}

// Returns a lexeme code as a message shows it.
const char *
lexCodeText(Compiler *compP, int code)
{
    switch( code )
    {
    case LEX_END:
        return( compP->lexer.endTextP );
    case LEX_NAME:
        return( "a name" );
    case LEX_NUMBER:
        return( "a number" );
    case LEX_STRING:
        return( "a string" );
    case LEX_UNKNOWN:
        return( "an unknown word" );
    default:
        break;
    }
    if( code < LEX_NAME )
    {
        return( arenaPrint(&compP->arena, "'%c'", code) );
    }
    return( arenaPrint(&compP->arena, "'%s'", lexWord(code)) );
}

// Returns the current lexeme as a message shows it.
const char *
lexTokenText(Compiler *compP)
{
    if( compP->lexer.token.code == LEX_NAME )
    {
        return( arenaPrint(&compP->arena, "'%s'", compP->lexer.token.nameP) );
    }
    return( lexCodeText(compP, compP->lexer.token.code) );
}
