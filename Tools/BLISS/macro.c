// macro.c - the declarations of macros, and the expansion of calls.
// A macro's body is kept as lexemes, each formal in it as a number.
// A call puts the body on the lexer's stack of streams, and each actual is put there when
// its formal is read.
// An iterative macro's body stays there for all of its iterations.
//
// %REMAINING, %COUNT and %LENGTH are functions of the innermost call, and are not replaced
// before the body is read.
// If the body declares another macro, such a function in the inner body is therefore left
// for the inner macro.

#include <stdlib.h>
#include <string.h>

#include "bliss.h"
#include "declare.h"
#include "macro.h"
#include "parse.h"
#include "symbols.h"

#define MAX_CALLS 1000              // macros being expanded simultaneously

// Adds a lexeme to the end of a list.
void
addToken(TokenList *listP, const Token *tokenP)
{
    listP->tokensP = growArray(listP->tokensP, &listP->capacity, listP->count + 1, sizeof(Token));
    listP->tokensP[listP->count] = *tokenP;
    listP->tokensP[listP->count++].isQuoted = false;
}

// Returns a list as it is kept, with LEX_END after it at pos, and frees the list.
const Token *
keepTokens(Compiler *compP, TokenList *listP, SourcePos pos)
{
Token end;
Token *keptP;

    end = newToken(LEX_END, pos);
    addToken(listP, &end);
    keptP = arenaAlloc(&compP->arena, listP->count * sizeof(Token));
    memcpy(keptP, listP->tokensP, listP->count * sizeof(Token));
    free(listP->tokensP);
    memset(listP, 0, sizeof(TokenList));
    return( keptP );
}

// Adds a parameter to a list of them.
static void
addParameter(Parameters *parametersP, const Token *tokensP)
{
    parametersP->listsPP = growArray(parametersP->listsPP, &parametersP->capacity, (size_t)parametersP->count + 1,
        sizeof(Token *));
    parametersP->listsPP[parametersP->count++] = tokensP;
}

// Moves a list of parameters to memory that lasts.
static void
keepParameters(Compiler *compP, Parameters *parametersP)
{
const Token **keptPP;

    keptPP = arenaAlloc(&compP->arena, ((size_t)parametersP->count + 1) * sizeof(Token *));
    if( parametersP->listsPP )
    {
        memcpy(keptPP, parametersP->listsPP, (size_t)parametersP->count * sizeof(Token *));
    }
    free(parametersP->listsPP);
    parametersP->listsPP = keptPP;
}

// Returns the bracket that closes one, or 0 if the code is of something else.
static int
closerOf(int code)
{
    switch( code )
    {
    case '(':
        return( ')' );
    case '[':
        return( ']' );
    case '<':
        return( '>' );
    default:
        return( 0 );
    }
}

// Reads the lexemes of a list of parameters up to the bracket that closes it.
// closersPP has the brackets that are still to come.
static LexResult
readLists(Compiler *compP, const Token *ownerP, Parameters *parametersP, TokenList *listP, TokenList *closersP)
{
const Stream *startP;
Token token;
Token closer;
int cuts;

    startP = compP->lexer.streamP;
    cuts = startP->cuts;
    while( closersP->count )
    {
        lexNext(compP, &token);
        if( token.code == LEX_NOTHING )
        {
            if( startP->cuts != cuts )
            {
                return( RESULT_CUT );
            }
            continue;
        }
        if( (token.code == LEX_END) || (token.code == KW_ELUDOM) )
        {
            lexUnread(compP, &token);
            reportError(compP, ownerP->pos, "the parameters of '%s' have no '%c' at their end", ownerP->nameP,
                closersP->tokensP[0].code);
            return( RESULT_NONE );
        }
        if( (token.code == ',') && !token.isQuoted && (closersP->count == 1) )
        {
            addParameter(parametersP, keepTokens(compP, listP, token.pos));
            continue;
        }
        if( closerOf(token.code) )
        {
            closer = newToken(closerOf(token.code), token.pos);
            addToken(closersP, &closer);
        }
        else if( (token.code == ')') || (token.code == ']') || (token.code == '>') )
        {
            if( token.code != closersP->tokensP[--closersP->count].code )
            {
                reportError(compP, token.pos, "'%c' is needed before '%c' in the parameters of '%s'",
                    closersP->tokensP[closersP->count].code, token.code, ownerP->nameP);
                return( RESULT_NONE );
            }
            if( !closersP->count )
            {
                break;
            }
        }
        addToken(listP, &token);
    }
    // Empty brackets give no parameters, not one empty parameter.
    if( parametersP->count || listP->count )
    {
        addParameter(parametersP, keepTokens(compP, listP, token.pos));
    }
    return( RESULT_LEXEME );
}

