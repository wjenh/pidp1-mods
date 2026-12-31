// parse.c - reads a program into a tree by recursive descent.
// The grammar is the Modified Report's.
// Names are declared here but not looked up because a procedure can use a
// name before the name's declaration has been read.
// check.c looks them up afterward.
//
// Expressions of all types share one grammar, check.c tells them apart.
// After an error the parser continues so a program's errors are all found in
// one run.
// A second error at the same symbol is never reported since it is only an
// echo of the first.
//
// A definition's text is put in the place of its name when the name is examined
// so the scope is that of the use.
// A name that is being declared or that is a label is examined without
// it, an inner declaration hides a definition.

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "devices.h"
#include "format.h"
#include "parse.h"
#include "symbols.h"

// How deep statements and expressions can be within each other, where each
// label is one more level, and how many operators can be joined in a row.
// Each is a recursion here or in the later passes and the host's stack has a
// limit.
#define MAX_DEPTH 1000

// The most words in a file's record.
#define MAX_RECORD 4096
#define MAX_NATIVE_RECORD 131071    // with -native, the largest integer

// A microtape transfers only complete blocks.
#define TAPE_BLOCK 256

// The most symbols definitions can put in a program.
#define MAX_EXPANDED 1000000

// How many files deep one file can include another.
#define MAX_INCLUDED 20

// The number of channels for the 16-channel break system.
#define CHANNELS 16

// The leftmost bit of a word.
// The rightmost is bit 0.
#define LEFT_BIT 17

typedef struct Parser
{
    Compiler *compP;
    Lexer lexer;
    Scope *scopeP;
    long taken;                     // how many symbols have been taken
    long errorAt;                   // the value of taken at the last error
    int depth;
    bool stopped;                   // the rest of the file is not read
    bool hasDefines;                // the program has had a definition
    long plainAt;                   // the value of taken at the last name being declared
    long expanded;                  // how many symbols definitions have put in
    bool inDo;                      // the body of a "do" can end here
    int included;                   // how many files include the one being read
    struct EarlyWord *earlyWordsP;  // in order
    struct EarlyWord **lastEarlyPP;
} Parser;

// A place where "not", "asm" or "forward" was read as a60's word because no
// declaration had taken the name.
typedef struct EarlyWord
{
    Token token;
    const Scope *scopeP;
    bool isCall;                    // only a procedure's name can stand there
    const Symbol *symbolP;          // what took the name after all, once reported
    struct EarlyWord *nextP;
} EarlyWord;

// The symbols that go in a definition's place while they are put together.
typedef struct TokenList
{
    Token *tokensP;
    size_t count;
    size_t capacity;
} TokenList;

static Node *parseExpression(Parser *parserP);
static Node *parseStatement(Parser *parserP, bool afterThen);
static Node *parseDeclaration(Parser *parserP);
static Node *parseFor(Parser *parserP, bool inList);
static void parseIntoBlock(Parser *parserP, Node *blockP);

// Reports what is past a limit and stop processing the file.
// fmtP has one %d for the limit.
static void
giveUp(Parser *parserP, SourcePos pos, int limit, const char *fmtP)
{
    if( !parserP->stopped )
    {
        reportError(parserP->compP, pos, fmtP, limit);
        parserP->stopped = true;
        lexAbandon(&parserP->lexer);
    }
}

// Adds a symbol to a list.
static void
addToken(TokenList *listP, const Token *tokenP)
{
    listP->tokensP = growArray(listP->tokensP, &listP->capacity, listP->count + 1, sizeof(Token));
    listP->tokensP[listP->count++] = *tokenP;
}

// Finds the actual parameters of a definition whose name is ahead.
// Returns how many symbols the parameters take with their brackets or 0,
// having given a message if they are wrong.
// Notes:
// - startsP gets the location ahead of each one's first symbol and one past them
//   that is as if another came after the closing bracket.
static size_t
findActuals(Parser *parserP, const Symbol *symbolP, size_t ahead, size_t *startsP)
{
SourcePos pos;
TokenKind kind;
TokenKind closeKind;
size_t at;
int wanted;
int count;
int depth;

    wanted = symbolP->defineP->parameters;
    pos = lexPeek(&parserP->lexer, ahead)->pos;
    kind = lexPeek(&parserP->lexer, ahead + 1)->kind;
    if( (kind != TK_LPAREN) && (kind != TK_LBRACKET) )
    {
        reportError(parserP->compP, pos, "'%s' is a definition with %d parameter%s, and none are here", symbolP->nameP,
            wanted, (wanted == 1)?"":"s");
        return( 0 );
    }
    closeKind = (kind == TK_LPAREN)?TK_RPAREN:TK_RBRACKET;
    count = 0;
    depth = 0;
    startsP[0] = ahead + 2;
    for( at = ahead + 1; ; at++ )
    {
        // What follows an "end" can be a comment so it cannot be looked at.
        kind = lexPeek(&parserP->lexer, at)->kind;
        if( (kind == TK_END) || (kind == TK_EOF) )
        {
            reportError(parserP->compP, pos, "expected ')' after the parameters of '%s', before %s", symbolP->nameP,
                (kind == TK_END)?"an 'end', which they cannot have":"the end of the file");
            return( 0 );
        }
        if( (kind == TK_LPAREN) || (kind == TK_LBRACKET) )
        {
            depth++;
        }
        else if( (kind == TK_RPAREN) || (kind == TK_RBRACKET) )
        {
            depth--;
        }
        if( (depth == 0) || ((depth == 1) && (kind == TK_COMMA)) )
        {
            count++;
            if( count <= wanted )
            {
                startsP[count] = at + 1;
            }
        }
        if( depth == 0 )
        {
            break;
        }
    }
    if( kind != closeKind )
    {
        // The wrong bracket still ends the parameters.
        reportError(parserP->compP, lexPeek(&parserP->lexer, at)->pos, "expected '%s' after the parameters of '%s', not '%s'",
            lexKindText(closeKind), symbolP->nameP, lexKindText(kind));
    }
    if( count != wanted )
    {
        reportError(parserP->compP, pos, "'%s' is a definition with %d parameter%s, not %d", symbolP->nameP, wanted,
            (wanted == 1)?"":"s", count);
        return( 0 );
    }
    return( at - ahead );
}

// Puts a definition's text in the place of its name which is ahead.
static void
putText(Parser *parserP, const Symbol *symbolP, size_t ahead)
{
TokenList list = { NULL, 0, 0 };
DefineChain *chainP;
Token name;
Token token;
size_t *startsP;
size_t taken;
size_t i;
size_t at;

    name = *lexPeek(&parserP->lexer, ahead);
    startsP = arenaAlloc(&parserP->compP->arena, (size_t)(symbolP->defineP->parameters + 1) * sizeof(size_t));
    taken = 0;
    if( symbolP->defineP->parameters && !(taken = findActuals(parserP, symbolP, ahead, startsP)) )
    {
        lexPeek(&parserP->lexer, ahead)->kind = TK_BAD;
        return;
    }
    chainP = arenaAlloc(&parserP->compP->arena, sizeof(DefineChain));
    chainP->symbolP = symbolP;
    chainP->outerP = name.chainP;
    for( i = 0; i < symbolP->defineP->count; i++ )
    {
        token = symbolP->defineP->tokensP[i];
        if( token.parameter )
        {
            // Each start but the first is past a comma or the closing bracket.
            for( at = startsP[token.parameter - 1]; (at + 1) < startsP[token.parameter]; at++ )
            {
                addToken(&list, lexPeek(&parserP->lexer, at));
            }
            continue;
        }
        token.pos = name.pos;
        token.pos.defineP = symbolP->nameP;
        token.pos.defineLine = symbolP->pos.line;
        token.pos.defineFileP = symbolP->pos.fileP;
        token.chainP = chainP;
        addToken(&list, &token);
    }
    lexReplace(&parserP->lexer, ahead, taken + 1, list.tokensP, list.count);
    parserP->expanded += (long)list.count + 1;
    free(list.tokensP);
    if( parserP->expanded > MAX_EXPANDED )
    {
        giveUp(parserP, name.pos, MAX_EXPANDED, "definitions have put in more than %d symbols here, the rest is not read");
    }
}

// Puts a definition in place if its name is so far ahead.
// Returns false if there was none.
static bool
expandAt(Parser *parserP, size_t ahead)
{
Token *tokenP;
const Symbol *symbolP;
const DefineChain *chainP;

    tokenP = lexPeek(&parserP->lexer, ahead);
    if( !parserP->hasDefines || (tokenP->kind != TK_NAME) || ((ahead == 0) && (parserP->plainAt == parserP->taken))
        || !(symbolP = findSymbol(parserP->scopeP, tokenP->textP)) || (symbolP->kind != SYM_DEFINE) )
    {
        return( false );
    }
    for( chainP = tokenP->chainP; chainP; chainP = chainP->outerP )
    {
        if( chainP->symbolP == symbolP )
        {
            reportError(parserP->compP, tokenP->pos, "the definition of '%s' uses itself", symbolP->nameP);
            tokenP->kind = TK_BAD;
            return( false );
        }
    }
    putText(parserP, symbolP, ahead);
    return( true );
}

// Returns a symbol that has not been taken yet, 0 for the next one, with any
// definition there in place.
static Token *
peekAt(Parser *parserP, size_t ahead)
{
    while( expandAt(parserP, ahead) )
    {
    }
    return( lexPeek(&parserP->lexer, ahead) );
}

// Returns the kind of the next symbol.
static TokenKind
peekKind(Parser *parserP)
{
    return( peekAt(parserP, 0)->kind );
}

// Notes that the next symbol if it is a name is one being declared and not
// a use of a definition.
// Notes:
// - No two names are consecutive in ALGOL so a name with a word after it
//   is a definition whose text is part of the declaration.
static void
newNameNext(Parser *parserP)
{
    if( parserP->hasDefines && (lexPeek(&parserP->lexer, 0)->kind == TK_NAME)
        && !lexIsWord(lexPeek(&parserP->lexer, 1)) )
    {
        parserP->plainAt = parserP->taken;
    }
}

// Keeps a definition from replacing the next symbol if the symbol is a label.
// Notes:
// - Call it where a statement can begin, before the symbol is examined in any
//   other way.
static void
labelNext(Parser *parserP)
{
    if( (lexPeek(&parserP->lexer, 0)->kind == TK_NAME) && (lexPeek(&parserP->lexer, 1)->kind == TK_COLON) )
    {
        newNameNext(parserP);
    }
}

// Returns the place of the next symbol.
static SourcePos
peekPos(Parser *parserP)
{
    return( lexPeek(&parserP->lexer, 0)->pos );
}

// Takes the next symbol and returns it.
// The comment after an "end" goes with the "end".
// In a definition's text it is gone already.
static Token
take(Parser *parserP)
{
Token token;

    token = lexNext(&parserP->lexer);
    parserP->taken++;
    if( (token.kind == TK_END) && !token.chainP )
    {
        lexEndComment(&parserP->lexer, token.pos, parserP->inDo);
    }
    return( token );
}

// Takes the next symbol if it is of the kind.
// Returns true if it was.
static bool
accept(Parser *parserP, TokenKind kind)
{
    if( peekKind(parserP) != kind )
    {
        return( false );
    }
    take(parserP);
    return( true );
}

// Reports an error at the next symbol.
// A message that says what was expected also shows what was found.
// Text that is no symbol has been reported already.
static void
syntaxError(Parser *parserP, const char *messageP)
{
Token *tokenP;
const char *quoteP;

    tokenP = lexPeek(&parserP->lexer, 0);
    if( !parserP->stopped && (parserP->errorAt != parserP->taken) && (tokenP->kind != TK_BAD) )
    {
        if( strncmp(messageP, "expected", strlen("expected")) )
        {
            reportError(parserP->compP, tokenP->pos, "%s", messageP);
            parserP->errorAt = parserP->taken;
            return;
        }
        quoteP = ((tokenP->kind == TK_EOF) || (tokenP->kind == TK_STRING))?"":"'";
        reportError(parserP->compP, tokenP->pos, "%s, not %s%s%s", messageP, quoteP, tokenP->textP, quoteP);
    }
    parserP->errorAt = parserP->taken;
}

// Enters one more level of statement or expression.
// Returns false and skips the rest of the file if it is too deep.
static bool
enterLevel(Parser *parserP)
{
    parserP->depth++;
    if( parserP->depth > MAX_DEPTH )
    {
        giveUp(parserP, peekPos(parserP), MAX_DEPTH,
            "statements or expressions are more than %d deep here, the rest is not read");
    }
    return( !parserP->stopped );
}

// Takes the next symbol if it is of the kind.
// Otherwise reports the message, takes nothing, and returns false.
static bool
expect(Parser *parserP, TokenKind kind, const char *messageP)
{
    if( accept(parserP, kind) )
    {
        return( true );
    }
    syntaxError(parserP, messageP);
    return( false );
}

// Takes a closing bracket.
// The wrong one of the two is reported and taken in its place.
// Returns false if the right one was not there.
static bool
expectClose(Parser *parserP, TokenKind kind, const char *messageP)
{
TokenKind nextKind;

    if( expect(parserP, kind, messageP) )
    {
        return( true );
    }
    nextKind = peekKind(parserP);
    if( (nextKind == TK_RPAREN) || (nextKind == TK_RBRACKET) )
    {
        take(parserP);
    }
    return( false );
}

// Takes a ":=".
// An "=" is reported and taken in its place.
static void
expectAssign(Parser *parserP)
{
    if( !expect(parserP, TK_ASSIGN, "expected ':='") )
    {
        accept(parserP, TK_EQUAL);
    }
}

