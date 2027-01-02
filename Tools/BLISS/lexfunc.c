// lexfunc.c - the lexical functions and %IF.
// The parameters of a function are collected as a macro's are, with everything in them
// expanded.
// A parameter that is an expression is then parsed from its kept lexemes, so the parser cannot
// run past its end.
// What a function gives is one lexeme, or a stream that the lexer reads next.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bliss.h"
#include "constant.h"
#include "declare.h"
#include "lexfunc.h"
#include "macro.h"
#include "parse.h"
#include "structure.h"
#include "symbols.h"

// A call of a function with its parameters read.
typedef struct FunctionCall
{
    Token word;
    Parameters parameters;
} FunctionCall;

// What a function gives when it is used wrongly.
typedef enum FunctionValue
{
    GIVES_NUMBER,
    GIVES_STRING,
    GIVES_NAME,
    GIVES_NOTHING
} FunctionValue;

typedef struct FunctionForm
{
    int code;
    int least;                      // parameters
    int most;                       // or -1 for any number
    FunctionValue value;
} FunctionForm;

static const FunctionForm gForms[] =
{
    { PC_ALLOCATION, 1, 1, GIVES_NUMBER }, { PC_ASSIGN, 2, 2, GIVES_NOTHING }, { PC_BLISS, 1, 1, GIVES_NUMBER },
    { PC_CHAR, 1, -1, GIVES_STRING }, { PC_CHARCOUNT, 0, -1, GIVES_NUMBER }, { PC_CTCE, 1, -1, GIVES_NUMBER },
    { PC_DECLARED, 1, 1, GIVES_NUMBER }, { PC_ERROR, 0, -1, GIVES_NOTHING },
    { PC_ERRORMACRO, 0, -1, GIVES_NOTHING }, { PC_EXACTSTRING, 2, -1, GIVES_STRING },
    { PC_EXPLODE, 0, -1, GIVES_STRING }, { PC_FIELDEXPAND, 1, 2, GIVES_NUMBER },
    { PC_IDENTICAL, 2, 2, GIVES_NUMBER }, { PC_INFORM, 0, -1, GIVES_NOTHING }, { PC_ISSTRING, 1, -1, GIVES_NUMBER },
    { PC_LTCE, 1, -1, GIVES_NUMBER }, { PC_MESSAGE, 0, -1, GIVES_NOTHING }, { PC_NAME, 1, -1, GIVES_NAME },
    { PC_NBITS, 1, -1, GIVES_NUMBER }, { PC_NBITSU, 1, -1, GIVES_NUMBER }, { PC_NULL, 0, -1, GIVES_NUMBER },
    { PC_NUMBER, 1, 1, GIVES_NUMBER }, { PC_PRINT, 0, -1, GIVES_NOTHING }, { PC_QUOTENAME, 1, -1, GIVES_NAME },
    { PC_REMOVE, 0, 1, GIVES_NOTHING }, { PC_REQUIRE, 1, -1, GIVES_NOTHING }, { PC_SIZE, 1, 1, GIVES_NUMBER },
    { PC_STRING, 0, -1, GIVES_STRING }, { PC_SWITCHES, 1, -1, GIVES_NUMBER }, { PC_WARN, 0, -1, GIVES_NOTHING }
};

// What a module and a routine had before a parameter was parsed only to look at it.
typedef struct Snapshot
{
    Object **lastDataPP;
    Object **lastExternalPP;
    Routine **lastRoutinePP;
    GlobalName **lastGlobalPP;
    Object **lastLocalPP;
} Snapshot;

// Gives a number.
static LexResult
giveNumber(Token *tokenP, int number)
{
    *tokenP = newToken(LEX_NUMBER, tokenP->pos);
    tokenP->value = signedBits(number);
    tokenP->isNegative = (number < 0);
    return( RESULT_LEXEME );
}

// Gives the value of a constant.
static LexResult
giveConstant(Token *tokenP, const Node *nodeP)
{
    *tokenP = newToken(LEX_NUMBER, tokenP->pos);
    tokenP->value = nodeP->value;
    tokenP->isNegative = nodeP->isNegative;
    return( RESULT_LEXEME );
}

// Gives a string.
static LexResult
giveString(Token *tokenP, const char *textP, size_t length)
{
    *tokenP = newToken(LEX_STRING, tokenP->pos);
    tokenP->textP = textP;
    tokenP->length = length;
    return( RESULT_LEXEME );
}

// Gives a value that causes no more errors, for a function that was used wrongly.
// No value can stand for a name, so the text that needed the name is skipped.
static LexResult
giveDefault(Compiler *compP, Token *tokenP, FunctionValue value)
{
    compP->isRecovering = compP->isRecovering || (value == GIVES_NAME);
    if( value == GIVES_NOTHING )
    {
        return( RESULT_NONE );
    }
    return( (value == GIVES_STRING)?giveString(tokenP, "", 0):giveNumber(tokenP, 0) );
}