// Reads the parameters of a macro or a lexical function after their opening bracket.
// Returns RESULT_LEXEME if there is a good list, RESULT_NONE after reporting one that is
// not, and RESULT_CUT if the macro that the call is in was ended.
LexResult
readParameters(Compiler *compP, const Token *ownerP, int opener, Parameters *parametersP)
{
TokenList list = { 0 };
TokenList closers = { 0 };
Token closer;
const Stream *holdP;
LexResult result;

    memset(parametersP, 0, sizeof(Parameters));
    closer = newToken(closerOf(opener), ownerP->pos);
    addToken(&closers, &closer);
    holdP = compP->lexer.holdP;
    compP->lexer.holdP = lexFileStream(compP);
    result = readLists(compP, ownerP, parametersP, &list, &closers);
    compP->lexer.holdP = holdP;
    free(list.tokensP);
    free(closers.tokensP);
    keepParameters(compP, parametersP);
    compP->isRecovering = compP->isRecovering || (result == RESULT_NONE);
    return( result );
}

// Returns the innermost call that is being expanded, or NULL if there is none.
const MacroCall *
currentCall(const Compiler *compP)
{
const Stream *streamP;

    for( streamP = compP->lexer.streamP; streamP; streamP = streamP->belowP )
    {
        if( streamP->callP )
        {
            return( streamP->callP );
        }
    }
    return( NULL );
}

// Takes streams off the stack down to one, which is left there.
static void
cutTo(Compiler *compP, const Stream *lastP)
{
    while( compP->lexer.streamP != lastP )
    {
        compP->lexer.streamP->cuts++;
        compP->lexer.streamP = compP->lexer.streamP->belowP;
    }
}

// Ends every macro that is being expanded.
// What is left of the declaration or action is skipped, since it cannot be right.
LexResult
leaveAllMacros(Compiler *compP)
{
const Stream *streamP;
const Stream *lastP;

    lastP = NULL;
    for( streamP = compP->lexer.streamP; streamP; streamP = streamP->belowP )
    {
        lastP = streamP->callP?streamP->belowP:lastP;
    }
    if( !lastP )
    {
        return( RESULT_NONE );
    }
    cutTo(compP, lastP);
    compP->isRecovering = true;
    return( RESULT_CUT );
}

// Ends the innermost macro, for %EXITMACRO.
// The closing lexeme of an iterative one still comes.
LexResult
leaveMacro(Compiler *compP, const Token *tokenP)
{
Stream *streamP;
Token closer;
int code;

    for( streamP = compP->lexer.streamP; streamP && !streamP->callP; streamP = streamP->belowP )
    {
    }
    if( !streamP )
    {
        reportError(compP, tokenP->pos, "'%s' is not in a macro", tokenP->nameP);
        return( RESULT_NONE );
    }
    code = streamP->callP->closer;
    cutTo(compP, streamP->belowP);
    if( code )
    {
        closer = newToken(code, tokenP->pos);
        lexUnread(compP, &closer);
    }
    return( RESULT_CUT );
}