// Returns the operator the next symbol is, whether a sign or a word, where an
// operator is allowed.
static TokenKind
peekOperator(Parser *parserP)
{
Token *tokenP;

    tokenP = peekAt(parserP, 0);
    return( (tokenP->wordKind != TK_NONE)?tokenP->wordKind:tokenP->kind );
}

// Returns a new node at the next symbol.
static Node *
nodeHere(Parser *parserP, NodeKind kind)
{
    return( newNode(parserP->compP, kind, peekPos(parserP)) );
}

// Returns the keyword of an added declaration that the next symbol is or TK_NONE.
// Notes:
// - The word is also a name unless keywords are in quotes.
//   No two names are consecutive in ALGOL so it is the keyword when a name
//   follows it.
//   A few are keywords when before something else that cannot follow a name.
//   A definition can stand for that other symbol.
static TokenKind
peekAdded(Parser *parserP)
{
TokenKind kind;
TokenKind nextKind;

    if( (kind = peekKind(parserP)) >= TK_FILE )
    {
        return( kind );
    }
    if( (kind = lexPeek(&parserP->lexer, 0)->addedKind) == TK_NONE )
    {
        return( TK_NONE );
    }
    // The other keywords are followed by the name being declared, which a
    // definition never replaces.
    nextKind = ((kind == TK_LONG) || (kind == TK_INCLUDE) || (kind == TK_EXTERNAL) || (kind == TK_INTERRUPT))?
        peekAt(parserP, 1)->kind:lexPeek(&parserP->lexer, 1)->kind;
    switch( kind )
    {
    case TK_LONG:
        return( (nextKind == TK_REALWORD)?kind:TK_NONE );
    case TK_INCLUDE:
    case TK_EXTERNAL:
        return( (nextKind == TK_STRING)?kind:TK_NONE );
    case TK_INTERRUPT:
        return( ((nextKind == TK_PROCEDURE) || (nextKind == TK_INTEGER))?kind:TK_NONE );
    default:
        return( (nextKind == TK_NAME)?kind:TK_NONE );
    }
}

// Takes the next symbol if it is the added word given where only that can occur.
// Otherwise reports the message and takes nothing.
static void
expectAdded(Parser *parserP, TokenKind kind, const char *messageP)
{
    if( (peekKind(parserP) == kind) || (peekAt(parserP, 0)->addedKind == kind) )
    {
        take(parserP);
        return;
    }
    syntaxError(parserP, messageP);
}

// Returns true if the next symbol begins a declaration.
static bool
isDeclarator(Parser *parserP)
{
TokenKind kind;

    kind = peekAdded(parserP);
    if( (kind == TK_FILE) || (kind == TK_FORMAT) || (kind == TK_LISTWORD) || (kind == TK_DEVICE)
        || (kind == TK_DEFINE) || (kind == TK_LONG) || (kind == TK_INCLUDE) || (kind == TK_INTERRUPT) )
    {
        return( true );
    }
    kind = peekKind(parserP);
    return( (kind == TK_OWN) || (kind == TK_BOOLEANWORD) || (kind == TK_INTEGERWORD) || (kind == TK_REALWORD)
        || (kind == TK_ARRAY) || (kind == TK_SWITCH) || (kind == TK_PROCEDURE)
        || ((kind == TK_LABEL) && !parserP->compP->strict) );
}

// Returns true if reading can start again at the next symbol after an error.
static bool
isRestart(Parser *parserP)
{
TokenKind kind;

    kind = peekKind(parserP);
    return( isDeclarator(parserP) || (kind == TK_SEMICOLON) || (kind == TK_END) || (kind == TK_EOF)
        || (kind == TK_BEGIN) || (kind == TK_IF) || (kind == TK_FOR) || (kind == TK_GOTO) );
}

// Passes over what is left of a statement or declaration after an error.
// With declaring set, names not seen yet are declared with an unknown kind so
// that their uses are not errors as well.
static void
skipToRestart(Parser *parserP, bool declaring)
{
Token token;

    while( !isRestart(parserP) )
    {
        token = take(parserP);
        if( declaring && (token.kind == TK_NAME) && !findInScope(parserP->scopeP, token.textP) )
        {
            addSymbol(parserP->compP, parserP->scopeP, token.textP, SYM_ERROR, TYPE_ERROR, token.pos);
        }
    }
}

// Takes a delimiter between two parameters, a comma or ") letters : (".
// Returns false with nothing taken if there is none.
// Notes:
// - "f(a) div n:(m)" in an array's bounds has the form of a delimiter so one
//   cannot begin with a word that is an operator.
//   Nor can it begin with "else" or with "then" and also have an "else"
//   because of bounds such as "if b then f(a) else n:(m)".
// - The words can be keywords since they are only letters here.
//   With no colon they are taken for a delimiter only if none is since
//   "case f(a) of begin p(b)" has that form.
static bool
acceptDelimiter(Parser *parserP)
{
Token token;
Token *tokenP;
const char *charP;
TokenKind firstKind;
size_t words;
bool onlyNames;
bool hasElse;
bool isDelimiter;
bool hasColon;

    if( accept(parserP, TK_COMMA) )
    {
        return( true );
    }
    if( (peekKind(parserP) != TK_RPAREN) || (lexPeek(&parserP->lexer, 1)->wordKind != TK_NONE) )
    {
        return( false );
    }
    onlyNames = true;
    hasElse = false;
    for( words = 0; ; words++ )
    {
        tokenP = lexPeek(&parserP->lexer, words + 1);
        if( !lexIsWord(tokenP) || (tokenP->kind == TK_END) || (parserP->lexer.marked && (tokenP->kind != TK_NAME)) )
        {
            break;
        }
        onlyNames = onlyNames && (tokenP->kind == TK_NAME) && (tokenP->addedKind != TK_OF);
        hasElse = hasElse || (tokenP->kind == TK_ELSE);
    }
    hasColon = (tokenP->kind == TK_COLON);
    if( hasColon )
    {
        firstKind = lexPeek(&parserP->lexer, 1)->kind;
        isDelimiter = (lexPeek(&parserP->lexer, words + 2)->kind == TK_LPAREN)
            && !(hasElse && ((firstKind == TK_THEN) || (firstKind == TK_ELSE)));
    }
    else
    {
        isDelimiter = onlyNames && (tokenP->kind == TK_LPAREN);
    }
    isDelimiter = isDelimiter && (words > 0);
    if( !isDelimiter )
    {
        return( false );
    }
    take(parserP);
    for( ; words > 0; words-- )
    {
        token = take(parserP);
        for( charP = token.textP; *charP; charP++ )
        {
            if( isdigit((unsigned char)*charP) )
            {
                reportError(parserP->compP, token.pos, "a parameter delimiter can have only letters, not '%s'",
                    token.textP);
                break;
            }
        }
    }
    if( !hasColon )
    {
        syntaxError(parserP, "expected ':' in this parameter delimiter, or an operator or ';' after the ')'");
    }
    accept(parserP, TK_COLON);
    take(parserP);
    return( true );
}

// Adds an actual parameter list to a call.
static void
parseActuals(Parser *parserP, Node *callP)
{
    take(parserP);
    if( peekKind(parserP) == TK_RPAREN )
    {
        syntaxError(parserP, "a call with no parameters has no parentheses");
        take(parserP);
        return;
    }
    do
    {
        addKid(callP, parseExpression(parserP));
    } while( acceptDelimiter(parserP) );
    if( parserP->stopped )
    {
        // Some may be missing so how many there are can't be determined.
        callP->kind = NODE_ERROR;
        callP->kidP = callP->lastKidP = NULL;
    }
    expectClose(parserP, TK_RPAREN, "expected ',' or ')' after a parameter");
}

// Takes one number of a field and puts it in *valueP.
// Returns false having given an error if there is none.
static bool
takeFieldNumber(Parser *parserP, int *valueP)
{
    if( peekKind(parserP) != TK_INTEGER )
    {
        syntaxError(parserP, "expected an integer written as a number in this field");
        return( false );
    }
    *valueP = (int)take(parserP).intValue;
    return( true );
}

// Checks that a field of bits, of which "first" is the leftmost, is within a word.
static bool
checkField(Parser *parserP, SourcePos pos, int first, int bits)
{
    if( first > LEFT_BIT )
    {
        reportError(parserP->compP, pos, "a word has no bit %d, its bits are %d, the leftmost, to 0", first, LEFT_BIT);
        return( false );
    }
    if( (bits < 1) || (bits > (first + 1)) )
    {
        reportError(parserP->compP, pos, "a field that begins at bit %d must have from 1 to %d bits, not %d", first,
            first + 1, bits);
        return( false );
    }
    return( true );
}

// Reads the numbers of a field after its first one and gives them to a slice or a concatenation.
// One that is wrong becomes the entire word so that reading can continue.
static void
parseField(Parser *parserP, Node *nodeP, SourcePos pos, int first)
{
bool ok;

    nodeP->first = first;
    ok = true;
    if( nodeP->kind == NODE_BINARY )
    {
        ok = expect(parserP, TK_COLON, "expected ':' after a field's first bit") && takeFieldNumber(parserP, &nodeP->from);
    }
    ok = ok && expect(parserP, TK_COLON, "expected ':' and the number of bits") && takeFieldNumber(parserP, &nodeP->bits);
    while( !ok && (peekKind(parserP) != TK_RBRACKET) && !isRestart(parserP) )
    {
        take(parserP);
        parserP->errorAt = parserP->taken;
    }
    expectClose(parserP, TK_RBRACKET, "expected ']' after a field");
    if( !ok || !checkField(parserP, pos, nodeP->first, nodeP->bits)
        || ((nodeP->kind == NODE_BINARY) && !checkField(parserP, pos, nodeP->from, nodeP->bits)) )
    {
        nodeP->first = LEFT_BIT;
        nodeP->from = LEFT_BIT;
        nodeP->bits = LEFT_BIT + 1;
    }
}

// Reads a slice's field, "[first:bits]", after its word and the point if one is there.
static Node *
parseSlice(Parser *parserP, Node *wordP)
{
Node *nodeP;
SourcePos pos;
int first;

    if( peekKind(parserP) != TK_DOT )
    {
        return( wordP );
    }
    nodeP = newNode(parserP->compP, NODE_SLICE, wordP->pos);
    addKid(nodeP, wordP);
    take(parserP);
    if( !expect(parserP, TK_LBRACKET, "expected '[' and a field after '.'") )
    {
        return( newNode(parserP->compP, NODE_ERROR, wordP->pos) );
    }
    pos = peekPos(parserP);
    first = 0;
    if( takeFieldNumber(parserP, &first) )
    {
        parseField(parserP, nodeP, pos, first);
    }
    else
    {
        while( (peekKind(parserP) != TK_RBRACKET) && !isRestart(parserP) )
        {
            take(parserP);
        }
        accept(parserP, TK_RBRACKET);
        nodeP->kind = NODE_ERROR;
        nodeP->kidP = nodeP->lastKidP = NULL;
    }
    if( peekKind(parserP) == TK_DOT )
    {
        syntaxError(parserP, "a slice of a slice must be in parentheses, as in '(w.[11:6]).[2:3]'");
    }
    return( nodeP );
}

// Reads a name with its subscripts or actual parameters if it has any.
// Notes:
// - A last subscript of "*" makes it an array's row.
// - With joinP, a concatenation, what is in brackets can be its field which
//   that node is then given.
static Node *
parseName(Parser *parserP, Node *joinP)
{
Node *nodeP;
Node *firstP;

    nodeP = nodeHere(parserP, NODE_NAME);
    nodeP->textP = take(parserP).textP;
    if( peekKind(parserP) == TK_LBRACKET )
    {
        nodeP->kind = NODE_SUBSCRIPT;
        do
        {
            // Takes the "[" the first time and a "," after that.
            take(parserP);
            if( (peekKind(parserP) == TK_TIMES) && (lexPeek(&parserP->lexer, 1)->kind == TK_RBRACKET) )
            {
                take(parserP);
                nodeP->kind = NODE_ROW;
                break;
            }
            addKid(nodeP, parseExpression(parserP));
            if( joinP && (nodeP->kidP == nodeP->lastKidP) && (peekKind(parserP) == TK_COLON) )
            {
                firstP = nodeP->kidP;
                nodeP->kind = NODE_NAME;
                nodeP->kidP = nodeP->lastKidP = NULL;
                nodeP->depth = 0;
                if( (firstP->kind != NODE_INTEGER) || firstP->inParens )
                {
                    reportError(parserP->compP, firstP->pos, "expected an integer written as a number in this field");
                    firstP->intValue = LEFT_BIT;
                }
                parseField(parserP, joinP, firstP->pos, (int)firstP->intValue);
                return( nodeP );
            }
        } while( peekKind(parserP) == TK_COMMA );
        expectClose(parserP, TK_RBRACKET, "expected ',' or ']' after a subscript");
    }
    else if( peekKind(parserP) == TK_LPAREN )
    {
        nodeP->kind = NODE_CALL;
        parseActuals(parserP, nodeP);
    }
    return( nodeP );
}

// Reads one string or several that follow each other and make one string.
static Node *
parseString(Parser *parserP)
{
Node *nodeP;
Token token;
char *joinedP;

    nodeP = nodeHere(parserP, NODE_STRING);
    nodeP->stringP = "";
    while( peekKind(parserP) == TK_STRING )
    {
        token = take(parserP);
        joinedP = arenaAlloc(&parserP->compP->arena, nodeP->stringLength + token.stringLength + 1);
        memcpy(joinedP, nodeP->stringP, nodeP->stringLength);
        memcpy(joinedP + nodeP->stringLength, token.stringP, token.stringLength);
        nodeP->stringP = joinedP;
        nodeP->stringLength += token.stringLength;
        if( token.isBroken )
        {
            // What should follow the string was taken as part of it.
            parserP->errorAt = parserP->taken;
        }
    }
    return( nodeP );
}