// Adds the characters of one parameter to a text, as %STRING does.
// DEC's BLISS Language Reference Manual, section 15.5.2.1, has the rules.
// Returns false after reporting a parameter that has none.
static bool
addText(Compiler *compP, const Token *wordP, const Token *tokensP, char **textPP, size_t *capacityP, size_t *lengthP)
{
Token token;
char number[16];
const char *textP;
size_t length;

    token = tokensP[0];
    if( token.code == LEX_END )
    {
        return( true );
    }
    if( (tokensP[1].code != LEX_END) || ((token.code != LEX_NAME) && (token.code != LEX_NUMBER)
        && ((token.code != LEX_STRING) || (token.stringKind == STRING_FIODEC) || (token.stringKind == STRING_RAD50))) )
    {
        token = (tokensP[1].code != LEX_END)?tokensP[1]:token;
        reportError(compP, token.pos, "each parameter of '%s' is a string, a number, a name or nothing", wordP->nameP);
        return( false );
    }
    if( token.code == LEX_STRING )
    {
        makeAscii(compP, &token);
        textP = token.textP;
        length = token.length;
    }
    else if( token.code == LEX_NUMBER )
    {
        length = (size_t)snprintf(number, sizeof(number), "%d", signedValue(token.value));
        textP = number;
    }
    else
    {
        textP = token.nameP;
        length = strlen(textP);
    }
    *textPP = growArray(*textPP, capacityP, *lengthP + length + 1, 1);
    memcpy(*textPP + *lengthP, textP, length);
    *lengthP += length;
    return( true );
}

// Returns the string that %STRING makes of the parameters from first on, with a zero after
// it, and stores its length.
// Returns NULL after reporting a parameter that cannot be in one.
static const char *
joinText(Compiler *compP, const FunctionCall *callP, int first, size_t *lengthP)
{
char *textP;
const char *keptP;
size_t capacity;
int i;
bool isGood;

    textP = NULL;
    capacity = 0;
    *lengthP = 0;
    isGood = true;
    for( i = first; isGood && (i < callP->parameters.count); i++ )
    {
        isGood = addText(compP, &callP->word, callP->parameters.listsPP[i], &textP, &capacity, lengthP);
    }
    keptP = isGood?arenaText(&compP->arena, textP?textP:"", *lengthP):NULL;
    free(textP);
    return( keptP );
}

// Returns the value of an expression that is kept as lexemes.
// A syntax error in the expression does not affect the text around the function.
static Node *
evaluate(Compiler *compP, const Token *tokensP)
{
LexState lexState;
SourcePos noPlace = { 0 };
const char *endTextP;
Node *nodeP;
int parens;
bool wasRecovering;

    wasRecovering = compP->isRecovering;
    parens = compP->parens;
    endTextP = compP->lexer.endTextP;
    compP->isRecovering = false;
    compP->lexer.endTextP = "the end of the expression";
    lexReplay(compP, tokensP, noPlace, &lexState);
    compP->parens = compP->lexer.parens;
    nodeP = parseValue(compP);
    if( compP->lexer.token.code != LEX_END )
    {
        syntaxError(compP, "an operator or the end of the expression");
    }
    if( compP->isRecovering )
    {
        nodeP = makeConstant(compP, tokensP->pos, 0);
    }
    lexRestore(compP, &lexState);
    compP->lexer.endTextP = endTextP;
    compP->parens = parens;
    compP->isRecovering = wasRecovering;
    return( nodeP );
}

// Returns the value of an expression that must be a compile-time constant.
// Returns NULL after reporting one that is not.
static Node *
evaluateConstant(Compiler *compP, const Token *tokensP)
{
Node *nodeP;
int errors;

    errors = compP->diag.errors;
    nodeP = evaluate(compP, tokensP);
    if( !isConstant(nodeP) && (errors == compP->diag.errors) )
    {
        reportError(compP, tokensP->pos, "this expression must be a compile-time constant");
    }
    return( (errors == compP->diag.errors)?nodeP:NULL );
}

// Stores the value of an expression that must be a compile-time constant, as a signed
// number.
// Returns false after reporting one that is not, with the number made 0.
static bool
evaluateNumber(Compiler *compP, const Token *tokensP, int *numberP)
{
const Node *nodeP;

    nodeP = evaluateConstant(compP, tokensP);
    *numberP = nodeP?signedValue(nodeP->value):0;
    return( nodeP != NULL );
}

// Notes what the module and the routine have.
static void
takeSnapshot(const Compiler *compP, Snapshot *snapshotP)
{
    snapshotP->lastDataPP = compP->moduleP->lastDataPP;
    snapshotP->lastExternalPP = compP->moduleP->lastExternalPP;
    snapshotP->lastRoutinePP = compP->moduleP->lastRoutinePP;
    snapshotP->lastGlobalPP = compP->moduleP->lastGlobalPP;
    snapshotP->lastLocalPP = compP->routineP?compP->routineP->lastLocalPP:NULL;
}

// Takes out what was added to the module and the routine after a snapshot.
static void
restoreSnapshot(Compiler *compP, const Snapshot *snapshotP)
{
Module *moduleP;

    moduleP = compP->moduleP;
    moduleP->lastDataPP = snapshotP->lastDataPP;
    *moduleP->lastDataPP = NULL;
    moduleP->lastExternalPP = snapshotP->lastExternalPP;
    *moduleP->lastExternalPP = NULL;
    moduleP->lastRoutinePP = snapshotP->lastRoutinePP;
    *moduleP->lastRoutinePP = NULL;
    moduleP->lastGlobalPP = snapshotP->lastGlobalPP;
    *moduleP->lastGlobalPP = NULL;
    if( compP->routineP )
    {
        compP->routineP->lastLocalPP = snapshotP->lastLocalPP;
        *compP->routineP->lastLocalPP = NULL;
    }
}