// Ends this iteration of the innermost iterative macro, for %EXITITERATION.
LexResult
leaveIteration(Compiler *compP, const Token *tokenP)
{
Stream *streamP;

    for( streamP = compP->lexer.streamP; streamP; streamP = streamP->belowP )
    {
        if( streamP->callP && (streamP->callP->macroP->kind == MACRO_ITERATIVE) )
        {
            break;
        }
    }
    if( !streamP )
    {
        reportError(compP, tokenP->pos, "'%s' is not in an iterative macro", tokenP->nameP);
        return( RESULT_NONE );
    }
    cutTo(compP, streamP);
    while( streamP->tokensP[streamP->at].code != LEX_END )
    {
        streamP->at++;
    }
    streamP->ifs = 0;
    streamP->cuts++;
    return( RESULT_CUT );
}

// Puts the actual of a formal on the stack.
// One that was not given is empty.
void
pushActual(Compiler *compP, const MacroCall *callP, int number)
{
    if( number >= callP->macroP->fixedCount )
    {
        number += callP->next - callP->macroP->fixedCount;
    }
    if( (number < callP->actuals.count) && callP->actuals.listsPP[number] )
    {
        lexPushTokens(compP, callP->actuals.listsPP[number], NULL);
    }
}

// Puts the parameters that begin with number first on the stack, with commas between them.
void
pushList(Compiler *compP, const Parameters *parametersP, int first, SourcePos pos)
{
TokenList list = { 0 };
Token comma;
const Token *tokenP;
int i;

    comma = newToken(',', pos);
    for( i = first; i < parametersP->count; i++ )
    {
        if( i > first )
        {
            addToken(&list, &comma);
        }
        for( tokenP = parametersP->listsPP[i]; tokenP->code != LEX_END; tokenP++ )
        {
            addToken(&list, tokenP);
        }
    }
    lexPushTokens(compP, keepTokens(compP, &list, pos), NULL);
}

// Puts the actuals that have no formal on the stack.
LexResult
pushRemaining(Compiler *compP, const MacroCall *callP, SourcePos pos)
{
    pushList(compP, &callP->actuals, callP->next + (callP->macroP->formalCount - callP->macroP->fixedCount), pos);
    return( RESULT_NONE );
}

// Begins the next iteration of a call whose body has been read, or ends the call.
// Returns true after storing a separator or closing lexeme that must be read first.
bool
endIteration(Stream *streamP, Token *tokenP)
{
MacroCall *callP;
int code;

    callP = streamP->callP;
    code = callP->closer;
    callP->closer = 0;
    if( callP->macroP->kind == MACRO_ITERATIVE )
    {
        callP->next += callP->macroP->formalCount - callP->macroP->fixedCount;
        if( callP->next < callP->actuals.count )
        {
            callP->closer = code;
            callP->count++;
            streamP->at = 0;
            code = callP->separator;
        }
        else
        {
            callP->next = callP->actuals.count;
        }
    }
    if( !code )
    {
        return( false );
    }
    *tokenP = newToken(code, callP->use.pos);
    return( true );
}

// Returns true if a parenthesis after this lexeme begins a block or an expression, and not
// a list.
static bool
isBlockAfter(int code)
{
    switch( code )
    {
    case LEX_END:
    case '(':
    case '[':
    case '<':
    case ',':
    case ';':
    case ':':
    case KW_BEGIN:
    case KW_SET:
    case KW_THEN:
    case KW_ELSE:
    case KW_FROM:
    case KW_TO:
    case KW_BY:
    case KW_WITH:
        return( true );
    default:
        return( isControl(code) || isOperator(code) );
    }
}

// Chooses what goes before, between and after the iterations of a macro.
// The choice depends on the lexemes before the call.
// DEC's BLISS Language Reference Manual, section 16.3.3.4, has the rules.
static void
choosePunctuation(const LexContext *contextP, int *openerP, int *separatorP, int *closerP)
{
int last;

    *openerP = 0;
    *closerP = 0;
    last = contextP->last;
    if( isOperator(last) )
    {
        *separatorP = last;
        return;
    }
    if( (last == KW_OF) && !contextP->isRepeat )
    {
        *openerP = KW_SET;
        *separatorP = ';';
        *closerP = KW_TES;
        return;
    }
    if( ((last == '(') && !isBlockAfter(contextP->beforeLast)) || (last == '[') || (last == '<') || (last == ',')
        || isDeclaration(last) )
    {
        *separatorP = ',';
        return;
    }
    if( (last != ':') && isBlockAfter(last) )
    {
        *separatorP = ';';
        return;
    }
    *openerP = '(';
    *separatorP = ',';
    *closerP = ')';
}