// Returns what is to the left of a ":=", or NODE_ERROR, having given an error, if it
// cannot be there.
static Node *
takeDestination(Parser *parserP, Node *nodeP)
{
    if( nodeP->kind == NODE_CALL )
    {
        reportError(parserP->compP, nodeP->pos,
            "'%s' cannot have parameters to the left of ':='", nodeP->textP);
        return( newNode(parserP->compP, NODE_ERROR, nodeP->pos) );
    }
    if( nodeP->inParens || ((nodeP->kind != NODE_NAME) && (nodeP->kind != NODE_SUBSCRIPT)
        && (nodeP->kind != NODE_SLICE) && (nodeP->kind != NODE_ERROR)) )
    {
        syntaxError(parserP, "only a variable can be to the left of ':='");
        return( newNode(parserP->compP, NODE_ERROR, nodeP->pos) );
    }
    return( nodeP );
}

// Reads an assignment within an expression whose destination has been read.
// One to several variables is an assignment of an assignment.
static Node *
parseSetting(Parser *parserP, Node *destinationP)
{
Node *nodeP;
Node *valueP;

    nodeP = newNode(parserP->compP, NODE_SETTING, destinationP->pos);
    destinationP = takeDestination(parserP, destinationP);
    if( destinationP->kind == NODE_SLICE )
    {
        syntaxError(parserP, "a slice cannot be assigned to within an expression");
        destinationP = newNode(parserP->compP, NODE_ERROR, destinationP->pos);
    }
    addKid(nodeP, destinationP);
    take(parserP);
    valueP = parseExpression(parserP);
    if( peekKind(parserP) == TK_ASSIGN )
    {
        valueP = enterLevel(parserP)?parseSetting(parserP, valueP):nodeHere(parserP, NODE_ERROR);
        parserP->depth--;
    }
    addKid(nodeP, valueP);
    return( nodeP );
}

// Reads a primary, the smallest part of an expression.
// Reports anything else, takes nothing, and returns NODE_ERROR.
static Node *
parsePrimary(Parser *parserP)
{
Node *nodeP;
Token token;
TokenKind kind;

    while( ((kind = peekKind(parserP)) == TK_PLUS) || (kind == TK_MINUS) || (kind == TK_NOT) )
    {
        syntaxError(parserP, (kind == TK_NOT)?"a 'not' here must be in parentheses with its operand":
            "a sign after an operator must be in parentheses with its operand, as in 'a*(-b)'");
        take(parserP);
        parserP->errorAt = parserP->taken;
    }
    switch( peekKind(parserP) )
    {
    case TK_INTEGER:
        nodeP = nodeHere(parserP, NODE_INTEGER);
        nodeP->intValue = take(parserP).intValue;
        return( nodeP );
    case TK_REAL:
        nodeP = nodeHere(parserP, NODE_REAL);
        token = take(parserP);
        nodeP->textP = token.textP;
        nodeP->realValue = token.realValue;
        return( nodeP );
    case TK_TRUE:
    case TK_FALSE:
        nodeP = nodeHere(parserP, NODE_BOOLEAN);
        nodeP->intValue = (take(parserP).kind == TK_TRUE);
        return( nodeP );
    case TK_STRING:
        return( parseString(parserP) );
    case TK_NAME:
        return( parseSlice(parserP, parseName(parserP, NULL)) );
    case TK_LPAREN:
        take(parserP);
        nodeP = parseExpression(parserP);
        if( (peekKind(parserP) == TK_ASSIGN) && !parserP->compP->strict )
        {
            nodeP = parseSetting(parserP, nodeP);
        }
        nodeP->inParens = true;
        expectClose(parserP, TK_RPAREN, "expected ')'");
        return( parseSlice(parserP, nodeP) );
    case TK_IF:
        syntaxError(parserP, "a conditional expression within another expression must be in parentheses");
        return( parseExpression(parserP) );
    case TK_BAD:
        // What follows is often the rest of the bad text.
        nodeP = nodeHere(parserP, NODE_ERROR);
        take(parserP);
        parserP->errorAt = parserP->taken;
        return( nodeP );
    default:
        syntaxError(parserP, "expected an expression");
        return( nodeHere(parserP, NODE_ERROR) );
    }
}

// Takes the operator that is next and returns a node with leftP as its first
// operand.
static Node *
takeOperator(Parser *parserP, Node *leftP)
{
Node *nodeP;

    nodeP = nodeHere(parserP, leftP?NODE_BINARY:NODE_UNARY);
    nodeP->operator = peekOperator(parserP);
    take(parserP);
    if( leftP )
    {
        addKid(nodeP, leftP);
        if( nodeP->depth > MAX_DEPTH )
        {
            giveUp(parserP, nodeP->pos, MAX_DEPTH,
                "an expression has more than %d operators in a row, the rest is not read");
        }
    }
    return( nodeP );
}

// Reads one concatenation, "a & b[i:j:n]" from the "&" on.
static Node *
parseJoin(Parser *parserP, Node *leftP)
{
Node *nodeP;
SourcePos pos;
int first;

    nodeP = takeOperator(parserP, leftP);
    addKid(nodeP, (peekKind(parserP) == TK_NAME)?parseName(parserP, nodeP):parsePrimary(parserP));
    if( nodeP->bits )
    {
        return( nodeP );
    }
    if( peekKind(parserP) != TK_LBRACKET )
    {
        if( !parserP->stopped && (parserP->errorAt != parserP->taken) )
        {
            reportError(parserP->compP, nodeP->pos, "expected 'and' to join two conditions, or a field in brackets, "
                "as in 'a & b[16:4:5]', to join the bits of two words");
        }
        parserP->errorAt = parserP->taken;
        return( newNode(parserP->compP, NODE_ERROR, leftP->pos) );
    }
    take(parserP);
    pos = peekPos(parserP);
    first = LEFT_BIT;
    takeFieldNumber(parserP, &first);
    parseField(parserP, nodeP, pos, first);
    return( nodeP );
}

// Reads primaries joined by "&" from left to right.
static Node *
parseJoined(Parser *parserP)
{
Node *nodeP;

    nodeP = parsePrimary(parserP);
    while( (peekKind(parserP) == TK_JOIN) && !parserP->compP->strict )
    {
        nodeP = parseJoin(parserP, nodeP);
    }
    return( nodeP );
}

// Reads those joined by the power operator from left to right.
static Node *
parseFactor(Parser *parserP)
{
Node *nodeP;

    nodeP = parseJoined(parserP);
    while( peekOperator(parserP) == TK_POWER )
    {
        nodeP = takeOperator(parserP, nodeP);
        addKid(nodeP, parseJoined(parserP));
    }
    return( nodeP );
}

// Reads factors joined by multiplying operators.
static Node *
parseTerm(Parser *parserP)
{
Node *nodeP;
TokenKind kind;

    nodeP = parseFactor(parserP);
    while( ((kind = peekOperator(parserP)) == TK_TIMES) || (kind == TK_SLASH) || (kind == TK_DIV)
        || (kind == TK_MOD) )
    {
        nodeP = takeOperator(parserP, nodeP);
        addKid(nodeP, parseFactor(parserP));
    }
    return( nodeP );
}

// Reads terms joined by adding operators with or without a sign.
static Node *
parseSum(Parser *parserP)
{
Node *nodeP;
TokenKind kind;

    if( ((kind = peekKind(parserP)) == TK_PLUS) || (kind == TK_MINUS) )
    {
        nodeP = takeOperator(parserP, NULL);
        addKid(nodeP, parseTerm(parserP));
    }
    else
    {
        nodeP = parseTerm(parserP);
    }
    while( ((kind = peekKind(parserP)) == TK_PLUS) || (kind == TK_MINUS) )
    {
        nodeP = takeOperator(parserP, nodeP);
        addKid(nodeP, parseTerm(parserP));
    }
    return( nodeP );
}

// Reads a sum or a relation between two.
static Node *
parseRelation(Parser *parserP)
{
Node *nodeP;
SourcePos pos;
TokenKind kind;
bool again;

    nodeP = parseSum(parserP);
    again = false;
    while( ((kind = peekOperator(parserP)) >= TK_LESS) && (kind <= TK_NEQ) )
    {
        if( again )
        {
            syntaxError(parserP, "relations cannot be chained, join two with 'and'");
            take(parserP);
            pos = parseSum(parserP)->pos;
            nodeP = newNode(parserP->compP, NODE_ERROR, pos);
            continue;
        }
        nodeP = takeOperator(parserP, nodeP);
        addKid(nodeP, parseSum(parserP));
        again = true;
    }
    return( nodeP );
}

// Remembers that the next symbol is read as one of a60's words if a later
// declaration of the name could mean that it is not.
static void
noteEarlyWord(Parser *parserP, bool isCall)
{
EarlyWord *earlyP;

    if( peekAt(parserP, 0)->kind != TK_NAME )
    {
        return;
    }
    earlyP = arenaAlloc(&parserP->compP->arena, sizeof(EarlyWord));
    earlyP->token = *peekAt(parserP, 0);
    earlyP->scopeP = parserP->scopeP;
    earlyP->isCall = isCall;
    *parserP->lastEarlyPP = earlyP;
    parserP->lastEarlyPP = &earlyP->nextP;
}

// Reports each declaration of a name that was read above it as one of a60's words, once.
// Notes:
// - Every declaration has been read so a name that is found now and was not
//   found then has its declaration below the use.
static void
checkEarlyWords(Parser *parserP)
{
EarlyWord *earlyP;
const EarlyWord *otherP;
const Symbol *symbolP;
bool isNot;

    for( earlyP = parserP->earlyWordsP; earlyP; earlyP = earlyP->nextP )
    {
        symbolP = findSymbol(earlyP->scopeP, earlyP->token.textP);
        if( !symbolP || (earlyP->isCall && (symbolP->kind != SYM_PROCEDURE)) )
        {
            continue;
        }
        for( otherP = parserP->earlyWordsP; (otherP != earlyP) && (otherP->symbolP != symbolP); otherP = otherP->nextP )
        {
        }
        earlyP->symbolP = symbolP;
        if( otherP != earlyP )
        {
            continue;
        }
        // -strict also has the word "not".
        isNot = (earlyP->token.wordKind == TK_NOT);
        reportError(parserP->compP, symbolP->pos, "'%s' was read as %s on %s, so declare it above that%s",
            symbolP->nameP, isNot?"the operator":"a60's own word",
            lineText(parserP->compP, symbolP->pos, earlyP->token.pos), isNot?"":", or use -strict");
    }
}

// Returns true if the next symbol is a "not" that applies to what follows.
// Notes:
// - The word "not" can also be a name.
//   Two names are never consecutive in ALGOL so only "not (", "not +" and
//   similar need the name looked up.
// - Before "(" it is a name only if it is declared as a procedure.
static bool
isNot(Parser *parserP)
{
Token *tokenP;
Symbol *symbolP;

    tokenP = peekAt(parserP, 0);
    if( tokenP->kind == TK_NOT )
    {
        return( true );
    }
    if( tokenP->wordKind != TK_NOT )
    {
        return( false );
    }
    tokenP = peekAt(parserP, 1);
    switch( tokenP->kind )
    {
    case TK_NAME:
        if( (tokenP->wordKind == TK_NONE) || (tokenP->wordKind == TK_NOT) )
        {
            return( true );
        }
        break;
    case TK_INTEGER:
    case TK_REAL:
    case TK_TRUE:
    case TK_FALSE:
    case TK_NOT:
    case TK_BAD:
        return( true );
    case TK_LPAREN:
    case TK_PLUS:
    case TK_MINUS:
        break;
    default:
        return( false );
    }
    symbolP = findSymbol(parserP->scopeP, lexPeek(&parserP->lexer, 0)->textP);
    if( symbolP && (lexPeek(&parserP->lexer, 1)->kind == TK_LPAREN) )
    {
        return( symbolP->kind != SYM_PROCEDURE );
    }
    return( !symbolP );
}

// Reads a relation with or without a "not" before it.
static Node *
parseNot(Parser *parserP)
{
Node *nodeP;
TokenKind kind;

    if( !isNot(parserP) )
    {
        return( parseRelation(parserP) );
    }
    kind = peekAt(parserP, 1)->kind;
    if( (kind == TK_LPAREN) || (kind == TK_PLUS) || (kind == TK_MINUS) )
    {
        noteEarlyWord(parserP, kind == TK_LPAREN);
    }
    nodeP = takeOperator(parserP, NULL);
    nodeP->operator = TK_NOT;
    while( isNot(parserP) )
    {
        syntaxError(parserP, "a second 'not' must be in parentheses with its operand");
        take(parserP);
        parserP->errorAt = parserP->taken;
    }
    addKid(nodeP, parseRelation(parserP));
    return( nodeP );
}

// Reads operands joined by logical operators.
// Level 0 is "eqv", then "imp", "or" and "and", which binds tightest.
static Node *
parseLogical(Parser *parserP, int level)
{
static const TokenKind operators[] = { TK_EQV, TK_IMP, TK_OR, TK_AND };
Node *nodeP;

    if( level == (int)(sizeof(operators) / sizeof(operators[0])) )
    {
        return( parseNot(parserP) );
    }
    nodeP = parseLogical(parserP, level + 1);
    while( peekOperator(parserP) == operators[level] )
    {
        nodeP = takeOperator(parserP, nodeP);
        addKid(nodeP, parseLogical(parserP, level + 1));
    }
    return( nodeP );
}