// Returns true if every parameter is an expression that is known when compiling, or when
// linking if isLink is set.
static bool
areConstant(Compiler *compP, const FunctionCall *callP, bool isLink)
{
Snapshot snapshot;
const Node *nodeP;
bool isGood;
int i;

    isGood = true;
    for( i = 0; i < callP->parameters.count; i++ )
    {
        takeSnapshot(compP, &snapshot);
        nodeP = evaluate(compP, callP->parameters.listsPP[i]);
        isGood = (isLink?isLinkTime(nodeP):isConstant(nodeP)) && isGood;
        restoreSnapshot(compP, &snapshot);
    }
    return( isGood );
}

// Returns true if every parameter is a string.
static bool
areStrings(const FunctionCall *callP)
{
const Token *tokensP;
int i;

    for( i = 0; i < callP->parameters.count; i++ )
    {
        tokensP = callP->parameters.listsPP[i];
        if( (tokensP[0].code != LEX_STRING) || (tokensP[1].code != LEX_END) )
        {
            return( false );
        }
    }
    return( true );
}

// Returns true if two parameters are the same lexemes.
static bool
areIdentical(const Token *leftP, const Token *rightP)
{
bool isSame;

    for( ; leftP->code == rightP->code; leftP++, rightP++ )
    {
        switch( leftP->code )
        {
        case LEX_END:
            return( true );
        case LEX_NAME:
            isSame = (leftP->nameP == rightP->nameP);
            break;
        case LEX_NUMBER:
            isSame = (leftP->value == rightP->value);
            break;
        case LEX_STRING:
            isSame = ((leftP->stringKind == STRING_ASCII)?STRING_PLAIN:leftP->stringKind)
                == ((rightP->stringKind == STRING_ASCII)?STRING_PLAIN:rightP->stringKind);
            isSame = isSame && (leftP->length == rightP->length) && !memcmp(leftP->textP, rightP->textP, leftP->length);
            break;
        default:
            isSame = true;
            break;
        }
        if( !isSame )
        {
            return( false );
        }
    }
    return( false );
}

// Returns true if every parameter is empty.
static bool
areEmpty(const FunctionCall *callP)
{
int i;

    for( i = 0; i < callP->parameters.count; i++ )
    {
        if( callP->parameters.listsPP[i]->code != LEX_END )
        {
            return( false );
        }
    }
    return( true );
}

// Returns the name that a parameter is, or NULL after reporting one that is not a name.
static const Token *
nameParameter(Compiler *compP, const FunctionCall *callP, int number)
{
const Token *tokensP;

    tokensP = callP->parameters.listsPP[number];
    if( (tokensP[0].code != LEX_NAME) || (tokensP[1].code != LEX_END) )
    {
        reportError(compP, tokensP->pos, "'%s' needs a name here", callP->word.nameP);
        return( NULL );
    }
    return( tokensP );
}

// Gives the largest number of bits that any parameter needs, by %NBITS or %NBITSU.
// The signed numbers of n bits reach equally far on both sides of 0.
static LexResult
countBits(Compiler *compP, const FunctionCall *callP, Token *tokenP, bool isSigned)
{
const Node *nodeP;
int number;
int bits;
int most;
int i;

    most = 0;
    for( i = 0; i < callP->parameters.count; i++ )
    {
        nodeP = evaluateConstant(compP, callP->parameters.listsPP[i]);
        number = nodeP?nodeP->value:0;
        if( isSigned )
        {
            number = abs(signedValue(number));
            for( bits = 1; number > ((1 << (bits - 1)) - 1); bits++ )
            {
            }
        }
        else
        {
            for( bits = 0; number > ((1 << bits) - 1); bits++ )
            {
            }
        }
        most = (bits > most)?bits:most;
    }
    return( giveNumber(tokenP, most) );
}

// Gives the words of a data segment.
static LexResult
giveAllocation(Compiler *compP, const FunctionCall *callP, Token *tokenP)
{
const Token *nameP;
const Symbol *symbolP;
Storage storage;

    if( !(nameP = nameParameter(compP, callP, 0)) )
    {
        return( giveNumber(tokenP, 1) );
    }
    symbolP = findTokenSymbol(compP, nameP);
    storage = (symbolP && symbolP->objectP)?symbolP->objectP->storage:STORE_EXTERNAL;
    if( !symbolP || (symbolP->kind != SYM_DATA) || (storage == STORE_EXTERNAL) || (storage == STORE_FORMAL) )
    {
        reportError(compP, nameP->pos, "'%s' is not data that is allocated here", nameP->nameP);
        return( giveNumber(tokenP, 1) );
    }
    return( giveNumber(tokenP, (symbolP->shapeP && !symbolP->shapeP->isRef)?symbolP->shapeP->words:1) );
}