// Returns true if a macro can be called here, and stores the depth of its recursion.
// A macro that uses itself is an error unless it is conditional and has formals.
// The number of calls in progress also has a limit.
static bool
checkDepth(Compiler *compP, const Token *nameP, const Macro *macroP, int *depthP)
{
const Stream *streamP;
int calls;

    *depthP = 0;
    calls = 0;
    for( streamP = compP->lexer.streamP; streamP; streamP = streamP->belowP )
    {
        calls += streamP->callP?1:0;
        *depthP += (streamP->callP && (streamP->callP->macroP == macroP))?1:0;
    }
    if( *depthP && ((macroP->kind != MACRO_CONDITIONAL) || !macroP->formalCount) )
    {
        reportError(compP, nameP->pos, "the macro '%s' uses itself, which only a conditional one with formals can",
            macroP->nameP);
        return( false );
    }
    if( calls >= MAX_CALLS )
    {
        reportError(compP, outermostPos(nameP->pos),
            "this macro has more than %d calls inside each other, the last of '%s'", MAX_CALLS, macroP->nameP);
        return( false );
    }
    return( true );
}

// Puts the actuals of a keyword macro in the order of its formals, with the defaults.
static void
orderActuals(Compiler *compP, const Token *nameP, const Macro *macroP, Parameters *actualsP)
{
const Token **orderedPP;
const Token *tokenP;
int i;
int formal;

    orderedPP = arenaAlloc(&compP->arena, (size_t)macroP->formalCount * sizeof(Token *));
    for( i = 0; i < actualsP->count; i++ )
    {
        tokenP = actualsP->listsPP[i];
        if( (tokenP[0].code != LEX_NAME) || (tokenP[1].code != '=') )
        {
            reportError(compP, tokenP->pos, "the keyword macro '%s' needs 'name = value' for each parameter",
                nameP->nameP);
            continue;
        }
        for( formal = 0; (formal < macroP->formalCount) && (macroP->formalsP[formal].nameP != tokenP->nameP); formal++ )
        {
        }
        if( formal == macroP->formalCount )
        {
            reportError(compP, tokenP->pos, "'%s' is not a formal of the macro '%s'", tokenP->nameP, nameP->nameP);
        }
        else if( orderedPP[formal] )
        {
            reportError(compP, tokenP->pos, "'%s' is given twice to the macro '%s'", tokenP->nameP, nameP->nameP);
        }
        else
        {
            orderedPP[formal] = tokenP + 2;
        }
    }
    for( formal = 0; formal < macroP->formalCount; formal++ )
    {
        orderedPP[formal] = orderedPP[formal]?orderedPP[formal]:macroP->formalsP[formal].defaultP;
    }
    actualsP->listsPP = orderedPP;
    actualsP->count = macroP->formalCount;
}

// Reads the list of actuals that a macro must have.
static LexResult
readActuals(Compiler *compP, const Token *nameP, Parameters *actualsP)
{
Token token;

    lexNote(compP, LEX_NAME);
    lexNext(compP, &token);
    if( token.code == LEX_NOTHING )
    {
        return( RESULT_CUT );
    }
    if( !closerOf(token.code) )
    {
        lexUnread(compP, &token);
        reportError(compP, nameP->pos, "the macro '%s' needs a list of parameters after it, which can be empty",
            nameP->nameP);
        return( RESULT_NONE );
    }
    return( readParameters(compP, nameP, token.code, actualsP) );
}

// Returns true if a call gives no lexemes because of how many actuals it has.
static bool
isEmptyCall(const Macro *macroP, int count)
{
    if( macroP->kind == MACRO_ITERATIVE )
    {
        return( count <= macroP->fixedCount );
    }
    return( (macroP->kind == MACRO_CONDITIONAL) && ((count < macroP->formalCount) || (count == 0)) );
}