// Reads an expression that is not conditional.
static Node *
parseSimple(Parser *parserP)
{
Node *nodeP;

    nodeP = parseLogical(parserP, 0);
    while( peekKind(parserP) == TK_JOIN )
    {
        syntaxError(parserP, "expected 'and' to join two conditions");
        take(parserP);
        parseLogical(parserP, 0);
        nodeP = newNode(parserP->compP, NODE_ERROR, nodeP->pos);
    }
    return( nodeP );
}

// Reads a conditional expression.
static Node *
parseConditional(Parser *parserP)
{
Node *nodeP;

    nodeP = nodeHere(parserP, NODE_CONDITIONAL);
    take(parserP);
    addKid(nodeP, parseExpression(parserP));
    expect(parserP, TK_THEN, "expected 'then'");
    if( peekKind(parserP) == TK_IF )
    {
        syntaxError(parserP, "a conditional expression after 'then' must be in parentheses");
        addKid(nodeP, parseExpression(parserP));
    }
    else
    {
        addKid(nodeP, parseSimple(parserP));
    }
    if( expect(parserP, TK_ELSE, "expected 'else', which a conditional expression must have") )
    {
        addKid(nodeP, parseExpression(parserP));
    }
    else
    {
        addKid(nodeP, nodeHere(parserP, NODE_ERROR));
    }
    return( nodeP );
}

// Reads any expression.
static Node *
parseExpression(Parser *parserP)
{
Node *nodeP;

    if( !enterLevel(parserP) )
    {
        nodeP = nodeHere(parserP, NODE_ERROR);
    }
    else if( peekKind(parserP) == TK_IF )
    {
        nodeP = parseConditional(parserP);
    }
    else
    {
        nodeP = parseSimple(parserP);
    }
    parserP->depth--;
    return( nodeP );
}

// Reads an assignment whose first destination has been read.
static Node *
parseAssignment(Parser *parserP, Node *destinationP)
{
Node *nodeP;
Node *expressionP;

    nodeP = nodeHere(parserP, NODE_ASSIGN);
    nodeP->pos = destinationP->pos;
    expressionP = destinationP;
    do
    {
        addKid(nodeP, takeDestination(parserP, expressionP));
        expectAssign(parserP);
        expressionP = parseExpression(parserP);
    } while( peekKind(parserP) == TK_ASSIGN );
    addKid(nodeP, expressionP);
    return( nodeP );
}

// Reads one element of a READ's or WRITE's list, an expression, a for clause
// with an element, or a group in brackets.
static Node *
parseListElement(Parser *parserP)
{
Node *nodeP;

    if( !enterLevel(parserP) )
    {
        nodeP = nodeHere(parserP, NODE_DUMMY);
    }
    else if( peekKind(parserP) == TK_FOR )
    {
        nodeP = parseFor(parserP, true);
    }
    else if( peekKind(parserP) == TK_LBRACKET )
    {
        nodeP = nodeHere(parserP, NODE_COMPOUND);
        do
        {
            // Takes the "[" the first time and a "," after that.
            take(parserP);
            addKid(nodeP, parseListElement(parserP));
        } while( peekKind(parserP) == TK_COMMA );
        expectClose(parserP, TK_RBRACKET, "expected ',' or ']' in a group of a list");
    }
    else
    {
        nodeP = nodeHere(parserP, NODE_ITEM);
        addKid(nodeP, parseExpression(parserP));
    }
    parserP->depth--;
    return( nodeP );
}

// Reads one of a READ's or WRITE's action labels or nothing.
static Node *
parseActionLabel(Parser *parserP)
{
Node *nodeP;

    if( (peekKind(parserP) == TK_COLON) || (peekKind(parserP) == TK_RBRACKET) )
    {
        return( nodeHere(parserP, NODE_DUMMY) );
    }
    nodeP = nodeHere(parserP, NODE_GOTO);
    addKid(nodeP, parseExpression(parserP));
    return( nodeP );
}

// Reads what has the form of a READ or WRITE statement.
// Notes:
// - A program can declare a procedure with the name, perhaps farther on, so
//   check.c decides which it is.
static Node *
parseTransfer(Parser *parserP)
{
Node *nodeP;
Node *callP;

    nodeP = nodeHere(parserP, NODE_TRANSFER);
    callP = nodeHere(parserP, NODE_CALL);
    nodeP->textP = callP->textP = take(parserP).textP;
    addKid(nodeP, callP);
    take(parserP);
    if( peekKind(parserP) == TK_RPAREN )
    {
        syntaxError(parserP, "a call with no parameters has no parentheses");
    }
    else
    {
        addKid(callP, parseExpression(parserP));
        while( acceptDelimiter(parserP) )
        {
            if( !callP->kidP->nextP && ((peekKind(parserP) == TK_SLASH) || (peekKind(parserP) == TK_TIMES)) )
            {
                addKid(callP, nodeHere(parserP, (peekKind(parserP) == TK_SLASH)?NODE_FREE:NODE_WORDS));
                take(parserP);
                continue;
            }
            addKid(callP, parseListElement(parserP));
        }
    }
    expectClose(parserP, TK_RPAREN, "expected ',' or ')' after a parameter");
    if( !accept(parserP, TK_LBRACKET) )
    {
        addKid(nodeP, nodeHere(parserP, NODE_DUMMY));
        addKid(nodeP, nodeHere(parserP, NODE_DUMMY));
        return( nodeP );
    }
    if( peekKind(parserP) == TK_RBRACKET )
    {
        syntaxError(parserP, "expected a label");
    }
    addKid(nodeP, parseActionLabel(parserP));
    if( peekKind(parserP) != TK_RBRACKET )
    {
        expect(parserP, TK_COLON, "expected ':' or ']' after a label");
    }
    addKid(nodeP, parseActionLabel(parserP));
    expectClose(parserP, TK_RBRACKET, "expected ':' or ']' after a label");
    return( nodeP );
}

// Reads a statement that begins with a name, an assignment, or a procedure statement.
static Node *
parseNameStatement(Parser *parserP)
{
Node *nodeP;
const char *nameP;
TokenKind nextKind;

    nameP = lexPeek(&parserP->lexer, 0)->textP;
    if( (!strcmp(nameP, "read") || !strcmp(nameP, "write")) && (lexPeek(&parserP->lexer, 1)->kind == TK_LPAREN)
        && !parserP->compP->strict )
    {
        return( parseTransfer(parserP) );
    }
    nodeP = parseSlice(parserP, parseName(parserP, NULL));
    if( (peekKind(parserP) == TK_ASSIGN) || (peekKind(parserP) == TK_EQUAL) || (nodeP->kind == NODE_SUBSCRIPT)
        || (nodeP->kind == NODE_SLICE) || (nodeP->kind == NODE_ERROR) )
    {
        return( parseAssignment(parserP, nodeP) );
    }
    if( nodeP->kind == NODE_ROW )
    {
        syntaxError(parserP, "expected ':='");
        return( nodeP );
    }
    nextKind = peekOperator(parserP);
    if( (nodeP->kind == NODE_NAME) && (nextKind >= TK_PLUS) && (nextKind <= TK_JOIN) )
    {
        // This is an expression and not a call.
        // The caller reports the operator since no operator can follow a statement.
        nodeP->kind = NODE_ERROR;
        return( nodeP );
    }
    nodeP->kind = NODE_CALL;
    return( nodeP );
}

// Returns the statement under its labels.
static Node *
withoutLabels(Node *nodeP)
{
    while( nodeP->kind == NODE_LABELED )
    {
        nodeP = nodeP->kidP;
    }
    return( nodeP );
}

// Reads a conditional statement.
static Node *
parseIf(Parser *parserP)
{
Node *nodeP;
NodeKind kind;

    nodeP = nodeHere(parserP, NODE_IF);
    take(parserP);
    addKid(nodeP, parseExpression(parserP));
    expect(parserP, TK_THEN, "expected 'then'");
    addKid(nodeP, parseStatement(parserP, true));
    if( peekKind(parserP) == TK_ELSE )
    {
        kind = withoutLabels(nodeP->lastKidP)->kind;
        if( (kind == NODE_FOR) || (kind == NODE_WHILE) )
        {
            syntaxError(parserP, (kind == NODE_FOR)?"a 'for' between 'then' and 'else' must be in 'begin' and 'end'":
                "a 'while' between 'then' and 'else' must be in 'begin' and 'end'");
        }
        take(parserP);
        addKid(nodeP, parseStatement(parserP, false));
    }
    return( nodeP );
}

// Reads one element of a for list.
static Node *
parseForElement(Parser *parserP)
{
Node *nodeP;

    nodeP = nodeHere(parserP, NODE_FORVALUE);
    addKid(nodeP, parseExpression(parserP));
    if( accept(parserP, TK_STEP) )
    {
        nodeP->kind = NODE_FORSTEP;
        addKid(nodeP, parseExpression(parserP));
        if( expect(parserP, TK_UNTIL, "expected 'until'") )
        {
            addKid(nodeP, parseExpression(parserP));
        }
        else
        {
            addKid(nodeP, nodeHere(parserP, NODE_ERROR));
        }
    }
    else if( accept(parserP, TK_WHILE) )
    {
        nodeP->kind = NODE_FORWHILE;
        addKid(nodeP, parseExpression(parserP));
    }
    return( nodeP );
}

// Reads a for statement or with inList the same in a list where an element
// is in the statement's place.
static Node *
parseFor(Parser *parserP, bool inList)
{
Node *nodeP;

    nodeP = nodeHere(parserP, NODE_FOR);
    take(parserP);
    if( peekKind(parserP) == TK_NAME )
    {
        addKid(nodeP, parseName(parserP, NULL));
        if( nodeP->kidP->kind == NODE_CALL )
        {
            reportError(parserP->compP, nodeP->kidP->pos, "expected a variable after 'for', not a call");
            nodeP->kidP->kind = NODE_ERROR;
        }
    }
    else
    {
        addKid(nodeP, nodeHere(parserP, NODE_ERROR));
        syntaxError(parserP, "expected a variable after 'for'");
        if( peekKind(parserP) != TK_ASSIGN )
        {
            take(parserP);
        }
    }
    expectAssign(parserP);
    do
    {
        addKid(nodeP, parseForElement(parserP));
    } while( accept(parserP, TK_COMMA) );
    expect(parserP, TK_DO, "expected ',' or 'do'");
    nodeP->scopeP = newScope(parserP->compP, SCOPE_FOR, parserP->scopeP);
    parserP->scopeP = nodeP->scopeP;
    addKid(nodeP, inList?parseListElement(parserP):parseStatement(parserP, false));
    parserP->scopeP = nodeP->scopeP->outerP;
    return( nodeP );
}

// Reads the statements up to an "end" with the declarations before them if
// inHead is set and takes the "end".
// Notes:
// - beginPos is the place of their "begin" and inDo is whether the "end" can
//   end the body of a "do".
static void
parseSequence(Parser *parserP, Node *nodeP, SourcePos beginPos, bool inHead, bool inDo)
{
bool declaring;

    for( ; ; )
    {
        labelNext(parserP);
        declaring = isDeclarator(parserP);
        if( declaring )
        {
            if( !inHead )
            {
                syntaxError(parserP, "a declaration must be before the statements of its block");
            }
            parseIntoBlock(parserP, nodeP);
        }
        else
        {
            inHead = false;
            addKid(nodeP, parseStatement(parserP, false));
        }
        if( accept(parserP, TK_SEMICOLON) )
        {
            continue;
        }
        if( !declaring && (peekKind(parserP) == TK_END) )
        {
            break;
        }
        if( peekKind(parserP) == TK_EOF )
        {
            break;
        }
        syntaxError(parserP, declaring?"expected ';' after a declaration":"expected ';' or 'end' after a statement");
        skipToRestart(parserP, declaring);
        accept(parserP, TK_SEMICOLON);
        if( peekKind(parserP) == TK_END )
        {
            break;
        }
    }
    parserP->inDo = inDo;
    // The "end" of the program is the last to be read.
    parserP->compP->endPos = peekPos(parserP);
    if( !accept(parserP, TK_END) && !parserP->stopped )
    {
        reportError(parserP->compP, beginPos, "this 'begin' has no 'end'");
        parserP->errorAt = parserP->taken;
    }
}

// Reads a compound statement or a block.
// It is a block if a declaration follows the "begin".
static Node *
parseBegin(Parser *parserP)
{
Node *nodeP;
bool inHead;
bool inDo;

    nodeP = nodeHere(parserP, NODE_COMPOUND);
    take(parserP);
    inDo = parserP->inDo;
    parserP->inDo = false;
    labelNext(parserP);
    inHead = isDeclarator(parserP);
    if( inHead )
    {
        nodeP->kind = NODE_BLOCK;
        nodeP->scopeP = newScope(parserP->compP, SCOPE_BLOCK, parserP->scopeP);
        parserP->scopeP = nodeP->scopeP;
    }
    parseSequence(parserP, nodeP, nodeP->pos, inHead, inDo);
    if( nodeP->scopeP )
    {
        parserP->scopeP = nodeP->scopeP->outerP;
    }
    return( nodeP );
}

// Reads a while statement.
static Node *
parseWhile(Parser *parserP)
{
Node *nodeP;

    nodeP = nodeHere(parserP, NODE_WHILE);
    take(parserP);
    addKid(nodeP, parseExpression(parserP));
    expect(parserP, TK_DO, "expected 'do'");
    addKid(nodeP, parseStatement(parserP, false));
    return( nodeP );
}