// Gives the words that a structure attribute asks for.
static LexResult
giveSize(Compiler *compP, const FunctionCall *callP, Token *tokenP)
{
Shape shape;
LexState lexState;
SourcePos noPlace = { 0 };
const char *endTextP;
bool wasRecovering;

    memset(&shape, 0, sizeof(shape));
    wasRecovering = compP->isRecovering;
    endTextP = compP->lexer.endTextP;
    compP->isRecovering = false;
    compP->lexer.endTextP = "the end of the attribute";
    lexReplay(compP, callP->parameters.listsPP[0], noPlace, &lexState);
    parseShape(compP, &shape);
    if( compP->lexer.token.code != LEX_END )
    {
        syntaxError(compP, "the end of the attribute");
    }
    if( !compP->isRecovering && !shape.isRef && !shape.words )
    {
        reportError(compP, tokenP->pos, "the structure '%s' has no size here", shape.structureP->nameP);
    }
    lexRestore(compP, &lexState);
    compP->lexer.endTextP = endTextP;
    compP->isRecovering = wasRecovering;
    return( giveNumber(tokenP, (shape.isRef || !shape.words)?1:shape.words) );
}

// Gives the components of a field, or the one that the second parameter selects.
static LexResult
giveField(Compiler *compP, const FunctionCall *callP, Token *tokenP)
{
TokenList list = { 0 };
Token component;
Token comma;
const Token *nameP;
const Symbol *symbolP;
const Node *nodeP;
int number;
int i;

    nameP = nameParameter(compP, callP, 0);
    symbolP = nameP?findTokenSymbol(compP, nameP):NULL;
    if( !symbolP || (symbolP->kind != SYM_FIELD) )
    {
        if( nameP )
        {
            reportError(compP, nameP->pos, "'%s' is not a field", nameP->nameP);
        }
        return( giveNumber(tokenP, 0) );
    }
    number = -1;
    if( (callP->parameters.count == 2) && !evaluateNumber(compP, callP->parameters.listsPP[1], &number) )
    {
        return( giveNumber(tokenP, 0) );
    }
    comma = newToken(',', tokenP->pos);
    i = 0;
    for( nodeP = symbolP->valueP; nodeP; nodeP = nodeP->nextP )
    {
        component = *tokenP;
        giveConstant(&component, nodeP);
        if( (callP->parameters.count == 2) && (i == number) )
        {
            *tokenP = component;
            free(list.tokensP);
            return( RESULT_LEXEME );
        }
        if( i++ )
        {
            addToken(&list, &comma);
        }
        addToken(&list, &component);
    }
    if( callP->parameters.count == 2 )
    {
        free(list.tokensP);
        reportError(compP, tokenP->pos, "the field '%s' has components 0 to %d, and not %d", nameP->nameP, i - 1,
            number);
        return( giveNumber(tokenP, 0) );
    }
    lexPushTokens(compP, keepTokens(compP, &list, tokenP->pos), NULL);
    return( RESULT_NONE );
}

// Gives a compile-time name another value.
static LexResult
assignValue(Compiler *compP, const FunctionCall *callP, const Token *tokenP)
{
const Token *nameP;
Symbol *symbolP;
const Node *nodeP;

    nameP = nameParameter(compP, callP, 0);
    symbolP = nameP?findTokenSymbol(compP, nameP):NULL;
    nodeP = evaluateConstant(compP, callP->parameters.listsPP[1]);
    if( !symbolP || !symbolP->isCompileTime )
    {
        if( nameP && (!symbolP || (symbolP->kind != SYM_ERROR)) )
        {
            reportError(compP, nameP->pos, "%%ASSIGN needs the name of a COMPILETIME declaration, and '%s' is not one",
                nameP->nameP);
        }
    }
    else if( nodeP )
    {
        symbolP->valueP = copyNode(compP, tokenP->pos, nodeP);
    }
    return( RESULT_NONE );
}

// Gives the number that a string, a number or the name of a literal has.
static LexResult
giveValue(Compiler *compP, const FunctionCall *callP, Token *tokenP)
{
const Token *tokensP;
const Symbol *symbolP;
Token token;

    tokensP = callP->parameters.listsPP[0];
    token = tokensP[0];
    if( (token.code != LEX_END) && (tokensP[1].code == LEX_END) )
    {
        if( token.code == LEX_NUMBER )
        {
            *tokenP = token;
            return( RESULT_LEXEME );
        }
        if( (token.code == LEX_STRING) && (token.stringKind != STRING_FIODEC) && (token.stringKind != STRING_RAD50) )
        {
            makeAscii(compP, &token);
            readDecimal(compP, &token, tokenP->nameP);
            *tokenP = token;
            return( RESULT_LEXEME );
        }
        symbolP = (token.code == LEX_NAME)?findTokenSymbol(compP, &token):NULL;
        if( symbolP && (symbolP->kind == SYM_LITERAL) && isConstant(symbolP->valueP) )
        {
            return( giveConstant(tokenP, symbolP->valueP) );
        }
    }
    reportError(compP, token.pos, "%%NUMBER needs a string, a number or the name of a LITERAL of this module");
    return( giveNumber(tokenP, 0) );
}