// Expands a call of a macro from its name on, by putting the body on the stack.
LexResult
callMacro(Compiler *compP, const Token *nameP, const Macro *macroP)
{
MacroCall *callP;
LexContext context;
LexResult result;
Token opener;
int depth;
int code;

    context = compP->lexer.context;
    callP = arenaAlloc(&compP->arena, sizeof(MacroCall));
    callP->macroP = macroP;
    callP->use.nameP = macroP->nameP;
    callP->use.pos = nameP->pos;
    if( macroP->formalCount || (macroP->kind != MACRO_SIMPLE) )
    {
        result = readActuals(compP, nameP, &callP->actuals);
        compP->lexer.context = context;
        if( result != RESULT_LEXEME )
        {
            return( result );
        }
    }
    if( !checkDepth(compP, nameP, macroP, &depth) )
    {
        return( leaveAllMacros(compP) );
    }
    callP->length = callP->actuals.count;
    if( macroP->kind == MACRO_KEYWORD )
    {
        orderActuals(compP, nameP, macroP, &callP->actuals);
    }
    if( isEmptyCall(macroP, callP->length) )
    {
        return( RESULT_NONE );
    }
    callP->next = macroP->fixedCount;
    code = 0;
    if( macroP->kind == MACRO_ITERATIVE )
    {
        choosePunctuation(&context, &code, &callP->separator, &callP->closer);
    }
    callP->count = (macroP->kind == MACRO_CONDITIONAL)?depth:0;
    lexPushTokens(compP, macroP->bodyP, callP);
    if( code )
    {
        opener = newToken(code, nameP->pos);
        lexUnread(compP, &opener);
    }
    return( RESULT_NONE );
}

// Returns true if a quote function can be before a lexeme.
static bool
isQuotable(int code, bool isQuote)
{
    if( (code == PC_IF) || (code == PC_THEN) || (code == PC_ELSE) || (code == PC_FI) )
    {
        return( false );
    }
    return( (code == LEX_NAME) || isPercentWord(code) || (isQuote && ((code == ',') || (code == '%'))) );
}

// Reads the lexeme after %QUOTE, which is then taken as it is.
LexResult
quoteNext(Compiler *compP, Token *tokenP)
{
SourcePos pos;

    pos = tokenP->pos;
    lexRead(compP, tokenP);
    if( !isQuotable(tokenP->code, true) )
    {
        reportError(compP, pos, "%%QUOTE needs a name, a lexical function, ',' or '%%' after it, not %s",
            lexCodeText(compP, tokenP->code));
    }
    tokenP->isQuoted = true;
    return( RESULT_LEXEME );
}

// Replaces a name in a macro's body by the number of its formal, if it is a formal.
// Where macroP is NULL there are no formals.
// A name that is already bound to something else is left.
static void
bindFormal(const Macro *macroP, Token *tokenP)
{
int i;

    for( i = 0; macroP && !tokenP->symbolP && (i < macroP->formalCount); i++ )
    {
        if( macroP->formalsP[i].nameP == tokenP->nameP )
        {
            tokenP->code = LEX_FORMAL;
            tokenP->value = i;
            return;
        }
    }
}

// Reads the lexeme after %UNQUOTE, and binds a name to what it means here.
// In the body of the macro macroP, a formal comes before any other meaning.
LexResult
bindNext(Compiler *compP, Token *tokenP, const Macro *macroP)
{
SourcePos pos;

    pos = tokenP->pos;
    lexRead(compP, tokenP);
    if( !isQuotable(tokenP->code, false) )
    {
        reportError(compP, pos, "%%UNQUOTE needs a name or a lexical function after it, not %s",
            lexCodeText(compP, tokenP->code));
    }
    else if( tokenP->code == LEX_NAME )
    {
        bindFormal(macroP, tokenP);
        tokenP->symbolP = (tokenP->code == LEX_NAME)?findTokenSymbol(compP, tokenP):NULL;
    }
    tokenP->isQuoted = true;
    return( RESULT_LEXEME );
}