// Reads a do statement which ends with "until" and its condition.
static Node *
parseUntil(Parser *parserP)
{
Node *nodeP;
bool inDo;

    nodeP = nodeHere(parserP, NODE_UNTIL);
    take(parserP);
    inDo = parserP->inDo;
    parserP->inDo = true;
    addKid(nodeP, parseStatement(parserP, false));
    parserP->inDo = inDo;
    if( expect(parserP, TK_UNTIL, "expected 'until' after the statement of a 'do'") )
    {
        addKid(nodeP, parseExpression(parserP));
    }
    else
    {
        addKid(nodeP, nodeHere(parserP, NODE_ERROR));
    }
    return( nodeP );
}

// Returns true if the statement that begins with a name and the "(" after it
// ends as a call does, after the ")" of its last parameter.
// Notes:
// - A parameter delimiter, ") letters : (", continues to another parameter.
static bool
endsAsCall(Parser *parserP)
{
TokenKind kind;
size_t at;
int depth;

    depth = 0;
    for( at = 1; ; at++ )
    {
        kind = lexPeek(&parserP->lexer, at)->kind;
        // What follows an "end" can be a comment so it cannot be examined.
        if( (kind == TK_END) || (kind == TK_EOF) || (kind == TK_SEMICOLON) )
        {
            return( false );
        }
        if( (kind == TK_LPAREN) || (kind == TK_LBRACKET) )
        {
            depth++;
        }
        else if( (kind == TK_RPAREN) || (kind == TK_RBRACKET) )
        {
            depth--;
        }
        if( depth > 0 )
        {
            continue;
        }
        kind = lexPeek(&parserP->lexer, at + 1)->kind;
        if( (kind == TK_SEMICOLON) || (kind == TK_END) || (kind == TK_ELSE) || (kind == TK_UNTIL) || (kind == TK_EOF) )
        {
            return( true );
        }
        for( at++; lexIsWord(lexPeek(&parserP->lexer, at)) && (lexPeek(&parserP->lexer, at)->kind != TK_END); at++ )
        {
        }
        if( (lexPeek(&parserP->lexer, at)->kind != TK_COLON) || (lexPeek(&parserP->lexer, at + 1)->kind != TK_LPAREN) )
        {
            return( false );
        }
    }
}

// Returns true if the next symbol begins a case statement.
// Notes:
// - The word can also be a name of a variable or a procedure, neither of
//   which has these after it.
//   Before "(" it is a name if it is declared or if the statement has the
//   form of a call since the procedure can be declared later.
static bool
isCase(Parser *parserP)
{
    if( peekKind(parserP) == TK_CASE )
    {
        return( true );
    }
    if( peekAt(parserP, 0)->addedKind != TK_CASE )
    {
        return( false );
    }
    switch( lexPeek(&parserP->lexer, 1)->kind )
    {
    case TK_NAME:
    case TK_INTEGER:
    case TK_REAL:
    case TK_PLUS:
    case TK_MINUS:
    case TK_IF:
        return( true );
    case TK_LPAREN:
        return( !findSymbol(parserP->scopeP, lexPeek(&parserP->lexer, 0)->textP) && !endsAsCall(parserP) );
    default:
        return( false );
    }
}

// Reads a case statement.
static Node *
parseCase(Parser *parserP)
{
Node *nodeP;
SourcePos beginPos;
bool inDo;

    nodeP = nodeHere(parserP, NODE_CASE);
    take(parserP);
    addKid(nodeP, parseExpression(parserP));
    expectAdded(parserP, TK_OF, "expected 'of'");
    beginPos = peekPos(parserP);
    if( expect(parserP, TK_BEGIN, "expected 'begin' and the statements of the 'case'") )
    {
        inDo = parserP->inDo;
        parserP->inDo = false;
        parseSequence(parserP, nodeP, beginPos, false, inDo);
    }
    return( nodeP );
}

// Reads a fill statement.
static Node *
parseFill(Parser *parserP)
{
Node *nodeP;
Node *rowP;

    nodeP = nodeHere(parserP, NODE_FILL);
    take(parserP);
    rowP = (peekKind(parserP) == TK_NAME)?parseName(parserP, NULL):nodeHere(parserP, NODE_ERROR);
    if( rowP->kind != NODE_ROW )
    {
        syntaxError(parserP, "expected an array's row to fill, as in 'fill a[*] with 1, 2'");
        rowP = newNode(parserP->compP, NODE_ERROR, rowP->pos);
    }
    addKid(nodeP, rowP);
    expectAdded(parserP, TK_WITH, "expected 'with'");
    do
    {
        addKid(nodeP, parseExpression(parserP));
    } while( accept(parserP, TK_COMMA) );
    return( nodeP );
}

// Returns true if a label is next, a name with a colon.
// A number is also one.
// Notes:
// - The name is looked at as it is written since a label can have the name of
//   a definition outside its block.
//   Only another is the start of a text.
static bool
labelIsNext(Parser *parserP)
{
TokenKind kind;
int look;

    for( look = 0; look < 2; look++ )
    {
        kind = look?peekKind(parserP):lexPeek(&parserP->lexer, 0)->kind;
        if( ((kind == TK_NAME) || (kind == TK_INTEGER)) && (lexPeek(&parserP->lexer, 1)->kind == TK_COLON) )
        {
            return( true );
        }
    }
    return( false );
}

// Returns true if the next symbol begins an asm statement.
static bool
isAsm(Parser *parserP)
{
    if( peekKind(parserP) == TK_ASM )
    {
        return( true );
    }
    return( (peekAt(parserP, 0)->addedKind == TK_ASM) && (lexPeek(&parserP->lexer, 1)->kind == TK_LPAREN)
        && !findSymbol(parserP->scopeP, lexPeek(&parserP->lexer, 0)->textP) );
}

// Returns true if an am1 instruction can store in the variable it names.
// textP is the asm's text and at is where the variable is in it.
// Notes:
// - One that is not known here is taken to store.
//   An indirect one uses the variable only as an address.
static bool
canStore(const char *textP, size_t at)
{
static const char *const readers[] =
{
    "lac", "lio", "add", "sub", "and", "ior", "xor", "sad", "sas", "mul", "div", "mus", "dis", "xct", "i", NULL
};
size_t from;
size_t length;
int i;

    // The word before the "%".
    for( at--; at && ((textP[at - 1] == ' ') || (textP[at - 1] == '\t')); at-- )
    {
    }
    for( from = at; from && isalnum((unsigned char)textP[from - 1]); from-- )
    {
    }
    length = at - from;
    for( i = 0; readers[i]; i++ )
    {
        if( (strlen(readers[i]) == length) && !memcmp(readers[i], textP + from, length) )
        {
            return( false );
        }
    }
    return( true );
}

// Reads one variable in an asm's text from the letter after its "%" and
// returns its length.
// Notes:
// - Its subscripts are ALGOL so they are read as any expression is, by a
//   lexer that has only this part of the text.
static size_t
parseAsmVariable(Parser *parserP, Node *asmP, size_t at)
{
Lexer outer;
SourceFile part;
SourceFile *partP;
const char *startP;
const char *endP;
Node *nodeP;
int depth;

    startP = asmP->stringP + at;
    for( endP = startP; isalnum((unsigned char)*endP); endP++ )
    {
    }
    if( *endP == '[' )
    {
        depth = 0;
        do
        {
            depth += (*endP == '[') - (*endP == ']');
            endP++;
        } while( *endP && depth );
    }
    part = *asmP->pos.fileP;
    part.length = (size_t)(endP - startP);
    part.textP = arenaText(&parserP->compP->arena, startP, part.length);
    partP = arenaAlloc(&parserP->compP->arena, sizeof(SourceFile));
    *partP = part;
    outer = parserP->lexer;
    lexStart(&parserP->lexer, parserP->compP, partP);
    parserP->lexer.line = asmP->pos.line;
    nodeP = parseName(parserP, NULL);
    if( (peekKind(parserP) != TK_EOF) || ((nodeP->kind != NODE_NAME) && (nodeP->kind != NODE_SUBSCRIPT)) )
    {
        syntaxError(parserP, "what follows a '%' must be a variable, with or without subscripts");
        nodeP->kind = NODE_ERROR;
    }
    lexStop(&parserP->lexer);
    parserP->lexer = outer;
    if( parserP->stopped )
    {
        lexAbandon(&parserP->lexer);
    }
    nodeP->textAt = at;
    nodeP->textLength = part.length;
    nodeP->isStored = canStore(asmP->stringP, at);
    addKid(asmP, nodeP);
    return( part.length );
}

// Reads an asm statement.
static Node *
parseAsm(Parser *parserP)
{
Node *nodeP;
Node *textP;
size_t at;

    nodeP = nodeHere(parserP, NODE_ASM);
    if( parserP->compP->isLinux )
    {
        reportError(parserP->compP, nodeP->pos, "am1 instructions run only on a PDP-1");
    }
    take(parserP);
    nodeP->stringP = "";
    if( !expect(parserP, TK_LPAREN, "expected '(' and the am1 in a string") )
    {
        return( nodeP );
    }
    if( peekKind(parserP) != TK_STRING )
    {
        syntaxError(parserP, "expected a string, the am1");
        return( nodeP );
    }
    textP = parseString(parserP);
    nodeP->stringP = textP->stringP;
    nodeP->stringLength = textP->stringLength;
    for( at = 0; at < nodeP->stringLength; at++ )
    {
        if( nodeP->stringP[at] != '%' )
        {
            continue;
        }
        at++;
        if( isalpha((unsigned char)nodeP->stringP[at]) )
        {
            at += parseAsmVariable(parserP, nodeP, at) - 1;
        }
        else if( nodeP->stringP[at] != '%' )
        {
            reportError(parserP->compP, nodeP->pos, "a '%%' in am1 must have a variable after it, and '%%%%' is the sign");
            break;
        }
    }
    expectClose(parserP, TK_RPAREN, "expected ')' after the am1");
    return( nodeP );
}

// Reads the labels before a statement.
// Returns the outermost one and the innermost in *lastPP, or NULL if there
// are none.
// Notes:
// - Each label adds a level to the depth.
//   The caller restores the depth after the statement.
static Node *
parseLabels(Parser *parserP, Node **lastPP)
{
Node *firstP;
Node *nodeP;

    firstP = NULL;
    *lastPP = NULL;
    while( labelIsNext(parserP) )
    {
        if( lexPeek(&parserP->lexer, 0)->kind == TK_INTEGER )
        {
            syntaxError(parserP, "a label must be a name");
            take(parserP);
            take(parserP);
            continue;
        }
        parserP->depth++;
        if( parserP->depth > MAX_DEPTH )
        {
            giveUp(parserP, peekPos(parserP), MAX_DEPTH,
                "statements and their labels are more than %d deep here, the rest is not read");
            break;
        }
        nodeP = nodeHere(parserP, NODE_LABELED);
        nodeP->textP = take(parserP).textP;
        take(parserP);
        nodeP->symbolP = declareSymbol(parserP->compP, parserP->scopeP, nodeP->textP, SYM_LABEL, TYPE_LABEL,
            nodeP->pos);
        nodeP->symbolP->nodeP = nodeP;
        if( *lastPP )
        {
            addKid(*lastPP, nodeP);
        }
        else
        {
            firstP = nodeP;
        }
        *lastPP = nodeP;
    }
    return( firstP );
}

// Reports a declaration in a statement's place and reads it.
static Node *
parseMisplaced(Parser *parserP)
{
    syntaxError(parserP, "a declaration cannot stand here");
    return( parseDeclaration(parserP) );
}

// Reads a statement without its labels.
static Node *
parseUnlabeled(Parser *parserP, bool afterThen)
{
Node *nodeP;

    switch( peekKind(parserP) )
    {
    case TK_BEGIN:
        return( parseBegin(parserP) );
    case TK_GOTO:
        nodeP = nodeHere(parserP, NODE_GOTO);
        take(parserP);
        addKid(nodeP, parseExpression(parserP));
        return( nodeP );
    case TK_IF:
        if( afterThen )
        {
            syntaxError(parserP, "a conditional statement after 'then' must be in 'begin' and 'end'");
        }
        return( parseIf(parserP) );
    case TK_FOR:
        return( parseFor(parserP, false) );
    case TK_CASE:
        return( parseCase(parserP) );
    case TK_FILL:
        return( parseFill(parserP) );
    case TK_ASM:
        return( parseAsm(parserP) );
    case TK_NAME:
        if( isCase(parserP) )
        {
            return( parseCase(parserP) );
        }
        if( isAsm(parserP) )
        {
            noteEarlyWord(parserP, true);
            return( parseAsm(parserP) );
        }
        if( peekAdded(parserP) == TK_FILL )
        {
            return( parseFill(parserP) );
        }
        return( isDeclarator(parserP)?parseMisplaced(parserP):parseNameStatement(parserP) );
    case TK_SEMICOLON:
    case TK_END:
    case TK_ELSE:
    case TK_EOF:
        break;
    default:
        if( !parserP->compP->strict && ((peekKind(parserP) == TK_WHILE) || (peekKind(parserP) == TK_DO)) )
        {
            return( (peekKind(parserP) == TK_WHILE)?parseWhile(parserP):parseUntil(parserP) );
        }
        if( isDeclarator(parserP) )
        {
            return( parseMisplaced(parserP) );
        }
        // The body of a "do" can be an empty statement.
        if( (peekKind(parserP) != TK_UNTIL) || !parserP->inDo )
        {
            syntaxError(parserP, "expected a statement");
        }
        break;
    }
    return( nodeHere(parserP, NODE_DUMMY) );
}