// Gives 1 if every parameter names how a switch is set here, or 0.
static LexResult
giveSwitches(Compiler *compP, const FunctionCall *callP, Token *tokenP)
{
const Token *nameP;
bool isSet;
bool areSet;
int i;

    areSet = true;
    for( i = 0; i < callP->parameters.count; i++ )
    {
        if( !(nameP = nameParameter(compP, callP, i)) )
        {
            continue;
        }
        if( !findSwitch(compP, nameP->nameP, &isSet) )
        {
            reportError(compP, nameP->pos, "'%s' is not a switch that is on or off", nameP->nameP);
        }
        areSet = areSet && isSet;
    }
    return( giveNumber(tokenP, areSet) );
}

// Gives 1 if the language that a parameter names is this one, or 0.
static LexResult
giveLanguage(Compiler *compP, const FunctionCall *callP, Token *tokenP)
{
static const char *const languages[] = { "BLISS18", "BLISS16", "BLISS32", "BLISS36" };
const Token *nameP;
size_t i;

    if( !(nameP = nameParameter(compP, callP, 0)) )
    {
        return( giveNumber(tokenP, 0) );
    }
    for( i = 0; (i < (sizeof(languages) / sizeof(languages[0]))) && strcmp(nameP->nameP, languages[i]); i++ )
    {
    }
    if( i == (sizeof(languages) / sizeof(languages[0])) )
    {
        reportError(compP, nameP->pos, "'%s' is not BLISS16, BLISS18, BLISS32 or BLISS36", nameP->nameP);
    }
    return( giveNumber(tokenP, i == 0) );
}

// Gives 1 if a name has a declaration in the program here, or 0.
static LexResult
giveDeclared(Compiler *compP, const FunctionCall *callP, Token *tokenP)
{
const Token *nameP;
const Symbol *symbolP;
const Symbol *otherP;

    if( !(nameP = nameParameter(compP, callP, 0)) )
    {
        return( giveNumber(tokenP, 0) );
    }
    symbolP = findTokenSymbol(compP, nameP);
    if( symbolP )
    {
        // What the compiler declares is in the outermost scope.
        for( otherP = compP->predeclaredP->symbolsP; otherP && (otherP != symbolP); otherP = otherP->nextP )
        {
        }
        symbolP = otherP?NULL:symbolP;
    }
    return( giveNumber(tokenP, symbolP && (symbolP->kind != SYM_UNDECLARED) && (symbolP->kind != SYM_ERROR)) );
}

// Gives the characters that the parameters are the codes of.
static LexResult
giveCharacters(Compiler *compP, const FunctionCall *callP, Token *tokenP)
{
char *textP;
int code;
int i;

    textP = arenaAlloc(&compP->arena, (size_t)callP->parameters.count + 1);
    for( i = 0; i < callP->parameters.count; i++ )
    {
        if( evaluateNumber(compP, callP->parameters.listsPP[i], &code) && ((code < 0) || (code > 255)) )
        {
            reportError(compP, callP->parameters.listsPP[i]->pos, "a character's code is from 0 to 255, not %d", code);
            code = 0;
        }
        textP[i] = (char)code;
    }
    return( giveString(tokenP, textP, (size_t)callP->parameters.count) );
}

// Gives a string made longer or shorter, for %EXACTSTRING.
static LexResult
giveExact(Compiler *compP, const FunctionCall *callP, Token *tokenP)
{
const char *textP;
char *copyP;
size_t length;
int wanted;
int fill;

    if( evaluateNumber(compP, callP->parameters.listsPP[0], &wanted) && (wanted < 0) )
    {
        reportError(compP, callP->parameters.listsPP[0]->pos, "a string cannot have %d characters", wanted);
        wanted = 0;
    }
    if( evaluateNumber(compP, callP->parameters.listsPP[1], &fill) && ((fill < 0) || (fill > 255)) )
    {
        reportError(compP, callP->parameters.listsPP[1]->pos, "a character's code is from 0 to 255, not %d", fill);
        fill = 0;
    }
    if( !(textP = joinText(compP, callP, 2, &length)) )
    {
        return( giveString(tokenP, "", 0) );
    }
    copyP = arenaAlloc(&compP->arena, (size_t)wanted + 1);
    memset(copyP, fill, (size_t)wanted);
    memcpy(copyP, textP, (length < (size_t)wanted)?length:(size_t)wanted);
    return( giveString(tokenP, copyP, (size_t)wanted) );
}

// Gives each character of a string as a separate string, with commas between them.
static LexResult
explode(Compiler *compP, const char *textP, size_t length, Token *tokenP)
{
TokenList list = { 0 };
Token comma;
Token character;
size_t i;

    comma = newToken(',', tokenP->pos);
    character = *tokenP;
    for( i = 0; i < length; i++ )
    {
        if( i )
        {
            addToken(&list, &comma);
        }
        giveString(&character, arenaText(&compP->arena, textP + i, 1), 1);
        addToken(&list, &character);
    }
    if( !length )
    {
        return( giveString(tokenP, "", 0) );
    }
    lexPushTokens(compP, keepTokens(compP, &list, tokenP->pos), NULL);
    return( RESULT_NONE );
}