// Expands the macro call or lexical function after %EXPAND in the body of a macro.
static LexResult
expandNext(Compiler *compP, Token *tokenP)
{
const Symbol *symbolP;
SourcePos pos;

    pos = tokenP->pos;
    lexRead(compP, tokenP);
    symbolP = (tokenP->code == LEX_NAME)?findTokenSymbol(compP, tokenP):NULL;
    if( symbolP && (symbolP->kind == SYM_MACRO) )
    {
        return( callMacro(compP, tokenP, symbolP->macroP) );
    }
    if( isQuotable(tokenP->code, false) && (tokenP->code != LEX_NAME) && (tokenP->code != PC_QUOTE)
        && (tokenP->code != PC_UNQUOTE) && (tokenP->code != PC_EXPAND) )
    {
        return( lexPercent(compP, tokenP) );
    }
    reportError(compP, pos, "%%EXPAND needs a macro or a lexical function after it, not %s",
        (tokenP->code == LEX_NAME)?tokenP->nameP:lexCodeText(compP, tokenP->code));
    return( RESULT_LEXEME );
}

// Reads the next lexeme of the body of a macro, where only quote functions are expanded.
static LexResult
readInBody(Compiler *compP, const Macro *macroP, Token *tokenP)
{
    // A body cannot continue past the end of its file.
    compP->lexer.holdP = lexFileStream(compP);
    lexRead(compP, tokenP);
    switch( tokenP->code )
    {
    case LEX_NAME:
        bindFormal(macroP, tokenP);
        return( RESULT_LEXEME );
    case PC_QUOTE:
        return( quoteNext(compP, tokenP) );
    case PC_UNQUOTE:
        return( bindNext(compP, tokenP, macroP) );
    case PC_EXPAND:
        return( expandNext(compP, tokenP) );
    default:
        return( RESULT_LEXEME );
    }
}

// Keeps the lexemes of a macro's body, or of a formal's default if isDefault is set.
// Stores the percent sign, comma or parenthesis that ends them.
// Returns NULL after reporting a body with no end.
static const Token *
keepBody(Compiler *compP, const Macro *macroP, bool isDefault, Token *endP)
{
TokenList list = { 0 };
const Stream *holdP;
LexResult result;
int depth;

    holdP = compP->lexer.holdP;
    depth = 0;
    for( ; ; )
    {
        result = readInBody(compP, isDefault?NULL:macroP, endP);
        if( result == RESULT_NONE )
        {
            continue;
        }
        if( (result == RESULT_CUT) || (endP->code == LEX_END)
            || (!endP->isQuoted && (isDefault?((depth == 0) && ((endP->code == ',') || (endP->code == ')')))
            :(endP->code == '%'))) )
        {
            break;
        }
        if( isDefault )
        {
            depth += closerOf(endP->code)?1:0;
            depth -= ((endP->code == ')') || (endP->code == ']') || (endP->code == '>'))?1:0;
        }
        lexNote(compP, endP->code);
        addToken(&list, endP);
    }
    compP->lexer.holdP = holdP;
    if( (result == RESULT_CUT) || (endP->code == LEX_END) )
    {
        if( result != RESULT_CUT )
        {
            reportError(compP, macroP->pos, isDefault?"the formals of the macro '%s' have no ')'":
                "the body of the macro '%s' has no '%%' in this file", macroP->nameP);
        }
        free(list.tokensP);
        compP->isRecovering = true;
        return( NULL );
    }
    return( keepTokens(compP, &list, endP->pos) );
}

// Adds a formal to a macro, with its default if it has one.
// The name is the current lexeme.
static void
parseFormal(Compiler *compP, Macro *macroP, size_t *capacityP)
{
MacroFormal *formalP;
Token end;
const char *nameP;
SourcePos pos;
int i;

    if( !(nameP = expectName(compP, &pos)) )
    {
        return;
    }
    for( i = 0; (i < macroP->formalCount) && (macroP->formalsP[i].nameP != nameP); i++ )
    {
    }
    if( i < macroP->formalCount )
    {
        reportError(compP, pos, "'%s' is already a formal of this macro", nameP);
    }
    macroP->formalsP = growArray(macroP->formalsP, capacityP, (size_t)macroP->formalCount + 1, sizeof(MacroFormal));
    formalP = &macroP->formalsP[macroP->formalCount++];
    formalP->nameP = nameP;
    formalP->defaultP = NULL;
    if( (macroP->kind == MACRO_KEYWORD) && (compP->lexer.token.code == '=') )
    {
        formalP->defaultP = keepBody(compP, macroP, true, &end);
        if( formalP->defaultP )
        {
            lexSetToken(compP, &end);
        }
    }
}