// Reads a statement.
// The one directly after a "then" cannot be conditional.
static Node *
parseStatement(Parser *parserP, bool afterThen)
{
Node *labelsP;
Node *lastP;
Node *nodeP;
int depth;

    depth = parserP->depth;
    labelsP = parseLabels(parserP, &lastP);
    nodeP = enterLevel(parserP)?parseUnlabeled(parserP, afterThen):nodeHere(parserP, NODE_DUMMY);
    parserP->depth = depth;
    if( !labelsP )
    {
        return( nodeP );
    }
    addKid(lastP, nodeP);
    return( labelsP );
}

// Takes the name a declaration needs and returns its symbol in *tokenP.
// Returns false if there is none.
// A number in its place is taken.
static bool
takeName(Parser *parserP, Token *tokenP)
{
    newNameNext(parserP);
    if( peekKind(parserP) == TK_NAME )
    {
        *tokenP = take(parserP);
        return( true );
    }
    syntaxError(parserP, "expected a name");
    if( peekKind(parserP) == TK_INTEGER )
    {
        take(parserP);
        parserP->errorAt = parserP->taken;
    }
    return( false );
}

// Declares the names of a list and adds a NODE_DECLARED for each.
// justOne leaves the rest to the caller which has more to read after each.
// Returns false if the list is wrong.
static bool
parseDeclaredNames(Parser *parserP, Node *listP, SymbolKind kind, Type type, bool isOwn, bool justOne)
{
Node *nodeP;
Token token;

    do
    {
        if( !takeName(parserP, &token) )
        {
            return( false );
        }
        nodeP = newNode(parserP->compP, NODE_DECLARED, token.pos);
        nodeP->symbolP = declareSymbol(parserP->compP, parserP->scopeP, token.textP, kind, type, token.pos);
        nodeP->symbolP->isOwn = isOwn;
        nodeP->symbolP->nodeP = listP;
        addKid(listP, nodeP);
    } while( !justOne && accept(parserP, TK_COMMA) );
    return( true );
}

// Adds the bounds of a segment from the bracket that opens them.
// Returns false if they are wrong so that their number is not known.
static bool
parseBounds(Parser *parserP, Node *segmentP)
{
Node *boundsP;
TokenKind closeKind;
bool missing;

    // An opening parenthesis has been reported and its partner is not a second error.
    closeKind = (peekKind(parserP) == TK_LPAREN)?TK_RPAREN:TK_RBRACKET;
    missing = false;
    do
    {
        // Takes the opening bracket the first time and a "," after that.
        take(parserP);
        boundsP = nodeHere(parserP, NODE_BOUNDS);
        addKid(boundsP, parseExpression(parserP));
        if( accept(parserP, TK_COLON) )
        {
            addKid(boundsP, parseExpression(parserP));
        }
        else
        {
            if( !missing )
            {
                syntaxError(parserP, "expected ':' and an upper bound");
            }
            missing = true;
            parserP->errorAt = parserP->taken;
            addKid(boundsP, nodeHere(parserP, NODE_ERROR));
        }
        addKid(segmentP, boundsP);
    } while( peekKind(parserP) == TK_COMMA );
    if( peekKind(parserP) != closeKind )
    {
        missing = true;
        syntaxError(parserP, "expected ',' or ']' after an array's bounds");
        while( (peekKind(parserP) != TK_RBRACKET) && (peekKind(parserP) != TK_RPAREN)
            && !isRestart(parserP) )
        {
            take(parserP);
        }
    }
    if( !isRestart(parserP) )
    {
        take(parserP);
    }
    return( !missing );
}

// Reads an array declaration from after the word "array".
static Node *
parseArrays(Parser *parserP, SourcePos pos, Type type, bool isOwn)
{
Node *nodeP;
Node *segmentP;
Node *declaredP;
int dimensions;

    nodeP = newNode(parserP->compP, NODE_ARRAYS, pos);
    do
    {
        segmentP = nodeHere(parserP, NODE_SEGMENT);
        addKid(nodeP, segmentP);
        if( !parseDeclaredNames(parserP, segmentP, SYM_ARRAY, type, isOwn, false) )
        {
            skipToRestart(parserP, true);
            break;
        }
        if( peekKind(parserP) != TK_LBRACKET )
        {
            syntaxError(parserP, "expected '[' and the array's bounds");
            if( peekKind(parserP) != TK_LPAREN )
            {
                break;
            }
        }
        // An array whose bounds are wrong has as many as its first use shows.
        if( !parseBounds(parserP, segmentP) )
        {
            continue;
        }
        dimensions = 0;
        for( declaredP = segmentP->kidP; declaredP; declaredP = declaredP->nextP )
        {
            dimensions += (declaredP->kind == NODE_BOUNDS);
        }
        for( declaredP = segmentP->kidP; declaredP->kind == NODE_DECLARED; declaredP = declaredP->nextP )
        {
            declaredP->symbolP->dimensions = dimensions;
        }
    } while( accept(parserP, TK_COMMA) );
    return( nodeP );
}

// Reads a switch declaration.
static Node *
parseSwitch(Parser *parserP)
{
Node *nodeP;
Token token;

    nodeP = nodeHere(parserP, NODE_SWITCH);
    take(parserP);
    if( takeName(parserP, &token) )
    {
        nodeP->symbolP = declareSymbol(parserP->compP, parserP->scopeP, token.textP, SYM_SWITCH, TYPE_LABEL, token.pos);
        nodeP->symbolP->nodeP = nodeP;
    }
    expectAssign(parserP);
    do
    {
        addKid(nodeP, parseExpression(parserP));
    } while( accept(parserP, TK_COMMA) );
    return( nodeP );
}

// Declares the formal parameters from the opening parenthesis on.
// Returns false if the list has no proper end.
static bool
parseFormals(Parser *parserP, Symbol *procedureP)
{
Token token;
Symbol *formalP;
bool isRepeated;

    take(parserP);
    newNameNext(parserP);
    if( peekKind(parserP) == TK_RPAREN )
    {
        syntaxError(parserP, "a procedure with no parameters has no parentheses");
        take(parserP);
        return( true );
    }
    do
    {
        if( !takeName(parserP, &token) )
        {
            continue;
        }
        isRepeated = findInScope(procedureP->formalsP, token.textP) != NULL;
        if( isRepeated )
        {
            reportError(parserP->compP, token.pos, "'%s' is a formal parameter twice", token.textP);
        }
        if( !strcmp(token.textP, procedureP->nameP) )
        {
            reportError(parserP->compP, token.pos,
                "a formal parameter cannot have the procedure's name, '%s'", token.textP);
        }
        formalP = addSymbol(parserP->compP, procedureP->formalsP, token.textP,
            isRepeated?SYM_ERROR:SYM_UNSPECIFIED, TYPE_ERROR, token.pos);
        formalP->isFormal = true;
        procedureP->parameterCount++;
    } while( acceptDelimiter(parserP) );
    return( expectClose(parserP, TK_RPAREN, "expected ',' or ')' after a formal parameter") );
}

// Takes the ";" that ends a part of a procedure's heading.
// Returns false having skipped the rest of the part if it is wrong.
static bool
endHeadingPart(Parser *parserP, const char *messageP)
{
    if( expect(parserP, TK_SEMICOLON, messageP) )
    {
        return( true );
    }
    while( (peekKind(parserP) != TK_SEMICOLON) && (peekKind(parserP) != TK_BEGIN) && (peekKind(parserP) != TK_END)
        && (peekKind(parserP) != TK_EOF) )
    {
        take(parserP);
    }
    accept(parserP, TK_SEMICOLON);
    return( false );
}

// Takes the words that specify the kind and type of formal parameters.
// Returns false with nothing taken if there are none.
static bool
takeSpecifier(Parser *parserP, SymbolKind *kindP, Type *typeP)
{
    *typeP = TYPE_NONE;
    *kindP = SYM_VARIABLE;
    switch( (peekAdded(parserP) != TK_NONE)?peekAdded(parserP):peekKind(parserP) )
    {
    case TK_FILE:
        *kindP = SYM_FILE;
        *typeP = TYPE_FILE;
        break;
    case TK_FORMAT:
        *kindP = SYM_FORMAT;
        *typeP = TYPE_FORMAT;
        break;
    case TK_LISTWORD:
        *kindP = SYM_LIST;
        *typeP = TYPE_LIST;
        break;
    case TK_STRINGWORD:
        *kindP = SYM_STRING;
        *typeP = TYPE_STRING;
        break;
    case TK_LABEL:
        *kindP = SYM_LABEL;
        *typeP = TYPE_LABEL;
        break;
    case TK_SWITCH:
        *kindP = SYM_SWITCH;
        *typeP = TYPE_LABEL;
        break;
    case TK_PROCEDURE:
        *kindP = SYM_PROCEDURE;
        break;
    case TK_ARRAY:
        *kindP = SYM_ARRAY;
        *typeP = TYPE_REAL;
        break;
    case TK_INTEGERWORD:
        *typeP = TYPE_INTEGER;
        break;
    case TK_REALWORD:
        *typeP = TYPE_REAL;
        break;
    case TK_LONG:
        *typeP = TYPE_LONG;
        break;
    case TK_BOOLEANWORD:
        *typeP = TYPE_BOOLEAN;
        break;
    default:
        return( false );
    }
    take(parserP);
    if( *kindP == SYM_VARIABLE )
    {
        if( *typeP == TYPE_LONG )
        {
            expect(parserP, TK_REALWORD, "expected 'real' after 'long'");
        }
        newNameNext(parserP);
        if( accept(parserP, TK_ARRAY) )
        {
            *kindP = SYM_ARRAY;
        }
        else if( accept(parserP, TK_PROCEDURE) )
        {
            *kindP = SYM_PROCEDURE;
        }
    }
    return( true );
}

// Gives one formal parameter its specification.
static void
specifyFormal(Parser *parserP, Scope *formalsP, const Token *tokenP, SymbolKind kind, Type type)
{
Symbol *formalP;

    if( !(formalP = findInScope(formalsP, tokenP->textP)) )
    {
        reportError(parserP->compP, tokenP->pos, "'%s' is specified but is not a formal parameter", tokenP->textP);
        return;
    }
    if( formalP->kind != SYM_UNSPECIFIED )
    {
        reportError(parserP->compP, tokenP->pos, "'%s' is specified twice", tokenP->textP);
        return;
    }
    formalP->kind = kind;
    formalP->type = type;
    if( kind == SYM_LIST )
    {
        // It is called with no parameters.
        formalP->parameterCount = 0;
    }
    if( formalP->byValue && ((kind == SYM_SWITCH) || (kind == SYM_PROCEDURE) || (kind == SYM_STRING)
        || (kind == SYM_FILE) || (kind == SYM_FORMAT) || (kind == SYM_LIST)) )
    {
        reportError(parserP->compP, tokenP->pos, "'%s' is %s, which has no value, so it cannot be in the value list",
            tokenP->textP, symbolText(parserP->compP, formalP));
        formalP->byValue = false;
    }
}

// Reads the value part and the specifications of a procedure.
// Returns false if part of them could not be read.
static bool
parseSpecifications(Parser *parserP, Scope *formalsP)
{
SymbolKind kind;
Type type;
Token token;
Symbol *formalP;
SourcePos ownPos;
bool isOwn;
bool isValuePart;
bool hadValues;
bool hadSpecifier;
bool ok;

    kind = SYM_ERROR;
    type = TYPE_ERROR;
    hadValues = false;
    hadSpecifier = false;
    ok = true;
    for( ; ; )
    {
        // The procedure's body can begin here, with a label.
        labelNext(parserP);
        ownPos = peekPos(parserP);
        isOwn = accept(parserP, TK_OWN);
        isValuePart = (peekKind(parserP) == TK_VALUE);
        if( isValuePart )
        {
            if( hadValues || hadSpecifier )
            {
                syntaxError(parserP, hadValues?"a procedure can have only one value list":
                    "the value list must be before the specifications");
            }
            take(parserP);
            hadValues = true;
        }
        else if( takeSpecifier(parserP, &kind, &type) )
        {
            hadSpecifier = true;
        }
        else
        {
            if( isOwn )
            {
                syntaxError(parserP, "expected an array's specification after 'own'");
            }
            return( ok );
        }
        if( isOwn && (isValuePart || (kind != SYM_ARRAY)) )
        {
            reportError(parserP->compP, ownPos, "only an array can be specified as 'own'");
            isOwn = false;
        }
        do
        {
            if( !takeName(parserP, &token) )
            {
                break;
            }
            if( !isValuePart )
            {
                specifyFormal(parserP, formalsP, &token, kind, type);
                if( isOwn && (formalP = findInScope(formalsP, token.textP)) )
                {
                    formalP->needsOwn = true;
                }
                continue;
            }
            if( (formalP = findInScope(formalsP, token.textP)) )
            {
                formalP->byValue = true;
            }
            else
            {
                reportError(parserP->compP, token.pos,
                    "'%s' is in the value list but is not a formal parameter", token.textP);
            }
        } while( accept(parserP, TK_COMMA) );
        ok = endHeadingPart(parserP, "expected ',' or ';'") && ok;
    }
}

// Returns true if the word "forward" is in the place of a procedure's body.
static bool
isForward(Parser *parserP)
{
TokenKind nextKind;

    if( peekKind(parserP) == TK_FORWARD )
    {
        return( true );
    }
    if( (peekAt(parserP, 0)->addedKind != TK_FORWARD)
        || findSymbol(parserP->scopeP, lexPeek(&parserP->lexer, 0)->textP) )
    {
        return( false );
    }
    nextKind = lexPeek(&parserP->lexer, 1)->kind;
    return( (nextKind == TK_SEMICOLON) || (nextKind == TK_END) );
}