// Gives a parameter without the brackets around all of it, if it has them.
static LexResult
removeBrackets(Compiler *compP, const FunctionCall *callP, const Token *tokenP)
{
TokenList list = { 0 };
const Token *tokensP;
int depth;
int last;
int i;

    if( !callP->parameters.count )
    {
        return( RESULT_NONE );
    }
    tokensP = callP->parameters.listsPP[0];
    last = -1;
    depth = 0;
    for( i = 0; tokensP[i].code != LEX_END; i++ )
    {
        if( (tokensP[i].code == '(') || (tokensP[i].code == '[') || (tokensP[i].code == '<') )
        {
            depth++;
        }
        else if( (tokensP[i].code == ')') || (tokensP[i].code == ']') || (tokensP[i].code == '>') )
        {
            depth--;
        }
        // The first bracket is closed where the depth first returns to 0.
        last = ((depth == 0) && (last < 0))?i:last;
    }
    if( (last > 0) && (last == (i - 1)) )
    {
        for( i = 1; i < last; i++ )
        {
            addToken(&list, &tokensP[i]);
        }
        tokensP = keepTokens(compP, &list, tokenP->pos);
    }
    lexPushTokens(compP, tokensP, NULL);
    return( RESULT_NONE );
}

// Gives a name made of a string.
// The name keeps its small letters, and is then not the same name as the one in capitals.
static LexResult
giveName(Compiler *compP, const FunctionCall *callP, const char *textP, size_t length, Token *tokenP)
{
TokenList list = { 0 };
Token name;
size_t i;

    for( i = 0; (i < length) && isprint((unsigned char)textP[i]); i++ )
    {
    }
    if( (length == 0) || (i < length) )
    {
        reportError(compP, tokenP->pos, "'%s' needs printing characters for the name, at least one", tokenP->nameP);
        return( giveDefault(compP, tokenP, GIVES_NAME) );
    }
    if( length > MAX_NAME )
    {
        reportError(compP, tokenP->pos, "the name '%s' has more than %d characters", textP, MAX_NAME);
    }
    name = newToken(LEX_NAME, tokenP->pos);
    name.nameP = lexIntern(compP, textP);
    if( callP->word.code == PC_QUOTENAME )
    {
        name.isQuoted = true;
        *tokenP = name;
        return( RESULT_LEXEME );
    }
    // The name is read again, since it can be a macro.
    addToken(&list, &name);
    lexPushTokens(compP, keepTokens(compP, &list, name.pos), NULL);
    return( RESULT_NONE );
}

// Runs a function whose parameters are made into one string.
static LexResult
useText(Compiler *compP, const FunctionCall *callP, Token *tokenP, FunctionValue value)
{
const char *textP;
size_t length;
SourcePos pos;

    if( !(textP = joinText(compP, callP, 0, &length)) )
    {
        return( giveDefault(compP, tokenP, value) );
    }
    // A message from a macro's body is placed at the call, for the user of the macro.
    pos = outermostPos(tokenP->pos);
    switch( callP->word.code )
    {
    case PC_STRING:
        return( giveString(tokenP, textP, length) );
    case PC_CHARCOUNT:
        return( giveNumber(tokenP, (int)length) );
    case PC_EXPLODE:
        return( explode(compP, textP, length, tokenP) );
    case PC_NAME:
    case PC_QUOTENAME:
        return( giveName(compP, callP, textP, length, tokenP) );
    case PC_ERROR:
        reportError(compP, pos, "%s", textP);
        return( RESULT_NONE );
    case PC_ERRORMACRO:
        reportError(compP, pos, "%s", textP);
        return( leaveAllMacros(compP) );
    case PC_WARN:
        reportWarning(compP, pos, "%s", textP);
        return( RESULT_NONE );
    case PC_INFORM:
        reportNote(compP, pos, "%s", textP);
        return( RESULT_NONE );
    case PC_MESSAGE:
        fprintf(stderr, "%s\n", textP);
        return( RESULT_NONE );
    case PC_REQUIRE:
        lexRequire(compP, tokenP->pos, textP);
        return( RESULT_NONE );
    default:
        // %PRINT is for a listing, and bliss makes none.
        return( RESULT_NONE );
    }
}

// Runs a function whose parameters have been read.
static LexResult
callFunction(Compiler *compP, const FunctionCall *callP, Token *tokenP, FunctionValue value)
{
    switch( callP->word.code )
    {
    case PC_ALLOCATION:
        return( giveAllocation(compP, callP, tokenP) );
    case PC_ASSIGN:
        return( assignValue(compP, callP, tokenP) );
    case PC_BLISS:
        return( giveLanguage(compP, callP, tokenP) );
    case PC_CHAR:
        return( giveCharacters(compP, callP, tokenP) );
    case PC_CTCE:
        return( giveNumber(tokenP, areConstant(compP, callP, false)) );
    case PC_LTCE:
        return( giveNumber(tokenP, areConstant(compP, callP, true)) );
    case PC_DECLARED:
        return( giveDeclared(compP, callP, tokenP) );
    case PC_EXACTSTRING:
        return( giveExact(compP, callP, tokenP) );
    case PC_FIELDEXPAND:
        return( giveField(compP, callP, tokenP) );
    case PC_IDENTICAL:
        return( giveNumber(tokenP, areIdentical(callP->parameters.listsPP[0], callP->parameters.listsPP[1])) );
    case PC_ISSTRING:
        return( giveNumber(tokenP, areStrings(callP)) );
    case PC_NBITS:
        return( countBits(compP, callP, tokenP, true) );
    case PC_NBITSU:
        return( countBits(compP, callP, tokenP, false) );
    case PC_NULL:
        return( giveNumber(tokenP, areEmpty(callP)) );
    case PC_NUMBER:
        return( giveValue(compP, callP, tokenP) );
    case PC_REMOVE:
        return( removeBrackets(compP, callP, tokenP) );
    case PC_SIZE:
        return( giveSize(compP, callP, tokenP) );
    case PC_SWITCHES:
        return( giveSwitches(compP, callP, tokenP) );
    default:
        return( useText(compP, callP, tokenP, value) );
    }
}