// Parses a list of formals, which can be empty, up to the bracket that closes it.
static void
parseFormals(Compiler *compP, Macro *macroP, size_t *capacityP, int closer)
{
    if( compP->lexer.token.code != closer )
    {
        do
        {
            parseFormal(compP, macroP, capacityP);
        } while( !compP->isRecovering && acceptToken(compP, ',') );
    }
    expectToken(compP, closer);
}

// Skips the body of a macro whose name or formals are wrong.
// There is no body if a semicolon comes before an equals sign.
static void
skipBody(Compiler *compP)
{
Token token;
int end;

    token = compP->lexer.token;
    end = (token.code == '=')?'%':'=';
    while( (token.code != LEX_END) && (token.code != KW_ELUDOM) && ((token.code != ';') || (end == '%')) )
    {
        lexRead(compP, &token);
        if( token.code == end )
        {
            if( end == '%' )
            {
                break;
            }
            end = '%';
        }
    }
    lexSetToken(compP, &token);
}

// Skips the macros of a declaration that are after one that was skipped.
static void
skipRest(Compiler *compP)
{
    while( acceptToken(compP, '%') && (compP->lexer.token.code == ',') )
    {
        skipBody(compP);
    }
}

// Skips a declaration of macros from its first word to its semicolon.
// The lexemes of a body are only skipped, since they have no meaning outside it.
void
skipMacros(Compiler *compP)
{
    skipBody(compP);
    skipRest(compP);
}

// Parses one macro from its name to its percent sign, and then goes past the percent sign.
static void
parseMacro(Compiler *compP, bool isKeyword)
{
Macro *macroP;
MacroFormal *formalsP;
Token end;
size_t capacity;

    macroP = arenaAlloc(&compP->arena, sizeof(Macro));
    macroP->kind = isKeyword?MACRO_KEYWORD:MACRO_SIMPLE;
    macroP->nameP = expectName(compP, &macroP->pos);
    capacity = 0;
    if( isKeyword?expectToken(compP, '('):acceptToken(compP, '(') )
    {
        parseFormals(compP, macroP, &capacity, ')');
    }
    macroP->fixedCount = macroP->formalCount;
    if( !isKeyword && acceptToken(compP, '[') )
    {
        parseFormals(compP, macroP, &capacity, ']');
        macroP->kind = (macroP->formalCount > macroP->fixedCount)?MACRO_ITERATIVE:MACRO_CONDITIONAL;
    }
    formalsP = macroP->formalsP;
    macroP->formalsP = arenaAlloc(&compP->arena, ((size_t)macroP->formalCount + 1) * sizeof(MacroFormal));
    if( formalsP )
    {
        memcpy(macroP->formalsP, formalsP, (size_t)macroP->formalCount * sizeof(MacroFormal));
        free(formalsP);
    }
    if( compP->lexer.token.code != '=' )
    {
        syntaxError(compP, "'='");
    }
    if( compP->isRecovering )
    {
        skipBody(compP);
        return;
    }
    macroP->bodyP = keepBody(compP, macroP, false, &end);
    if( macroP->bodyP )
    {
        // The name must be known before the next lexeme is read, which can use it.
        addSymbol(compP, macroP->nameP, macroP->pos, SYM_MACRO)->macroP = macroP;
    }
    lexAdvance(compP);
}

// Parses a MACRO or KEYWORDMACRO declaration after the word itself.
void
parseMacros(Compiler *compP, bool isKeyword)
{
    do
    {
        parseMacro(compP, isKeyword);
    } while( !compP->isRecovering && acceptToken(compP, ',') );
    if( compP->isRecovering )
    {
        skipRest(compP);
    }
}