// Returns true if the text has the form of a C name.
static bool
isCName(const char *textP)
{
    if( !isalpha((unsigned char)*textP) && (*textP != '_') )
    {
        return( false );
    }
    for( ; *textP; textP++ )
    {
        if( !isalnum((unsigned char)*textP) && (*textP != '_') )
        {
            return( false );
        }
    }
    return( true );
}

// Reads a procedure's body that is C from the word "external" onwards.
// Notes:
// - Each parameter is marked as passed by value so that the later passes see
//   none that are by name.
static void
parseExternal(Parser *parserP, Node *nodeP)
{
Symbol *procedureP;
Symbol *formalP;
Node *nameP;

    take(parserP);
    procedureP = nodeP->symbolP;
    nodeP->kind = NODE_EXTERNAL;
    procedureP->givesValue = true;
    nameP = parseString(parserP);
    procedureP->cNameP = nameP->stringP;
    if( !isCName(nameP->stringP) )
    {
        reportError(parserP->compP, nameP->pos, "the string after 'external' must be a C name");
    }
    if( accept(parserP, TK_COMMA) )
    {
        if( peekKind(parserP) != TK_STRING )
        {
            syntaxError(parserP, "expected a string, the name of a C header");
        }
        procedureP->headerP = parseString(parserP)->stringP;
    }
    for( formalP = procedureP->formalsP->symbolsP; formalP; formalP = formalP->nextP )
    {
        if( (formalP->kind == SYM_ERROR) || (formalP->kind == SYM_UNSPECIFIED) )
        {
            continue;
        }
        if( (formalP->kind != SYM_VARIABLE) && (formalP->kind != SYM_ARRAY) && (formalP->kind != SYM_STRING)
            && (formalP->kind != SYM_FILE) )
        {
            reportError(parserP->compP, formalP->pos, "'%s' is %s, which cannot be given to C", formalP->nameP,
                symbolText(parserP->compP, formalP));
        }
        else if( (formalP->kind == SYM_ARRAY) && formalP->byValue )
        {
            reportError(parserP->compP, formalP->pos, "'%s' cannot be in the value list, since C is given the array itself",
                formalP->nameP);
        }
        formalP->byAddress = (formalP->kind == SYM_VARIABLE) && !formalP->byValue;
        formalP->byValue = formalP->byValue || formalP->byAddress;
    }
    procedureP->nextListedP = parserP->compP->externalsP;
    parserP->compP->externalsP = procedureP;
}

// Reads a procedure declaration from the word "procedure" on.
static Node *
parseProcedure(Parser *parserP, SourcePos pos, Type type)
{
Node *nodeP;
Token token;
Symbol *procedureP;
Symbol *formalP;
Scope *outerP;
bool specified;

    nodeP = newNode(parserP->compP, NODE_PROCEDURE, pos);
    outerP = parserP->scopeP;
    take(parserP);
    if( takeName(parserP, &token) )
    {
        procedureP = declareSymbol(parserP->compP, outerP, token.textP, SYM_PROCEDURE, type, token.pos);
    }
    else
    {
        // No use can have an empty name so this one is never found.
        procedureP = addSymbol(parserP->compP, outerP, "", SYM_PROCEDURE, type, pos);
        procedureP->givesValue = true;
    }
    nodeP->symbolP = procedureP;
    procedureP->nodeP = nodeP;
    procedureP->parameterCount = 0;
    procedureP->formalsP = newScope(parserP->compP, SCOPE_FORMALS, outerP);
    procedureP->formalsP->procedureP = procedureP;
    // The body's first symbol is looked at while the specifications are read.
    parserP->scopeP = procedureP->formalsP;
    specified = (peekKind(parserP) != TK_LPAREN) || parseFormals(parserP, procedureP);
    specified = endHeadingPart(parserP, "expected ';' after a procedure's heading") && specified;
    specified = parseSpecifications(parserP, procedureP->formalsP) && specified;
    if( isForward(parserP) )
    {
        // The procedure is found wherever it is so nothing is left of this.
        noteEarlyWord(parserP, true);
        take(parserP);
        dropLast(outerP, procedureP);
        parserP->scopeP = outerP;
        return( nodeHere(parserP, NODE_DUMMY) );
    }
    for( formalP = procedureP->formalsP->symbolsP; formalP; formalP = formalP->nextP )
    {
        if( formalP->needsOwn && (peekAdded(parserP) != TK_EXTERNAL) )
        {
            reportError(parserP->compP, formalP->pos, "'%s' can be specified as 'own' only if the body is 'external'",
                formalP->nameP);
        }
    }
    if( !specified )
    {
        for( formalP = procedureP->formalsP->symbolsP; formalP; formalP = formalP->nextP )
        {
            if( formalP->kind == SYM_UNSPECIFIED )
            {
                formalP->kind = SYM_ERROR;
            }
        }
    }
    if( peekAdded(parserP) == TK_EXTERNAL )
    {
        parseExternal(parserP, nodeP);
        parserP->scopeP = outerP;
        return( nodeP );
    }
    nodeP->scopeP = newScope(parserP->compP, SCOPE_BODY, procedureP->formalsP);
    parserP->scopeP = nodeP->scopeP;
    addKid(nodeP, parseStatement(parserP, false));
    parserP->scopeP = outerP;
    return( nodeP );
}

// Reads an interrupt procedure from the word "interrupt" on.
static Node *
parseInterrupt(Parser *parserP)
{
Node *nodeP;
Symbol *procedureP;
SourcePos pos;
int channel;

    pos = peekPos(parserP);
    take(parserP);
    channel = -1;
    if( peekKind(parserP) == TK_INTEGER )
    {
        channel = (int)peekAt(parserP, 0)->intValue;
        if( channel >= CHANNELS )
        {
            reportError(parserP->compP, pos, "a break's channel must be from 0 to %d", CHANNELS - 1);
            channel = 0;
        }
        take(parserP);
    }
    if( peekKind(parserP) != TK_PROCEDURE )
    {
        syntaxError(parserP, "expected 'procedure' after 'interrupt'");
        skipToRestart(parserP, true);
        return( nodeHere(parserP, NODE_DUMMY) );
    }
    nodeP = parseProcedure(parserP, pos, TYPE_NONE);
    procedureP = nodeP->symbolP;
    if( !procedureP )
    {
        reportError(parserP->compP, pos, "an interrupt procedure is never called, so it needs no 'forward'");
        return( nodeP );
    }
    if( procedureP->cNameP )
    {
        reportError(parserP->compP, pos, "an interrupt procedure cannot be 'external'");
        return( nodeP );
    }
    if( procedureP->parameterCount )
    {
        reportError(parserP->compP, pos, "an interrupt procedure cannot have parameters");
    }
    if( parserP->compP->isLinux )
    {
        reportError(parserP->compP, pos, "an interrupt procedure runs only on a PDP-1");
    }
    procedureP->isInterrupt = true;
    procedureP->channel = channel;
    procedureP->nextListedP = parserP->compP->interruptsP;
    parserP->compP->interruptsP = procedureP;
    return( nodeP );
}

// Reads the declarations of an included file into the block from the word "include" onwards.
// Notes:
// - Nothing past the file's name has been looked at so this lexer can be suspended
//   while another reads the file.
static void
parseInclude(Parser *parserP, Node *blockP)
{
Lexer outer;
SourceFile *fileP;
const SourceFile *openP;
SourcePos pos;
Token token;

    take(parserP);
    pos = peekPos(parserP);
    if( peekKind(parserP) != TK_STRING )
    {
        syntaxError(parserP, "expected a string, the name of a file");
        return;
    }
    token = take(parserP);
    if( !blockP || parserP->stopped )
    {
        return;
    }
    if( parserP->included == MAX_INCLUDED )
    {
        giveUp(parserP, pos, MAX_INCLUDED, "files include each other more than %d deep here, does one include itself?");
        return;
    }
    if( !(fileP = findSource(parserP->compP, parserP->lexer.fileP, token.stringP)) )
    {
        reportError(parserP->compP, pos, "cannot read \"%s\": %s", token.stringP, strerror(errno));
        return;
    }
    fileP->includerP = parserP->lexer.fileP;
    for( openP = fileP->includerP; openP; openP = openP->includerP )
    {
        if( !strcmp(openP->nameP, fileP->nameP) )
        {
            reportError(parserP->compP, pos, "\"%s\" is being read already, a file cannot include itself", token.stringP);
            return;
        }
    }
    outer = parserP->lexer;
    parserP->included++;
    lexStart(&parserP->lexer, parserP->compP, fileP);
    while( peekKind(parserP) != TK_EOF )
    {
        if( isDeclarator(parserP) )
        {
            parseIntoBlock(parserP, blockP);
        }
        else if( peekKind(parserP) != TK_SEMICOLON )
        {
            syntaxError(parserP, "an included file can hold only declarations");
            skipToRestart(parserP, true);
            if( !isDeclarator(parserP) && (peekKind(parserP) != TK_SEMICOLON) )
            {
                take(parserP);
                continue;
            }
        }
        if( !accept(parserP, TK_SEMICOLON) && (peekKind(parserP) != TK_EOF) )
        {
            syntaxError(parserP, "expected ';' after a declaration");
            skipToRestart(parserP, true);
        }
    }
    lexStop(&parserP->lexer);
    parserP->included--;
    parserP->lexer = outer;
    if( parserP->stopped )
    {
        lexAbandon(&parserP->lexer);
    }
}

// Reads one declaration of a block or those of an included file and adds them to it.
static void
parseIntoBlock(Parser *parserP, Node *blockP)
{
    if( peekAdded(parserP) == TK_INCLUDE )
    {
        parseInclude(parserP, blockP);
        return;
    }
    addKid(blockP, parseDeclaration(parserP));
}

// Reads what is in parentheses after a file's or a device's name as c1
// writes it with prefixP before each part.
// Returns NULL if there is none or if it is wrong.
static const char *
parseArguments(Parser *parserP, const char *prefixP)
{
const char *textP;
Token token;
SourcePos pos;

    pos = peekPos(parserP);
    if( !accept(parserP, TK_LPAREN) )
    {
        return( NULL );
    }
    textP = "";
    do
    {
        token = *peekAt(parserP, 0);
        if( (token.kind != TK_NAME) && (token.kind != TK_INTEGER) )
        {
            syntaxError(parserP, "expected an option of c1's, a word or a number");
            return( NULL );
        }
        take(parserP);
        textP = arenaPrint(&parserP->compP->arena, "%s%s%s", textP, (*textP || (*prefixP == ','))?",":"", token.textP);
        if( accept(parserP, TK_EQUAL) )
        {
            token = *peekAt(parserP, 0);
            if( token.kind != TK_INTEGER )
            {
                syntaxError(parserP, "expected a number after '='");
                return( NULL );
            }
            take(parserP);
            textP = arenaPrint(&parserP->compP->arena, "%s=%s", textP, token.textP);
        }
    } while( accept(parserP, TK_COMMA) );
    expectClose(parserP, TK_RPAREN, "expected ',' or ')' after an option");
    if( strlen(textP) > MAX_OPTIONS )
    {
        reportError(parserP->compP, pos, "the options are more than %d characters", MAX_OPTIONS);
        return( NULL );
    }
    return( textP );
}

// Reads the length of a file's records from the bracket onwards.
static void
parseRecord(Parser *parserP, FileFacts *fileP)
{
Token *tokenP;
int most;

    take(parserP);
    tokenP = peekAt(parserP, 0);
    if( tokenP->kind != TK_INTEGER )
    {
        syntaxError(parserP, "expected the words of a record, an integer written as a number");
        return;
    }
    fileP->record = tokenP->intValue;
    most = parserP->compP->isNative?MAX_NATIVE_RECORD:MAX_RECORD;
    if( (fileP->record < 1) || (fileP->record > most) )
    {
        reportError(parserP->compP, tokenP->pos, "a record must have from 1 to %d words", most);
        fileP->record = 1;
    }
    take(parserP);
    expectClose(parserP, TK_RBRACKET, "expected ']'");
}

// Reports a file's name that does not suit what the file is.
static void
checkFileName(Parser *parserP, const FileFacts *fileP, SourcePos pos)
{
    if( !*fileP->nameP || !strcmp(fileP->nameP, "console") )
    {
        reportError(parserP->compP, pos, *fileP->nameP?"the console is the file 'console', which is declared already":
            "a file's name cannot be empty");
    }
    else if( isRaw(fileP->nameP) && !fileP->record )
    {
        reportError(parserP->compP, pos,
            "\"%s\" has no file name in it, so it can be only a file of records, as in [256]", fileP->nameP);
    }
    else if( isRaw(fileP->nameP) && isOnDevice(fileP->nameP, "microtape") && (fileP->record % TAPE_BLOCK) )
    {
        reportError(parserP->compP, pos, "a record of a microtape must be a multiple of %d words", TAPE_BLOCK);
    }
    else
    {
        needFileDevices(parserP->compP, pos, fileP->nameP);
    }
}