// Reads the parameters of a function and runs it.
static LexResult
expandCall(Compiler *compP, Token *tokenP, const FunctionForm *formP)
{
FunctionCall call;
LexContext context;
LexResult result;
Token opener;

    context = compP->lexer.context;
    call.word = *tokenP;
    lexNote(compP, LEX_NAME);
    lexNext(compP, &opener);
    if( opener.code == LEX_NOTHING )
    {
        return( RESULT_CUT );
    }
    if( opener.code != '(' )
    {
        lexUnread(compP, &opener);
        compP->lexer.context = context;
        reportError(compP, tokenP->pos, "'%s' needs its parameters in parentheses after it", tokenP->nameP);
        return( giveDefault(compP, tokenP, formP->value) );
    }
    result = readParameters(compP, tokenP, '(', &call.parameters);
    compP->lexer.context = context;
    if( result == RESULT_CUT )
    {
        return( RESULT_CUT );
    }
    if( result == RESULT_NONE )
    {
        return( giveDefault(compP, tokenP, formP->value) );
    }
    if( (call.parameters.count < formP->least) || ((formP->most >= 0) && (call.parameters.count > formP->most)) )
    {
        reportError(compP, tokenP->pos, "'%s' has %d parameters and needs %s%d", tokenP->nameP, call.parameters.count,
            (formP->least == formP->most)?"":((call.parameters.count < formP->least)?"at least ":"at most "),
            (call.parameters.count < formP->least)?formP->least:formP->most);
        return( giveDefault(compP, tokenP, formP->value) );
    }
    return( callFunction(compP, &call, tokenP, formP->value) );
}

// Skips a part of a %IF, up to its %FI or, if hasElse is set, its %ELSE.
// Nothing in the part is expanded, and all of the part must be in one stream.
// Returns true if the part ends at a %ELSE.
static bool
skipPart(Compiler *compP, Stream *streamP, SourcePos pos, bool hasElse)
{
Token token;
int depth;

    depth = 0;
    for( ; ; )
    {
        lexReadStream(compP, streamP, &token);
        switch( token.code )
        {
        case LEX_END:
            reportError(compP, pos, "the %%IF has no %%FI in this %s", streamP->fileP?"file":"macro");
            return( false );
        case PC_IF:
            depth++;
            break;
        case PC_ELSE:
            if( depth == 0 )
            {
                if( hasElse )
                {
                    return( true );
                }
                reportError(compP, token.pos, "the %%IF already has a %%ELSE");
            }
            break;
        case PC_FI:
            if( depth-- == 0 )
            {
                return( false );
            }
            break;
        default:
            break;
        }
    }
}

// Reads the lexemes of a %IF's test up to its %THEN.
static LexResult
readTest(Compiler *compP, SourcePos pos, const Token **testPP)
{
TokenList list = { 0 };
const Stream *startP;
Token token;
LexResult result;
int cuts;

    startP = compP->lexer.streamP;
    cuts = startP->cuts;
    for( result = RESULT_NONE; result == RESULT_NONE; )
    {
        lexNext(compP, &token);
        if( token.code == LEX_NOTHING )
        {
            result = (startP->cuts != cuts)?RESULT_CUT:RESULT_NONE;
        }
        else if( token.code == PC_THEN )
        {
            result = RESULT_LEXEME;
        }
        else if( (token.code == LEX_END) || (token.code == ';') || (token.code == KW_ELUDOM) )
        {
            lexUnread(compP, &token);
            reportError(compP, pos, "the %%IF has no %%THEN after its test");
            break;
        }
        else
        {
            addToken(&list, &token);
        }
    }
    *testPP = keepTokens(compP, &list, pos);
    return( result );
}

// Expands %IF, which leaves out the part that is not wanted.
// The wanted part is read like the text around the %IF, up to %ELSE or %FI.
static LexResult
expandIf(Compiler *compP, SourcePos pos)
{
LexContext context;
LexResult result;
Stream *streamP;
const Token *testP;
const Node *nodeP;

    context = compP->lexer.context;
    streamP = compP->lexer.streamP;
    result = readTest(compP, pos, &testP);
    compP->lexer.context = context;
    if( result != RESULT_LEXEME )
    {
        return( result );
    }
    if( compP->lexer.streamP != streamP )
    {
        reportError(compP, pos, "the %%IF and its %%THEN must be in one file, macro or parameter");
        return( RESULT_NONE );
    }
    nodeP = evaluateConstant(compP, testP);
    if( (nodeP && (nodeP->value & 1)) || skipPart(compP, streamP, pos, true) )
    {
        streamP->ifs++;
        streamP->ifPos = pos;
    }
    return( RESULT_NONE );
}

// Ends a part of a %IF that was wanted, at its %ELSE or %FI.
static LexResult
endPart(Compiler *compP, const Token *tokenP)
{
Stream *streamP;

    streamP = compP->lexer.streamP;
    if( !streamP->ifs )
    {
        reportError(compP, tokenP->pos, "'%s' has no %%IF before it here", tokenP->nameP);
        return( RESULT_NONE );
    }
    streamP->ifs--;
    if( tokenP->code == PC_ELSE )
    {
        skipPart(compP, streamP, streamP->ifPos, false);
    }
    return( RESULT_NONE );
}

// Expands a word for the lexemes of one language.
// Lexemes for another language are not checked, since they can have words that are wrong here.
static LexResult
expandLanguage(Compiler *compP, const Token *tokenP)
{
Parameters parameters;
LexContext context;
LexResult result;
Token token;
int depth;

    context = compP->lexer.context;
    lexNext(compP, &token);
    if( token.code == LEX_NOTHING )
    {
        return( RESULT_CUT );
    }
    if( (token.code != '(') && (token.code != '[') && (token.code != '<') )
    {
        lexUnread(compP, &token);
        reportError(compP, tokenP->pos, "'%s' needs its parameters in parentheses after it", tokenP->nameP);
        return( RESULT_NONE );
    }
    if( tokenP->code == PC_BLISS18 )
    {
        result = readParameters(compP, tokenP, token.code, &parameters);
        compP->lexer.context = context;
        if( result == RESULT_LEXEME )
        {
            pushList(compP, &parameters, 0, tokenP->pos);
            result = RESULT_NONE;
        }
        return( result );
    }
    for( depth = 1; depth; )
    {
        lexRead(compP, &token);
        if( (token.code == LEX_END) || (token.code == KW_ELUDOM) )
        {
            lexUnread(compP, &token);
            reportError(compP, tokenP->pos, "the parameters of '%s' have no ')' at their end", tokenP->nameP);
            compP->isRecovering = true;
            break;
        }
        depth += ((token.code == '(') || (token.code == '[') || (token.code == '<'))?1:0;
        depth -= ((token.code == ')') || (token.code == ']') || (token.code == '>'))?1:0;
    }
    compP->lexer.context = context;
    return( RESULT_NONE );
}

// Skips the string after a word that would head a listing.
static LexResult
expandTitle(Compiler *compP, const Token *tokenP)
{
LexContext context;
Token token;

    context = compP->lexer.context;
    lexNext(compP, &token);
    compP->lexer.context = context;
    if( token.code == LEX_NOTHING )
    {
        return( RESULT_CUT );
    }
    if( token.code != LEX_STRING )
    {
        lexUnread(compP, &token);
        reportError(compP, tokenP->pos, "'%s' needs a string after it", tokenP->nameP);
    }
    return( RESULT_NONE );
}

// Expands a function of the macro call that it is in.
static LexResult
expandMacroFunction(Compiler *compP, Token *tokenP)
{
const MacroCall *callP;

    if( !(callP = currentCall(compP)) )
    {
        reportError(compP, tokenP->pos, "'%s' is not in a macro", tokenP->nameP);
        return( giveDefault(compP, tokenP, (tokenP->code == PC_REMAINING)?GIVES_NOTHING:GIVES_NUMBER) );
    }
    switch( tokenP->code )
    {
    case PC_COUNT:
        return( giveNumber(tokenP, callP->count) );
    case PC_LENGTH:
        return( giveNumber(tokenP, callP->length) );
    default:
        return( pushRemaining(compP, callP, tokenP->pos) );
    }
}

// Expands a lexical function or %IF from its word on.
// The lexeme is replaced by the result, if that is one lexeme.
LexResult
expandFunction(Compiler *compP, Token *tokenP)
{
size_t i;

    switch( tokenP->code )
    {
    case PC_IF:
        return( expandIf(compP, tokenP->pos) );
    case PC_ELSE:
    case PC_FI:
        return( endPart(compP, tokenP) );
    case PC_THEN:
        return( RESULT_LEXEME );
    case PC_QUOTE:
        return( quoteNext(compP, tokenP) );
    case PC_UNQUOTE:
        return( bindNext(compP, tokenP, NULL) );
    case PC_EXPAND:
        // Outside a macro's body, what is after %EXPAND is expanded in any case.
        return( RESULT_NONE );
    case PC_COUNT:
    case PC_LENGTH:
    case PC_REMAINING:
        return( expandMacroFunction(compP, tokenP) );
    case PC_EXITITERATION:
        return( leaveIteration(compP, tokenP) );
    case PC_EXITMACRO:
        return( leaveMacro(compP, tokenP) );
    case PC_TITLE:
    case PC_SBTTL:
        return( expandTitle(compP, tokenP) );
    case PC_VARIANT:
        return( giveNumber(tokenP, compP->variant) );
    case PC_BLISS16:
    case PC_BLISS18:
    case PC_BLISS32:
    case PC_BLISS36:
        return( expandLanguage(compP, tokenP) );
    default:
        break;
    }
    for( i = 0; (i < (sizeof(gForms) / sizeof(gForms[0]))) && (gForms[i].code != tokenP->code); i++ )
    {
    }
    return( expandCall(compP, tokenP, &gForms[i]) );
}