// Reads a file declaration from the word "file" on.
static Node *
parseFiles(Parser *parserP)
{
Node *nodeP;
Node *kidP;
FileFacts *fileP;
Symbol *symbolP;
TokenKind direction;
SourcePos namePos;

    nodeP = nodeHere(parserP, NODE_FILES);
    take(parserP);
    newNameNext(parserP);
    direction = peekAdded(parserP);
    if( (direction == TK_IN) || (direction == TK_OUT) )
    {
        take(parserP);
    }
    do
    {
        if( !parseDeclaredNames(parserP, nodeP, SYM_FILE, TYPE_FILE, false, true) )
        {
            skipToRestart(parserP, true);
            break;
        }
        kidP = nodeP->lastKidP;
        symbolP = kidP->symbolP;
        fileP = symbolP->fileP = arenaAlloc(&parserP->compP->arena, sizeof(FileFacts));
        fileP->canRead = (direction != TK_OUT);
        fileP->canWrite = (direction != TK_IN);
        namePos = peekPos(parserP);
        if( peekKind(parserP) == TK_STRING )
        {
            fileP->nameP = parseString(parserP)->stringP;
        }
        fileP->optionsP = parseArguments(parserP, ",");
        if( peekKind(parserP) == TK_LBRACKET )
        {
            parseRecord(parserP, fileP);
        }
        if( fileP->nameP )
        {
            checkFileName(parserP, fileP, namePos);
        }
        if( !parserP->scopeP->firstFileP )
        {
            parserP->scopeP->firstFileP = symbolP;
        }
        parserP->scopeP->lastFileP = symbolP;
    } while( accept(parserP, TK_COMMA) );
    return( nodeP );
}

// Reads a format declaration from the word "format" on.
// Notes:
// - A format's text is not made from the program's symbols so nothing past its
//   opening parenthesis can have been looked at.
static Node *
parseFormats(Parser *parserP)
{
Node *nodeP;
SourcePos pos;

    nodeP = nodeHere(parserP, NODE_FORMATS);
    take(parserP);
    do
    {
        if( !parseDeclaredNames(parserP, nodeP, SYM_FORMAT, TYPE_FORMAT, false, true) )
        {
            skipToRestart(parserP, true);
            break;
        }
        pos = peekPos(parserP);
        if( !expect(parserP, TK_LPAREN, "expected '(' and the format") )
        {
            break;
        }
        if( parserP->lexer.count )
        {
            // Its text would have been read by the rules of the program.
            reportError(parserP->compP, pos, "a format declaration cannot be in the text of a definition");
            nodeP->lastKidP->symbolP->kind = SYM_ERROR;
            skipToRestart(parserP, false);
            break;
        }
        nodeP->lastKidP->symbolP->formatP = readFormat(&parserP->lexer, pos);
    } while( accept(parserP, TK_COMMA) );
    return( nodeP );
}

// Reads a list declaration from the word "list" on.
// Each list is a procedure with no parameters whose body is its elements.
static Node *
parseLists(Parser *parserP)
{
Node *nodeP;
Node *kidP;
Node *bodyP;
Symbol *symbolP;
Scope *outerP;
Token token;

    nodeP = nodeHere(parserP, NODE_LISTS);
    take(parserP);
    outerP = parserP->scopeP;
    do
    {
        kidP = nodeHere(parserP, NODE_PROCEDURE);
        if( !takeName(parserP, &token) )
        {
            skipToRestart(parserP, true);
            break;
        }
        symbolP = declareSymbol(parserP->compP, outerP, token.textP, SYM_LIST, TYPE_LIST, token.pos);
        symbolP->nodeP = kidP;
        symbolP->givesValue = true;
        symbolP->parameterCount = 0;
        symbolP->formalsP = newScope(parserP->compP, SCOPE_FORMALS, outerP);
        symbolP->formalsP->procedureP = symbolP;
        kidP->symbolP = symbolP;
        kidP->scopeP = newScope(parserP->compP, SCOPE_BODY, symbolP->formalsP);
        parserP->scopeP = kidP->scopeP;
        bodyP = nodeHere(parserP, NODE_COMPOUND);
        if( expect(parserP, TK_LPAREN, "expected '(' and the list's elements") )
        {
            do
            {
                addKid(bodyP, parseListElement(parserP));
            } while( accept(parserP, TK_COMMA) );
            expectClose(parserP, TK_RPAREN, "expected ',' or ')' in a list");
        }
        parserP->scopeP = outerP;
        addKid(kidP, bodyP);
        addKid(nodeP, kidP);
    } while( accept(parserP, TK_COMMA) );
    return( nodeP );
}

// Reads a device declaration from the word "device" on.
// It leaves nothing in the tree.
static Node *
parseDevices(Parser *parserP)
{
Token token;
const char *argumentsP;

    take(parserP);
    parserP->compP->namesDevices = true;
    do
    {
        if( !takeName(parserP, &token) )
        {
            break;
        }
        argumentsP = parseArguments(parserP, "");
        if( !isDevice(token.textP) )
        {
            reportError(parserP->compP, token.pos, "'%s' is not a device of c1's", token.textP);
            continue;
        }
        needDevice(parserP->compP, token.textP, argumentsP);
    } while( accept(parserP, TK_COMMA) );
    return( nodeHere(parserP, NODE_DUMMY) );
}

// Reads the names of a definition's parameters from the opening bracket on.
// Returns how many there are and the names in *namesPPP.
static int
parseDefineFormals(Parser *parserP, const char ***namesPPP)
{
TokenKind closeKind;
Token token;
size_t capacity;
int count;
int i;

    closeKind = (peekKind(parserP) == TK_LPAREN)?TK_RPAREN:TK_RBRACKET;
    capacity = 0;
    count = 0;
    do
    {
        // Takes the bracket the first time and a "," after that.
        take(parserP);
        if( !takeName(parserP, &token) )
        {
            break;
        }
        for( i = 0; (i < count) && strcmp((*namesPPP)[i], token.textP); i++ )
        {
        }
        if( i < count )
        {
            reportError(parserP->compP, token.pos, "'%s' is a parameter of this definition twice", token.textP);
        }
        *namesPPP = growArray(*namesPPP, &capacity, (size_t)count + 1, sizeof(char *));
        (*namesPPP)[count++] = token.textP;
    } while( peekKind(parserP) == TK_COMMA );
    expectClose(parserP, closeKind, "expected ',' or a closing bracket after a parameter of a definition");
    return( count );
}

// Reads a definition's text up to and with the "#" that ends it.
static void
parseText(Parser *parserP, Symbol *symbolP, const char **namesPP)
{
TokenList list = { NULL, 0, 0 };
Define *defineP;
Token token;
int i;

    defineP = symbolP->defineP;
    parserP->lexer.inText = true;
    for( ; ; )
    {
        token = lexNext(&parserP->lexer);
        parserP->taken++;
        if( (token.kind == TK_HASH) || (token.kind == TK_EOF) )
        {
            break;
        }
        if( (token.kind == TK_END) && !token.chainP )
        {
            lexEndComment(&parserP->lexer, token.pos, true);
        }
        for( i = 0; (i < defineP->parameters) && (token.kind == TK_NAME); i++ )
        {
            if( !strcmp(namesPP[i], token.textP) )
            {
                token.parameter = i + 1;
            }
        }
        addToken(&list, &token);
    }
    parserP->lexer.inText = false;
    if( (token.kind == TK_EOF) && !parserP->stopped )
    {
        reportError(parserP->compP, symbolP->pos, "the text of '%s' has no '#' to end it, the rest is not read",
            symbolP->nameP);
        parserP->stopped = true;
        list.count = 0;
    }
    defineP->count = list.count;
    defineP->tokensP = arenaAlloc(&parserP->compP->arena, (list.count + 1) * sizeof(Token));
    if( list.count )
    {
        memcpy(defineP->tokensP, list.tokensP, list.count * sizeof(Token));
    }
    free(list.tokensP);
}

// Reads a define declaration from the word "define" on.
// It leaves nothing in the tree.
static Node *
parseDefines(Parser *parserP)
{
Token token;
Symbol *symbolP;
const char **namesPP;

    if( peekAt(parserP, 0)->chainP )
    {
        syntaxError(parserP, "a definition cannot be in the text of another");
        // The word begins a declaration so skipping would stop at it.
        take(parserP);
        skipToRestart(parserP, false);
        return( nodeHere(parserP, NODE_DUMMY) );
    }
    take(parserP);
    do
    {
        if( !takeName(parserP, &token) )
        {
            skipToRestart(parserP, true);
            break;
        }
        symbolP = declareSymbol(parserP->compP, parserP->scopeP, token.textP, SYM_DEFINE, TYPE_ERROR, token.pos);
        symbolP->defineP = arenaAlloc(&parserP->compP->arena, sizeof(Define));
        namesPP = NULL;
        if( (peekKind(parserP) == TK_LPAREN) || (peekKind(parserP) == TK_LBRACKET) )
        {
            symbolP->defineP->parameters = parseDefineFormals(parserP, &namesPP);
        }
        if( expect(parserP, TK_EQUAL, "expected '=' and the text of the definition") )
        {
            parserP->hasDefines = true;
            parseText(parserP, symbolP, namesPP);
        }
        else
        {
            symbolP->kind = SYM_ERROR;
            skipToRestart(parserP, false);
        }
        free(namesPP);
    } while( accept(parserP, TK_COMMA) );
    return( nodeHere(parserP, NODE_DUMMY) );
}

// Reads a label declaration from the word "label" on.
// It leaves nothing since each label is declared where it is.
static Node *
parseLabelNames(Parser *parserP)
{
Token token;

    take(parserP);
    do
    {
        if( !takeName(parserP, &token) )
        {
            break;
        }
    } while( accept(parserP, TK_COMMA) );
    return( nodeHere(parserP, NODE_DUMMY) );
}

// Reads one declaration without the ";" after it.
static Node *
parseDeclaration(Parser *parserP)
{
Node *nodeP;
SourcePos pos;
Type type;
bool isOwn;

    switch( peekAdded(parserP) )
    {
    case TK_FILE:
        return( parseFiles(parserP) );
    case TK_FORMAT:
        return( parseFormats(parserP) );
    case TK_LISTWORD:
        return( parseLists(parserP) );
    case TK_DEVICE:
        return( parseDevices(parserP) );
    case TK_DEFINE:
        return( parseDefines(parserP) );
    case TK_INTERRUPT:
        return( parseInterrupt(parserP) );
    case TK_INCLUDE:
        // It is in the wrong place, which has been reported.
        parseInclude(parserP, NULL);
        return( nodeHere(parserP, NODE_DUMMY) );
    default:
        break;
    }
    if( peekKind(parserP) == TK_LABEL )
    {
        return( parseLabelNames(parserP) );
    }
    pos = peekPos(parserP);
    isOwn = accept(parserP, TK_OWN);
    type = TYPE_NONE;
    if( peekAdded(parserP) == TK_LONG )
    {
        take(parserP);
        expect(parserP, TK_REALWORD, "expected 'real' after 'long'");
        type = TYPE_LONG;
    }
    switch( (type == TYPE_LONG)?TK_NONE:peekKind(parserP) )
    {
    case TK_INTEGERWORD:
        type = TYPE_INTEGER;
        break;
    case TK_REALWORD:
        type = TYPE_REAL;
        break;
    case TK_BOOLEANWORD:
        type = TYPE_BOOLEAN;
        break;
    default:
        break;
    }
    if( (type != TYPE_NONE) && (type != TYPE_LONG) )
    {
        take(parserP);
    }
    newNameNext(parserP);
    if( isOwn && ((peekKind(parserP) == TK_PROCEDURE) || (peekKind(parserP) == TK_SWITCH)) )
    {
        syntaxError(parserP, "only variables and arrays can be 'own'");
    }
    if( accept(parserP, TK_ARRAY) )
    {
        return( parseArrays(parserP, pos, (type == TYPE_NONE)?TYPE_REAL:type, isOwn) );
    }
    if( peekKind(parserP) == TK_PROCEDURE )
    {
        return( parseProcedure(parserP, pos, type) );
    }
    if( (peekKind(parserP) == TK_SWITCH) && (type == TYPE_NONE) )
    {
        return( parseSwitch(parserP) );
    }
    nodeP = newNode(parserP->compP, NODE_VARIABLES, pos);
    if( type == TYPE_NONE )
    {
        syntaxError(parserP, "expected a type or 'array' after 'own'");
        skipToRestart(parserP, true);
    }
    else if( !parseDeclaredNames(parserP, nodeP, SYM_VARIABLE, type, isOwn, false) )
    {
        skipToRestart(parserP, true);
    }
    return( nodeP );
}

// Reads the entire program and returns its tree.
// What could not be read is reported and left out.
Node *
parseProgram(Compiler *compP, SourceFile *fileP)
{
Parser parser;
Node *labelsP;
Node *lastP;
Node *programP;

    memset(&parser, 0, sizeof(parser));
    parser.compP = compP;
    parser.scopeP = compP->programP;
    parser.errorAt = -1;
    parser.plainAt = -1;
    parser.lastEarlyPP = &parser.earlyWordsP;
    lexStart(&parser.lexer, compP, fileP);
    labelsP = parseLabels(&parser, &lastP);
    if( peekKind(&parser) != TK_BEGIN )
    {
        syntaxError(&parser, "a program must be a block or compound statement, from 'begin' to 'end'");
        while( (peekKind(&parser) != TK_BEGIN) && (peekKind(&parser) != TK_EOF) )
        {
            take(&parser);
        }
    }
    programP = (peekKind(&parser) == TK_BEGIN)?parseBegin(&parser):nodeHere(&parser, NODE_DUMMY);
    if( labelsP )
    {
        addKid(lastP, programP);
        programP = labelsP;
    }
    accept(&parser, TK_SEMICOLON);
    if( peekKind(&parser) == TK_END )
    {
        syntaxError(&parser, "the program ended before this, with the 'end' of its first 'begin'");
    }
    else if( peekKind(&parser) != TK_EOF )
    {
        syntaxError(&parser, "expected nothing after the program's 'end'");
    }
    checkEarlyWords(&parser);
    lexStop(&parser.lexer);
    return( programP );
}
