// parse.c - parses modules, blocks and expressions into trees.
// A function that parses something begins at the current lexeme, and leaves the lexeme after
// what it parsed current.
// After a syntax error no other is reported until recover() has skipped to the end
// of the declaration or action.

#include <string.h>

#include "bliss.h"
#include "chars.h"
#include "condition.h"
#include "constant.h"
#include "declare.h"
#include "macro.h"
#include "parse.h"
#include "structure.h"
#include "symbols.h"

// The priorities of the operators, from the lowest.
typedef enum Priority
{
    PRIORITY_NONE,
    PRIORITY_ASSIGN,
    PRIORITY_XOR,
    PRIORITY_OR,
    PRIORITY_AND,
    PRIORITY_NOT,
    PRIORITY_RELATION,
    PRIORITY_ADD,
    PRIORITY_MULTIPLY,
    PRIORITY_SHIFT,
    PRIORITY_SIGN,
    PRIORITY_FETCH
} Priority;

typedef struct BinaryOperator
{
    int code;
    Priority priority;
    Operator op;
} BinaryOperator;

static const BinaryOperator gBinaries[] =
{
    { '=', PRIORITY_ASSIGN, OP_ADD },
    { KW_XOR, PRIORITY_XOR, OP_XOR }, { KW_EQV, PRIORITY_XOR, OP_EQV },
    { KW_OR, PRIORITY_OR, OP_OR }, { KW_AND, PRIORITY_AND, OP_AND },
    { KW_EQL, PRIORITY_RELATION, OP_EQL }, { KW_EQLU, PRIORITY_RELATION, OP_EQL },
    { KW_EQLA, PRIORITY_RELATION, OP_EQL },
    { KW_NEQ, PRIORITY_RELATION, OP_NEQ }, { KW_NEQU, PRIORITY_RELATION, OP_NEQ },
    { KW_NEQA, PRIORITY_RELATION, OP_NEQ },
    { KW_LSS, PRIORITY_RELATION, OP_LSS }, { KW_LSSA, PRIORITY_RELATION, OP_LSS },
    { KW_LSSU, PRIORITY_RELATION, OP_LSSU },
    { KW_LEQ, PRIORITY_RELATION, OP_LEQ }, { KW_LEQA, PRIORITY_RELATION, OP_LEQ },
    { KW_LEQU, PRIORITY_RELATION, OP_LEQU },
    { KW_GTR, PRIORITY_RELATION, OP_GTR }, { KW_GTRA, PRIORITY_RELATION, OP_GTR },
    { KW_GTRU, PRIORITY_RELATION, OP_GTRU },
    { KW_GEQ, PRIORITY_RELATION, OP_GEQ }, { KW_GEQA, PRIORITY_RELATION, OP_GEQ },
    { KW_GEQU, PRIORITY_RELATION, OP_GEQU },
    { '+', PRIORITY_ADD, OP_ADD }, { '-', PRIORITY_ADD, OP_SUB },
    { '*', PRIORITY_MULTIPLY, OP_MUL }, { '/', PRIORITY_MULTIPLY, OP_DIV },
    { KW_MOD, PRIORITY_MULTIPLY, OP_MOD },
    { '^', PRIORITY_SHIFT, OP_SHIFT }
};

static Node *parseOperators(Compiler *compP, Priority lowest);
static Node *parseTail(Compiler *compP, Node *leftP, Priority lowest);
static Node *parseBlock(Compiler *compP, Label *labelP);

// Reports that the current lexeme is not what is needed.
void
syntaxError(Compiler *compP, const char *wantedP)
{
    if( !compP->isRecovering )
    {
        reportError(compP, compP->lexer.token.pos, "%s is needed, not %s", wantedP, lexTokenText(compP));
    }
    compP->isRecovering = true;
}

// Returns true and goes past the current lexeme if it has this code, else false.
bool
acceptToken(Compiler *compP, int code)
{
    if( compP->lexer.token.code != code )
    {
        return( false );
    }
    lexAdvance(compP);
    return( true );
}

// Returns true and goes past the current lexeme if it has this code.
// It returns false after reporting an error if it has another.
bool
expectToken(Compiler *compP, int code)
{
    if( !acceptToken(compP, code) )
    {
        syntaxError(compP, lexCodeText(compP, code));
        return( false );
    }
    return( true );
}

// Goes past a name and returns it, or NULL after reporting an error if there is none.
const char *
expectName(Compiler *compP, SourcePos *posP)
{
const char *nameP;

    *posP = compP->lexer.token.pos;
    nameP = compP->lexer.token.nameP;
    if( compP->lexer.token.code != LEX_NAME )
    {
        if( nameP && !compP->isRecovering )
        {
            reportError(compP, *posP, "'%s' is a reserved word, so it cannot be a name", nameP);
            compP->isRecovering = true;
        }
        syntaxError(compP, "a name");
        return( NULL );
    }
    lexAdvance(compP);
    return( nameP );
}

// Returns true if a lexeme ends a block or a set of actions.
static bool
isCloser(int code)
{
    return( (code == KW_END) || (code == ')') || (code == KW_TES) || (code == KW_ELUDOM) || (code == LEX_END) );
}

// Skips what is left of a declaration or an action after a syntax error, up to its
// semicolon or the end of its block.
void
recover(Compiler *compP)
{
int depth;
int code;

    for( depth = 0; ; lexAdvance(compP) )
    {
        code = compP->lexer.token.code;
        if( (depth == 0) && (code == ')') && (compP->lexer.parens >= compP->parens) )
        {
            // This parenthesis ends the actuals or initial values that the error is in.
            continue;
        }
        if( (code == KW_MACRO) || (code == KW_KEYWORDMACRO) )
        {
            skipMacros(compP);
            code = compP->lexer.token.code;
        }
        if( (code == LEX_END) || (code == KW_ELUDOM) || ((depth == 0) && ((code == ';') || isCloser(code))) )
        {
            break;
        }
        if( (code == KW_BEGIN) || (code == '(') || (code == KW_SET) )
        {
            depth++;
        }
        else if( isCloser(code) )
        {
            depth--;
        }
    }
    // At the end of the file every closing word would be missed again.
    compP->isRecovering = (code == LEX_END);
    // A parenthesis that the error left open does not count.
    compP->lexer.parens = (code == ';')?compP->parens:compP->lexer.parens;
}

// Skips to the parenthesis that ends a list.
void
skipList(Compiler *compP)
{
int depth;

    for( depth = 0; compP->lexer.token.code != LEX_END; lexAdvance(compP) )
    {
        if( compP->lexer.token.code == '(' )
        {
            depth++;
        }
        else if( (compP->lexer.token.code == ')') && (depth-- == 0) )
        {
            break;
        }
    }
}

// Ends a scope, and reports the names that were only declared FORWARD in it.
void
closeScope(Compiler *compP)
{
const Symbol *symbolP;

    for( symbolP = compP->scopeP->symbolsP; symbolP; symbolP = symbolP->nextP )
    {
        if( symbolP->objectP && !symbolP->objectP->isDefined && (symbolP->objectP->storage != STORE_EXTERNAL)
            && !symbolP->isHidden && (symbolP->kind != SYM_ERROR) )
        {
            reportError(compP, symbolP->pos, "'%s' is FORWARD, but this block does not declare it again",
                symbolP->nameP);
        }
    }
    popScope(compP);
}

// Reports the use of a register's address.
// The body of a structure needs the address, and its result is checked where it is used.
static void
checkAddress(Compiler *compP, const Node *nodeP)
{
    if( nodeP->kind == NODE_NAME )
    {
        if( (nodeP->objectP->storage == STORE_REGISTER)
            && (!compP->expansionP || (compP->expansionP->baseP != nodeP->objectP)) )
        {
            reportError(compP, nodeP->pos, "'%s' is a REGISTER, which has no address to use as a value",
                nodeP->objectP->nameP);
        }
    }
    else if( (nodeP->kind == NODE_BINARY) && (nodeP->op == OP_ADD) )
    {
        checkAddress(compP, nodeP->leftP);
    }
}

// Returns an expression as the value it has where no field can be used.
// A field reference is then only its address.
Node *
asValue(Compiler *compP, Node *nodeP)
{
    if( nodeP->kind == NODE_FIELD )
    {
        if( !isConstant(nodeP->positionP) || (nodeP->positionP->value != 0) )
        {
            reportError(compP, nodeP->pos, "a field is only fetched or assigned, and elsewhere its position must be 0");
        }
        nodeP = nodeP->leftP;
    }
    checkAddress(compP, nodeP);
    return( nodeP );
}

// Parses an expression that is used as a value.
Node *
parseValue(Compiler *compP)
{
    return( asValue(compP, parseExpression(compP)) );
}

// Parses an expression whose low bit is a test.
static Node *
parseTest(Compiler *compP)
{
Node *testP;

    testP = parseValue(compP);
    if( isConstant(testP) && testP->isNegative )
    {
        reportWarning(compP, testP->pos, "a test of %d looks at its low bit, which is %d in 1's complement",
            signedValue(testP->value), testP->value & 1);
    }
    return( testP );
}

// Parses an expression that the compiler must know, and stores its signed value.
// Returns false after reporting an error if the value is not known, else true.
bool
parseNumber(Compiler *compP, int *numberP)
{
Node *nodeP;

    nodeP = parseValue(compP);
    *numberP = 0;
    if( !isConstant(nodeP) )
    {
        if( !compP->isRecovering )
        {
            reportError(compP, nodeP->pos, "this expression must be a compile-time constant");
        }
        return( false );
    }
    *numberP = signedValue(nodeP->value);
    return( true );
}

// Returns an item for a data segment's words, which is one expression or a group.
InitItem *
newItem(Compiler *compP, Node *valueP, InitItem *groupP, int count)
{
InitItem *itemP;

    itemP = arenaAlloc(&compP->arena, sizeof(InitItem));
    itemP->valueP = valueP;
    itemP->groupP = groupP;
    itemP->count = count;
    return( itemP );
}

// Returns the items for a string's words.
static InitItem *
stringItems(Compiler *compP, const Token *tokenP, int *wordsP)
{
InitItem *firstP;
InitItem **lastPP;
int *packedP;
int i;

    firstP = NULL;
    lastPP = &firstP;
    *wordsP = packString(compP, tokenP, &packedP);
    for( i = 0; i < *wordsP; i++ )
    {
        *lastPP = newItem(compP, makeConstant(compP, tokenP->pos, packedP[i]), NULL, 1);
        lastPP = &(*lastPP)->nextP;
    }
    return( firstP );
}

// Returns a string's value as an expression, which must be of one word.
static Node *
stringValue(Compiler *compP, const Token *tokenP)
{
int *packedP;
int words;

    words = packString(compP, tokenP, &packedP);
    if( words > 1 )
    {
        reportError(compP, tokenP->pos, "the string has %d words, and only a PLIT or INITIAL can hold more than 1",
            words);
    }
    return( makeConstant(compP, tokenP->pos, words?packedP[0]:0) );
}

// Parses one expression or string of a PLIT or INITIAL, and stores how many words it has.
static InitItem *
parseItemValue(Compiler *compP, bool isPermanent, int *wordsP)
{
Token token;
Node *nodeP;

    token = compP->lexer.token;
    *wordsP = 1;
    if( token.code == LEX_STRING )
    {
        lexAdvance(compP);
        if( (compP->lexer.token.code == ',') || (compP->lexer.token.code == ')') )
        {
            return( stringItems(compP, &token, wordsP) );
        }
        nodeP = asValue(compP, parseTail(compP, stringValue(compP, &token), PRIORITY_ASSIGN));
    }
    else
    {
        nodeP = parseValue(compP);
    }
    if( isPermanent && !isLinkTime(nodeP) && !compP->isRecovering )
    {
        reportError(compP, nodeP->pos, "this value must be a link-time constant");
    }
    return( newItem(compP, nodeP, NULL, 1) );
}

// Reports and skips a word for a unit of data that this machine does not have.
static void
refuseUnit(Compiler *compP)
{
    if( (compP->lexer.token.code == KW_LONG) || (compP->lexer.token.code == KW_WORD)
        || (compP->lexer.token.code == KW_BYTE) )
    {
        reportError(compP, compP->lexer.token.pos, "'%s' is only in BLISS-16 and BLISS-32",
            compP->lexer.token.nameP);
        lexAdvance(compP);
    }
}

// Parses the items in parentheses of a PLIT or INITIAL, and stores how many words they have.
InitItem *
parseItems(Compiler *compP, bool isPermanent, int *wordsP)
{
InitItem *firstP;
InitItem **lastPP;
int count;
int words;

    firstP = NULL;
    lastPP = &firstP;
    *wordsP = 0;
    expectToken(compP, '(');
    do
    {
        refuseUnit(compP);
        if( acceptToken(compP, KW_REP) )
        {
            if( parseNumber(compP, &count) && (count < 0) )
            {
                reportError(compP, compP->lexer.lastPos, "REP cannot repeat %d times", count);
                count = 0;
            }
            expectToken(compP, KW_OF);
            *lastPP = newItem(compP, NULL, parseItems(compP, isPermanent, &words), count);
            words *= count;
        }
        else
        {
            *lastPP = parseItemValue(compP, isPermanent, &words);
        }
        *wordsP += words;
        while( *lastPP )
        {
            lastPP = &(*lastPP)->nextP;
        }
    } while( acceptToken(compP, ',') );
    expectToken(compP, ')');
    return( firstP );
}

// Parses a PLIT or UPLIT.
// Returns its address, which is after the count word of a PLIT.
static Node *
parsePlit(Compiler *compP)
{
Object *objectP;
Node *nodeP;
InitItem *countP;
bool hasCount;
int words;
SourcePos pos;

    pos = compP->lexer.token.pos;
    hasCount = (compP->lexer.token.code == KW_PLIT);
    lexAdvance(compP);
    objectP = newObject(compP, "PLIT", pos, STORE_PLIT);
    objectP->isDefined = true;
    objectP->psectP = compP->scopeP->psectsPP[CLASS_PLIT];
    refuseUnit(compP);
    objectP->initP = parseItems(compP, true, &words);
    objectP->words = words;
    nodeP = makeName(compP, pos, objectP);
    if( hasCount )
    {
        countP = newItem(compP, makeConstant(compP, pos, words), NULL, 1);
        countP->nextP = objectP->initP;
        objectP->initP = countP;
        objectP->words++;
        nodeP->offset = 1;
    }
    if( objectP->words == 0 )
    {
        reportError(compP, pos, "the UPLIT has no words");
    }
    keepData(compP, objectP);
    return( nodeP );
}

// Returns true if an actual is left out.
static bool
isActualEmpty(int code)
{
    return( (code == ',') || (code == ';') || (code == ')') );
}

// Parses the output actuals of a call after the semicolon.
static void
parseOutputs(Compiler *compP, Actuals *actualsP)
{
Node *nodeP;

    do
    {
        nodeP = isActualEmpty(compP->lexer.token.code)?NULL:parseExpression(compP);
        if( actualsP->outputs < MAX_OUTPUTS )
        {
            actualsP->outputsPP[actualsP->outputs] = nodeP;
        }
        actualsP->outputs++;
    } while( acceptToken(compP, ',') );
}

// Parses the actuals in parentheses of a call.
void
parseActuals(Compiler *compP, Actuals *actualsP)
{
NodeList inputs;

    memset(actualsP, 0, sizeof(Actuals));
    startList(&inputs);
    expectToken(compP, '(');
    if( acceptToken(compP, ')') )
    {
        return;
    }
    if( compP->lexer.token.code != ';' )
    {
        do
        {
            appendNode(&inputs, isActualEmpty(compP->lexer.token.code)?makeConstant(compP, compP->lexer.token.pos, 0):
                parseValue(compP));
            actualsP->inputs++;
        } while( acceptToken(compP, ',') );
    }
    actualsP->inputsP = inputs.firstP;
    actualsP->outputPos = compP->lexer.token.pos;
    if( acceptToken(compP, ';') )
    {
        parseOutputs(compP, actualsP);
    }
    expectToken(compP, ')');
}

// Parses the operands in parentheses of a function, and stores how many there are.
Node *
parseOperands(Compiler *compP, int *countP)
{
Actuals actuals;

    parseActuals(compP, &actuals);
    if( actuals.outputs )
    {
        reportError(compP, actuals.outputPos, "a predeclared function has no outputs");
    }
    *countP = actuals.inputs;
    return( actuals.inputsP );
}

// Returns a call of the routine at an address.
Node *
makeCall(Compiler *compP, SourcePos pos, Node *addressP, Node *actualsP, bool isNoValue)
{
Node *nodeP;

    if( (addressP->kind == NODE_NAME) && !addressP->objectP->isRoutine )
    {
        reportWarning(compP, pos, "'%s' is data, and this calls a routine at its address", addressP->objectP->nameP);
    }
    nodeP = newNode(compP, NODE_CALL, pos);
    nodeP->leftP = addressP;
    nodeP->listP = actualsP;
    nodeP->isNoValue = isNoValue;
    markNode(nodeP);
    return( nodeP );
}

// Returns a call of a routine of the run-time library.
Node *
makeLibraryCall(Compiler *compP, SourcePos pos, const char *nameP, Node *actualsP)
{
Object *objectP;

    nameP = lexIntern(compP, nameP);
    if( !(objectP = findExternal(compP, nameP)) )
    {
        objectP = newExternal(compP, nameP, pos);
        objectP->isRoutine = true;
    }
    return( makeCall(compP, pos, makeName(compP, pos, objectP), actualsP, false) );
}

// Parses the position, size and extension of a field after its address.
static Node *
parseField(Compiler *compP, Node *addressP)
{
Node *positionP;
Node *sizeP;
SourcePos pos;
int extension;

    pos = compP->lexer.token.pos;
    if( addressP->kind == NODE_FIELD )
    {
        // A structure's body can give a field of the entire word, and another field can follow it.
        if( !isConstant(addressP->positionP) || (addressP->positionP->value != 0) )
        {
            reportError(compP, pos, "a field after another needs that one's position to be 0");
        }
        addressP = addressP->leftP;
    }
    lexAdvance(compP);
    positionP = parseValue(compP);
    expectToken(compP, ',');
    sizeP = parseValue(compP);
    extension = 0;
    if( acceptToken(compP, ',') && parseNumber(compP, &extension) && ((extension < 0) || (extension > 1)) )
    {
        reportError(compP, pos, "a field's sign extension is 0 or 1, not %d", extension);
    }
    expectToken(compP, '>');
    return( compP->isRecovering?addressP:makeField(compP, pos, addressP, positionP, sizeP, extension == 1) );
}

// Parses the call of a predeclared function.
static Node *
parseFunction(Compiler *compP, const Symbol *symbolP, SourcePos pos)
{
Node *nodeP;
Node *operandP;
Node *nextP;
int count;

    if( compP->lexer.token.code != '(' )
    {
        reportError(compP, pos, "the function '%s' needs its operands in parentheses", symbolP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    if( symbolP->function == FUNCTION_CHARS )
    {
        return( parseCharFunction(compP, symbolP, pos) );
    }
    if( symbolP->function == FUNCTION_MACHINE )
    {
        return( parseMachineFunction(compP, symbolP, pos) );
    }
    if( (symbolP->function >= FUNCTION_SIGNAL) && (symbolP->function <= FUNCTION_SETUNWIND) )
    {
        return( parseSignalFunction(compP, symbolP, pos) );
    }
    nodeP = parseOperands(compP, &count);
    if( (symbolP->function == FUNCTION_EXTREME)?(count < 1):(count != 1) )
    {
        reportError(compP, pos, "'%s' has %d operands and needs %s", symbolP->nameP, count,
            (symbolP->function == FUNCTION_EXTREME)?"at least 1":"1");
        return( makeConstant(compP, pos, 0) );
    }
    nextP = nodeP->nextP;
    nodeP->nextP = NULL;
    if( symbolP->function != FUNCTION_EXTREME )
    {
        return( makeUnary(compP, pos, (symbolP->function == FUNCTION_ABS)?NODE_ABS:NODE_SIGN, nodeP) );
    }
    while( (operandP = nextP) )
    {
        nextP = operandP->nextP;
        operandP->nextP = NULL;
        nodeP = makeExtreme(compP, pos, symbolP->op, nodeP, operandP);
        nodeP->nextP = NULL;
    }
    return( nodeP );
}

// Parses a call by the name of a linkage, which has the routine's address first.
static Node *
parseLinkageCall(Compiler *compP, const Linkage *linkageP, SourcePos pos)
{
Actuals actuals;
Node *addressP;

    parseActuals(compP, &actuals);
    if( !(addressP = actuals.inputsP) )
    {
        reportError(compP, pos, "a call by a linkage needs the routine's address first");
        return( makeConstant(compP, pos, 0) );
    }
    actuals.inputsP = addressP->nextP;
    actuals.inputs--;
    addressP->nextP = NULL;
    return( makeLinkedCall(compP, pos, addressP, linkageP, &actuals, false) );
}

// Reports the use of a local in a routine nested inside the one that the local belongs to.
void
checkLevel(Compiler *compP, SourcePos pos, const Symbol *symbolP, const Node *nodeP)
{
    if( (nodeP->kind == NODE_BINARY) && (nodeP->leftP->kind == NODE_FETCH) )
    {
        // A formal of an F10 routine is in the block whose address is passed to the routine.
        nodeP = nodeP->leftP;
    }
    if( nodeP->kind == NODE_FETCH )
    {
        // A bind's value is in a local of its routine.
        nodeP = nodeP->leftP;
    }
    if( (nodeP->kind == NODE_NAME) && isLocalStorage(nodeP->objectP) && (nodeP->objectP->routineP != compP->routineP) )
    {
        reportError(compP, pos, "'%s' belongs to a call of '%s', and a routine inside that cannot use it",
            symbolP->nameP, nodeP->objectP->routineP->objectP->nameP);
    }
}

// Parses a labeled block after its label.
static Node *
parseLabeled(Compiler *compP, Label *labelP, SourcePos pos)
{
    if( compP->lexer.token.code != ':' )
    {
        reportError(compP, pos, "'%s' is a label, and a block with ':' before it is needed", labelP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    lexAdvance(compP);
    if( (compP->lexer.token.code != KW_BEGIN) && (compP->lexer.token.code != '(') )
    {
        syntaxError(compP, "a block after a label");
        return( makeConstant(compP, pos, 0) );
    }
    if( labelP->isUsed )
    {
        reportError(compP, pos, "'%s' is already the label of a block", labelP->nameP);
    }
    if( labelP->routineP == compP->routineP )
    {
        labelP->isUsed = true;
    }
    else
    {
        reportError(compP, pos, "'%s' is a label of another routine", labelP->nameP);
    }
    return( parseBlock(compP, labelP) );
}

// Reports a name that is not declared, once in each scope.
static void
reportUndeclared(Compiler *compP, const char *nameP, SourcePos pos)
{
    reportError(compP, pos, "'%s' is not declared", nameP);
    addSymbol(compP, nameP, pos, SYM_ERROR);
}

// Parses a name with the index, operands or block that belongs to it.
static Node *
parseNamed(Compiler *compP)
{
const char *nameP;
Symbol *symbolP;
Node *nodeP;
const Node *valueP;
Actuals actuals;
SourcePos pos;

    pos = compP->lexer.token.pos;
    nameP = compP->lexer.token.nameP;
    symbolP = findTokenSymbol(compP, &compP->lexer.token);
    if( !symbolP || (symbolP->kind == SYM_UNDECLARED) )
    {
        reportUndeclared(compP, nameP, pos);
        symbolP = findSymbol(compP, nameP);
    }
    // The next lexeme can be %ASSIGN, which changes the name's value.
    valueP = symbolP->valueP;
    lexAdvance(compP);
    nodeP = makeConstant(compP, pos, 0);
    switch( symbolP->kind )
    {
    case SYM_DATA:
    case SYM_ROUTINE:
        nodeP = makeName(compP, pos, symbolP->objectP);
        checkLevel(compP, pos, symbolP, nodeP);
        break;
    case SYM_BIND:
        nodeP = copyNode(compP, pos, valueP);
        checkLevel(compP, pos, symbolP, nodeP);
        if( compP->lexer.token.code == '(' )
        {
            parseActuals(compP, &actuals);
            return( makeLinkedCall(compP, pos, nodeP, symbolP->linkageP?symbolP->linkageP:linkageOf(compP, nodeP), &actuals,
                symbolP->isNoValue) );
        }
        break;
    case SYM_LITERAL:
        return( copyNode(compP, pos, valueP) );
    case SYM_LABEL:
        return( parseLabeled(compP, symbolP->labelP, pos) );
    case SYM_FUNCTION:
        return( parseFunction(compP, symbolP, pos) );
    case SYM_LINKAGE:
        if( compP->lexer.token.code == '(' )
        {
            return( parseLinkageCall(compP, symbolP->linkageP, pos) );
        }
        reportError(compP, pos, "'%s' is a linkage, not a value", nameP);
        break;
    case SYM_ACTUAL:
        nodeP = copyNode(compP, pos, valueP);
        break;
    case SYM_STRUCTURE:
        if( compP->lexer.token.code == '[' )
        {
            return( parseGeneralReference(compP, symbolP->structureP, pos) );
        }
        reportError(compP, pos, "'%s' is a structure, and needs the address and actuals of a reference", nameP);
        break;
    case SYM_FIELD:
    case SYM_FIELD_SET:
        reportError(compP, pos, "'%s' is a field name, and those are only for the actuals of a structure", nameP);
        break;
    case SYM_MACRO:
        reportError(compP, pos, "'%s' is a macro, and a quote function kept it from being expanded", nameP);
        break;
    case SYM_ERROR:
    case SYM_UNDECLARED:
        break;
    }
    if( compP->lexer.token.code == '[' )
    {
        nodeP = parseReference(compP, symbolP, nodeP);
    }
    return( nodeP );
}

// Returns true if a lexeme begins an expression that cannot be an operand without parentheses.
bool
isControl(int code)
{
    switch( code )
    {
    case KW_IF:
    case KW_CASE:
    case KW_SELECT:
    case KW_SELECTA:
    case KW_SELECTU:
    case KW_SELECTONE:
    case KW_SELECTONEA:
    case KW_SELECTONEU:
    case KW_INCR:
    case KW_INCRA:
    case KW_INCRU:
    case KW_DECR:
    case KW_DECRA:
    case KW_DECRU:
    case KW_WHILE:
    case KW_UNTIL:
    case KW_DO:
    case KW_LEAVE:
    case KW_EXITLOOP:
    case KW_RETURN:
    case KW_CODECOMMENT:
        return( true );
    default:
        return( false );
    }
}

// Returns true if a lexeme can begin an expression.
static bool
startsExpression(int code)
{
    switch( code )
    {
    case LEX_NAME:
    case LEX_NUMBER:
    case LEX_STRING:
    case '(':
    case '.':
    case '+':
    case '-':
    case KW_BEGIN:
    case KW_NOT:
    case KW_PLIT:
    case KW_UPLIT:
    case PC_REF:
        return( true );
    default:
        return( isControl(code) );
    }
}

// Parses an operand with the calls and fields after it.
static Node *
parsePrimary(Compiler *compP)
{
Token token;
Node *nodeP;
Actuals actuals;

    token = compP->lexer.token;
    if( isControl(token.code) )
    {
        reportError(compP, token.pos, "'%s' as an operand needs parentheses around it", token.nameP);
        return( parseExpression(compP) );
    }
    switch( token.code )
    {
    case LEX_NUMBER:
        lexAdvance(compP);
        nodeP = makeConstant(compP, token.pos, token.value);
        nodeP->isNegative = token.isNegative;
        break;
    case LEX_STRING:
        lexAdvance(compP);
        nodeP = stringValue(compP, &token);
        break;
    case LEX_NAME:
        nodeP = parseNamed(compP);
        break;
    case '(':
    case KW_BEGIN:
        nodeP = parseBlock(compP, NULL);
        break;
    case KW_PLIT:
    case KW_UPLIT:
        nodeP = parsePlit(compP);
        break;
    case PC_REF:
        lexAdvance(compP);
        expectToken(compP, '(');
        nodeP = makeUnary(compP, token.pos, NODE_REF, parseValue(compP));
        expectToken(compP, ')');
        break;
    default:
        syntaxError(compP, "an expression");
        return( makeConstant(compP, token.pos, 0) );
    }
    while( !compP->isRecovering )
    {
        if( compP->lexer.token.code == '(' )
        {
            nodeP = asValue(compP, nodeP);
            parseActuals(compP, &actuals);
            nodeP = makeLinkedCall(compP, token.pos, nodeP, linkageOf(compP, nodeP), &actuals, false);
        }
        else if( compP->lexer.token.code == '<' )
        {
            nodeP = parseField(compP, nodeP);
        }
        else if( compP->lexer.token.code == '[' )
        {
            nodeP = parseReference(compP, NULL, nodeP);
        }
        else
        {
            break;
        }
    }
    return( nodeP );
}

// Reports a prefix operator that is directly after an operator that binds tighter.
static void
checkPrefix(Compiler *compP, Priority lowest, Priority priority)
{
    if( lowest > priority )
    {
        reportError(compP, compP->lexer.token.pos, "%s after an operator that binds tighter needs parentheses",
            lexTokenText(compP));
    }
}

// Parses an operand with the prefix operators before it.
static Node *
parsePrefix(Compiler *compP, Priority lowest)
{
SourcePos pos;

    pos = compP->lexer.token.pos;
    switch( compP->lexer.token.code )
    {
    case '.':
        lexAdvance(compP);
        return( makeFetch(compP, pos, parsePrefix(compP, PRIORITY_FETCH)) );
    case '+':
        checkPrefix(compP, lowest, PRIORITY_SIGN);
        lexAdvance(compP);
        return( asValue(compP, parsePrefix(compP, PRIORITY_SIGN)) );
    case '-':
        checkPrefix(compP, lowest, PRIORITY_SIGN);
        lexAdvance(compP);
        return( makeUnary(compP, pos, NODE_NEGATE, asValue(compP, parsePrefix(compP, PRIORITY_SIGN))) );
    case KW_NOT:
        checkPrefix(compP, lowest, PRIORITY_NOT);
        lexAdvance(compP);
        return( makeUnary(compP, pos, NODE_NOT, asValue(compP, parseOperators(compP, PRIORITY_NOT))) );
    default:
        return( parsePrimary(compP) );
    }
}

// Returns the binary operator that a lexeme is, or NULL for any other lexeme.
static const BinaryOperator *
findBinary(int code)
{
size_t i;

    for( i = 0; i < (sizeof(gBinaries) / sizeof(gBinaries[0])); i++ )
    {
        if( gBinaries[i].code == code )
        {
            return( &gBinaries[i] );
        }
    }
    return( NULL );
}

// Returns true if a lexeme is an operator, before an operand or between two.
bool
isOperator(int code)
{
    return( (code == '.') || (code == KW_NOT) || findBinary(code) );
}

// Parses the operators of at least the lowest priority after a left operand.
static Node *
parseTail(Compiler *compP, Node *leftP, Priority lowest)
{
const BinaryOperator *binaryP;
Node *rightP;
SourcePos pos;

    while( (binaryP = findBinary(compP->lexer.token.code)) && (binaryP->priority >= lowest) && !compP->isRecovering )
    {
        pos = compP->lexer.token.pos;
        lexAdvance(compP);
        if( binaryP->priority == PRIORITY_ASSIGN )
        {
            // Assignments associate to the right.
            rightP = asValue(compP, parseOperators(compP, PRIORITY_ASSIGN));
            leftP = makeAssign(compP, pos, leftP, rightP);
        }
        else
        {
            leftP = asValue(compP, leftP);
            rightP = asValue(compP, parseOperators(compP, binaryP->priority + 1));
            // In the body of a structure, adding 0 leaves an address as it is.
            leftP = (compP->expansionP && (binaryP->op == OP_ADD))?makeIndex(compP, pos, leftP, rightP):
                makeBinary(compP, pos, binaryP->op, leftP, rightP);
        }
    }
    return( leftP );
}

// Parses an expression of operators of at least the lowest priority.
static Node *
parseOperators(Compiler *compP, Priority lowest)
{
    return( parseTail(compP, parsePrefix(compP, lowest), lowest) );
}

// Parses IF.
// An IF with a constant test becomes the part that is done, if that is known at link time.
static Node *
parseIf(Compiler *compP)
{
Node *nodeP;
Node *partP;

    nodeP = newNode(compP, NODE_IF, compP->lexer.token.pos);
    lexAdvance(compP);
    nodeP->testP = parseTest(compP);
    expectToken(compP, KW_THEN);
    nodeP->leftP = parseValue(compP);
    if( acceptToken(compP, KW_ELSE) )
    {
        nodeP->rightP = parseValue(compP);
    }
    partP = NULL;
    if( isConstant(nodeP->testP) )
    {
        partP = (nodeP->testP->value & 1)?nodeP->leftP:nodeP->rightP;
    }
    return( (partP && isLinkTime(partP))?partP:nodeP );
}

// Parses the labels in brackets of an action, for a CASE or for a SELECT.
static void
parseLabels(Compiler *compP, Arm *armP, bool isCase)
{
Range *rangeP;
Range **lastPP;

    lastPP = &armP->rangesP;
    expectToken(compP, '[');
    do
    {
        if( isCase && acceptToken(compP, KW_INRANGE) )
        {
            armP->isInrange = true;
        }
        else if( isCase && acceptToken(compP, KW_OUTRANGE) )
        {
            armP->isOutrange = true;
        }
        else if( !isCase && acceptToken(compP, KW_OTHERWISE) )
        {
            armP->isOtherwise = true;
        }
        else if( !isCase && acceptToken(compP, KW_ALWAYS) )
        {
            armP->isAlways = true;
        }
        else
        {
            rangeP = arenaAlloc(&compP->arena, sizeof(Range));
            rangeP->lowP = parseValue(compP);
            if( acceptToken(compP, KW_TO) )
            {
                rangeP->highP = parseValue(compP);
            }
            *lastPP = rangeP;
            lastPP = &rangeP->nextP;
        }
    } while( acceptToken(compP, ',') );
    expectToken(compP, ']');
}

// Parses one action of a CASE or SELECT.
// The manual requires an expression, but DEC's compilers and many programs allow an empty
// action.
static Node *
parseAction(Compiler *compP)
{
Node *nodeP;

    if( compP->lexer.token.code != ';' )
    {
        return( parseValue(compP) );
    }
    nodeP = newNode(compP, NODE_BLOCK, compP->lexer.token.pos);
    markNode(nodeP);
    return( nodeP );
}

// Parses the actions between SET and TES.
static Arm *
parseArms(Compiler *compP, bool isCase)
{
Arm *firstP;
Arm **lastPP;
Arm *armP;
int outerParens;

    firstP = NULL;
    lastPP = &firstP;
    expectToken(compP, KW_OF);
    expectToken(compP, KW_SET);
    outerParens = compP->parens;
    compP->parens = compP->lexer.parens;
    while( compP->lexer.token.code == '[' )
    {
        armP = arenaAlloc(&compP->arena, sizeof(Arm));
        armP->pos = compP->lexer.token.pos;
        parseLabels(compP, armP, isCase);
        expectToken(compP, ':');
        armP->actionP = parseAction(compP);
        *lastPP = armP;
        lastPP = &armP->nextP;
        if( (compP->lexer.token.code != ';') && (compP->lexer.token.code != KW_TES) )
        {
            syntaxError(compP, "';' or 'TES'");
            recover(compP);
        }
        acceptToken(compP, ';');
    }
    compP->parens = outerParens;
    expectToken(compP, KW_TES);
    return( firstP );
}

// Marks the values of one label of a CASE as having an action.
// coveredP has a byte for each value of the CASE.
static void
coverRange(Compiler *compP, const Node *caseP, const Range *rangeP, char *coveredP)
{
int low;
int high;

    if( !isConstant(rangeP->lowP) || (rangeP->highP && !isConstant(rangeP->highP)) )
    {
        reportError(compP, rangeP->lowP->pos, "the label of a CASE must be a compile-time constant");
        return;
    }
    low = signedValue(rangeP->lowP->value);
    high = rangeP->highP?signedValue(rangeP->highP->value):low;
    if( (low < caseP->low) || (high > caseP->high) )
    {
        reportError(compP, rangeP->lowP->pos, "the label %d is not in the range of the CASE, %d TO %d",
            (low < caseP->low)?low:high, caseP->low, caseP->high);
        return;
    }
    for( ; low <= high; low++ )
    {
        if( coveredP[low - caseP->low]++ == 1 )
        {
            reportError(compP, rangeP->lowP->pos, "the value %d has two actions in this CASE", low);
        }
    }
}

// Checks that each value of a CASE has one action.
static void
checkCase(Compiler *compP, const Node *caseP)
{
const Arm *armP;
const Range *rangeP;
char *coveredP;
bool hasInrange;
bool hasOutrange;
int i;

    if( caseP->low > caseP->high )
    {
        reportError(compP, caseP->pos, "the range of the CASE, %d TO %d, is empty", caseP->low, caseP->high);
        return;
    }
    coveredP = arenaAlloc(&compP->arena, (size_t)((caseP->high - caseP->low) + 1));
    hasInrange = false;
    hasOutrange = false;
    for( armP = caseP->armsP; armP; armP = armP->nextP )
    {
        if( (hasInrange && (armP->rangesP || armP->isInrange)) || (hasOutrange && armP->isOutrange) )
        {
            reportError(compP, armP->pos, "only one OUTRANGE can be after an INRANGE");
        }
        for( rangeP = armP->rangesP; rangeP; rangeP = rangeP->nextP )
        {
            coverRange(compP, caseP, rangeP, coveredP);
        }
        hasInrange = hasInrange || armP->isInrange;
        hasOutrange = hasOutrange || armP->isOutrange;
    }
    for( i = 0; !hasInrange && (i <= (caseP->high - caseP->low)); i++ )
    {
        if( !coveredP[i] )
        {
            reportError(compP, caseP->pos, "the value %d has no action in this CASE", caseP->low + i);
            return;
        }
    }
}

// Returns the action of a CASE whose index is constant.
static Node *
chooseAction(const Node *caseP)
{
Arm *armP;
const Range *rangeP;
int index;
bool isInside;

    index = signedValue(caseP->testP->value);
    isInside = (index >= caseP->low) && (index <= caseP->high);
    for( armP = caseP->armsP; armP; armP = armP->nextP )
    {
        for( rangeP = armP->rangesP; rangeP; rangeP = rangeP->nextP )
        {
            if( (index == signedValue(rangeP->lowP->value)) || (rangeP->highP
                && (index > signedValue(rangeP->lowP->value)) && (index <= signedValue(rangeP->highP->value))) )
            {
                return( armP->actionP );
            }
        }
        if( isInside?armP->isInrange:armP->isOutrange )
        {
            return( armP->actionP );
        }
    }
    return( NULL );
}

// Parses CASE.
// A CASE with a constant index becomes the selected action, if that is known at link time.
static Node *
parseCase(Compiler *compP)
{
Node *nodeP;
Node *actionP;
bool isGood;
int errors;

    nodeP = newNode(compP, NODE_CASE, compP->lexer.token.pos);
    lexAdvance(compP);
    nodeP->testP = parseValue(compP);
    expectToken(compP, KW_FROM);
    isGood = parseNumber(compP, &nodeP->low);
    expectToken(compP, KW_TO);
    isGood = parseNumber(compP, &nodeP->high) && isGood;
    nodeP->armsP = parseArms(compP, true);
    if( !isGood || compP->isRecovering )
    {
        return( nodeP );
    }
    errors = compP->diag.errors;
    checkCase(compP, nodeP);
    actionP = (isConstant(nodeP->testP) && (errors == compP->diag.errors))?chooseAction(nodeP):NULL;
    return( (actionP && isLinkTime(actionP))?actionP:nodeP );
}

// Parses the forms of SELECT.
static Node *
parseSelect(Compiler *compP)
{
Node *nodeP;
const Arm *armP;
int code;

    code = compP->lexer.token.code;
    nodeP = newNode(compP, NODE_SELECT, compP->lexer.token.pos);
    nodeP->isOne = (code == KW_SELECTONE) || (code == KW_SELECTONEA) || (code == KW_SELECTONEU);
    nodeP->isUnsigned = (code == KW_SELECTU) || (code == KW_SELECTONEU);
    lexAdvance(compP);
    nodeP->testP = parseValue(compP);
    nodeP->armsP = parseArms(compP, false);
    for( armP = nodeP->armsP; armP; armP = armP->nextP )
    {
        if( nodeP->isOne && armP->isAlways )
        {
            reportError(compP, armP->pos, "ALWAYS cannot be in a SELECTONE");
        }
    }
    return( nodeP );
}

// Returns a new loop, inside those that are open.
static Loop *
openLoop(Compiler *compP)
{
Loop *loopP;

    loopP = arenaAlloc(&compP->arena, sizeof(Loop));
    loopP->outerP = compP->loopP;
    compP->loopP = loopP;
    return( loopP );
}

// Returns the node of a loop that has been parsed.
static Node *
closeLoop(Compiler *compP, SourcePos pos, Loop *loopP)
{
Node *nodeP;

    compP->loopP = loopP->outerP;
    nodeP = newNode(compP, NODE_LOOP, pos);
    nodeP->loopP = loopP;
    return( nodeP );
}

// Parses INCR and DECR.
static Node *
parseIndexed(Compiler *compP)
{
Loop *loopP;
Node *fromP;
Node *toP;
Node *byP;
Node *nodeP;
Symbol *symbolP;
const char *nameP;
SourcePos pos;
SourcePos namePos;
int code;
bool isDown;
bool isUnsigned;

    pos = compP->lexer.token.pos;
    code = compP->lexer.token.code;
    isDown = (code == KW_DECR) || (code == KW_DECRA) || (code == KW_DECRU);
    isUnsigned = (code == KW_INCRU) || (code == KW_DECRU);
    lexAdvance(compP);
    nameP = expectName(compP, &namePos);
    // The bounds are outside the loop and the scope of its index.
    fromP = makeConstant(compP, pos,
        !isDown?0:(isUnsigned?WORD_MASK:((code == KW_DECRA)?MAX_ADDRESS:MAX_SIGNED)));
    toP = isDown?makeConstant(compP, pos, 0):NULL;
    byP = makeConstant(compP, pos, 1);
    if( acceptToken(compP, KW_FROM) )
    {
        fromP = parseValue(compP);
    }
    if( acceptToken(compP, KW_TO) )
    {
        toP = parseValue(compP);
    }
    if( acceptToken(compP, KW_BY) )
    {
        byP = parseValue(compP);
    }
    if( !compP->routineP && !compP->isRecovering )
    {
        reportError(compP, pos, "a loop must be in a routine");
        compP->isRecovering = true;
    }
    if( !nameP || compP->isRecovering )
    {
        return( makeConstant(compP, pos, 0) );
    }
    loopP = openLoop(compP);
    loopP->isDown = isDown;
    loopP->isUnsigned = isUnsigned;
    loopP->fromP = fromP;
    loopP->toP = toP;
    loopP->byP = byP;
    pushScope(compP);
    symbolP = addSymbol(compP, nameP, namePos, SYM_DATA);
    symbolP->objectP = newLocal(compP, compP->routineP, nameP, namePos, STORE_LOCAL, 1);
    loopP->indexP = symbolP->objectP;
    expectToken(compP, KW_DO);
    loopP->bodyP = parseValue(compP);
    popScope(compP);
    nodeP = closeLoop(compP, pos, loopP);
    return( nodeP );
}

// Parses WHILE or UNTIL with its test.
static void
parseLoopTest(Compiler *compP, Loop *loopP)
{
    if( (compP->lexer.token.code != KW_WHILE) && (compP->lexer.token.code != KW_UNTIL) )
    {
        syntaxError(compP, "'WHILE' or 'UNTIL'");
        loopP->testP = makeConstant(compP, compP->lexer.token.pos, 0);
        return;
    }
    loopP->isUntil = (compP->lexer.token.code == KW_UNTIL);
    lexAdvance(compP);
    loopP->testP = parseTest(compP);
}

// Parses a loop with a test, before its body or after it.
static Node *
parseTested(Compiler *compP)
{
Loop *loopP;
SourcePos pos;

    pos = compP->lexer.token.pos;
    loopP = openLoop(compP);
    loopP->testsLast = acceptToken(compP, KW_DO);
    if( loopP->testsLast )
    {
        loopP->bodyP = parseValue(compP);
        parseLoopTest(compP, loopP);
    }
    else
    {
        parseLoopTest(compP, loopP);
        expectToken(compP, KW_DO);
        loopP->bodyP = parseValue(compP);
    }
    return( closeLoop(compP, pos, loopP) );
}

// Parses LEAVE.
static Node *
parseLeave(Compiler *compP)
{
Node *nodeP;
Symbol *symbolP;
const char *nameP;
SourcePos pos;

    nodeP = newNode(compP, NODE_LEAVE, compP->lexer.token.pos);
    lexAdvance(compP);
    symbolP = findTokenSymbol(compP, &compP->lexer.token);
    if( !(nameP = expectName(compP, &pos)) )
    {
        return( makeConstant(compP, nodeP->pos, 0) );
    }
    if( acceptToken(compP, KW_WITH) )
    {
        nodeP->leftP = parseValue(compP);
    }
    if( !symbolP || (symbolP->kind != SYM_LABEL) || !symbolP->labelP->isOpen
        || (symbolP->labelP->routineP != compP->routineP) )
    {
        reportError(compP, pos, "'%s' is not the label of a block that this is in", nameP);
        return( makeConstant(compP, nodeP->pos, 0) );
    }
    nodeP->labelP = symbolP->labelP;
    return( nodeP );
}

// Parses EXITLOOP and RETURN, which can have a value.
static Node *
parseExit(Compiler *compP)
{
Node *nodeP;
bool isLoop;

    isLoop = (compP->lexer.token.code == KW_EXITLOOP);
    nodeP = newNode(compP, isLoop?NODE_EXITLOOP:NODE_RETURN, compP->lexer.token.pos);
    nodeP->loopP = compP->loopP;
    lexAdvance(compP);
    if( startsExpression(compP->lexer.token.code) )
    {
        nodeP->leftP = parseValue(compP);
    }
    if( isLoop && !nodeP->loopP )
    {
        reportError(compP, nodeP->pos, "EXITLOOP is not in a loop");
    }
    if( !isLoop && !compP->routineP )
    {
        reportError(compP, nodeP->pos, "RETURN is not in a routine");
        compP->isRecovering = true;
    }
    return( nodeP );
}

// Parses CODECOMMENT, and returns a block with the comments and what follows them.
static Node *
parseCodeComment(Compiler *compP)
{
NodeList items;
Node *blockP;
Node *commentP;

    blockP = newNode(compP, NODE_BLOCK, compP->lexer.token.pos);
    startList(&items);
    lexAdvance(compP);
    do
    {
        commentP = newNode(compP, NODE_COMMENT, compP->lexer.token.pos);
        commentP->textP = compP->lexer.token.textP;
        markNode(commentP);
        if( expectToken(compP, LEX_STRING) )
        {
            appendNode(&items, commentP);
        }
    } while( acceptToken(compP, ',') );
    expectToken(compP, ':');
    appendNode(&items, parseValue(compP));
    blockP->listP = items.firstP;
    blockP->hasValue = true;
    return( blockP );
}

// Parses any expression.
// The result can be a field reference, which only a fetch or an assignment uses as a field.
Node *
parseExpression(Compiler *compP)
{
Node *nodeP;

    switch( compP->lexer.token.code )
    {
    case KW_IF:
        nodeP = parseIf(compP);
        break;
    case KW_CASE:
        nodeP = parseCase(compP);
        break;
    case KW_SELECT:
    case KW_SELECTA:
    case KW_SELECTU:
    case KW_SELECTONE:
    case KW_SELECTONEA:
    case KW_SELECTONEU:
        nodeP = parseSelect(compP);
        break;
    case KW_INCR:
    case KW_INCRA:
    case KW_INCRU:
    case KW_DECR:
    case KW_DECRA:
    case KW_DECRU:
        nodeP = parseIndexed(compP);
        break;
    case KW_WHILE:
    case KW_UNTIL:
    case KW_DO:
        nodeP = parseTested(compP);
        break;
    case KW_LEAVE:
        nodeP = parseLeave(compP);
        break;
    case KW_EXITLOOP:
    case KW_RETURN:
        nodeP = parseExit(compP);
        break;
    case KW_CODECOMMENT:
        nodeP = parseCodeComment(compP);
        break;
    default:
        return( parseOperators(compP, PRIORITY_ASSIGN) );
    }
    markNode(nodeP);
    return( nodeP );
}

// Parses the declarations and actions of a block up to its closing word.
// Returns the number of declarations, or -1 if they and actions are both missing.
static int
parseActions(Compiler *compP, Node *blockP, NodeList *itemsP, int closer)
{
int declarations;
bool hasActions;

    declarations = 0;
    hasActions = false;
    while( !isCloser(compP->lexer.token.code) )
    {
        if( acceptToken(compP, ';') )
        {
            continue;
        }
        if( isDeclaration(compP->lexer.token.code) )
        {
            if( hasActions )
            {
                reportError(compP, compP->lexer.token.pos, "a declaration must be before the actions of its block");
            }
            declarations++;
            parseDeclaration(compP, itemsP);
            continue;
        }
        hasActions = true;
        appendNode(itemsP, parseValue(compP));
        blockP->hasValue = true;
        if( compP->isRecovering || ((compP->lexer.token.code != ';') && (compP->lexer.token.code != closer)) )
        {
            syntaxError(compP, arenaPrint(&compP->arena, "';' or %s", lexCodeText(compP, closer)));
            recover(compP);
        }
        if( acceptToken(compP, ';') )
        {
            blockP->hasValue = false;
        }
    }
    return( (hasActions || declarations)?declarations:-1 );
}

// Parses a block between parentheses or BEGIN and END.
// Returns what is in it if that is a single expression.
static Node *
parseBlock(Compiler *compP, Label *labelP)
{
Node *blockP;
NodeList items;
int closer;
int outerParens;
int declarations;

    blockP = newNode(compP, NODE_BLOCK, compP->lexer.token.pos);
    blockP->labelP = labelP;
    closer = (compP->lexer.token.code == KW_BEGIN)?KW_END:')';
    outerParens = compP->parens;
    compP->parens = compP->lexer.parens;
    lexAdvance(compP);
    startList(&items);
    pushScope(compP);
    if( labelP )
    {
        labelP->isOpen = true;
    }
    declarations = parseActions(compP, blockP, &items, closer);
    if( labelP )
    {
        labelP->isOpen = false;
    }
    closeScope(compP);
    compP->parens = outerParens;
    if( compP->lexer.token.code != closer )
    {
        syntaxError(compP, arenaPrint(&compP->arena, "%s for the block that began on %s", lexCodeText(compP, closer),
            lineText(compP, compP->lexer.token.pos, blockP->pos)));
    }
    else
    {
        lexAdvance(compP);
    }
    if( (declarations < 0) && !compP->isRecovering )
    {
        reportError(compP, blockP->pos, "the block is empty");
    }
    blockP->listP = items.firstP;
    if( !labelP && (declarations == 0) && blockP->hasValue && items.firstP && !items.firstP->nextP )
    {
        return( items.firstP );
    }
    markNode(blockP);
    return( blockP );
}

// Finds the routine that a module's MAIN switch names.
static void
findMain(Compiler *compP, Module *moduleP)
{
Symbol *symbolP;

    if( !moduleP->mainNameP || compP->diag.errors )
    {
        return;
    }
    symbolP = findInScope(compP, moduleP->mainNameP);
    if( !symbolP || (symbolP->kind != SYM_ROUTINE) || !symbolP->objectP->isDefined )
    {
        reportError(compP, moduleP->mainPos, "MAIN names '%s', which is not a routine of this module",
            moduleP->mainNameP);
        return;
    }
    if( symbolP->objectP->linkageP && (symbolP->objectP->linkageP->type != LINKAGE_PLAIN) )
    {
        reportError(compP, moduleP->mainPos, "MAIN names '%s', whose linkage '%s' cannot begin a program",
            moduleP->mainNameP, symbolP->objectP->linkageP->nameP);
        return;
    }
    moduleP->mainP = symbolP->objectP;
}

// Parses the declarations of a module between its BEGIN and END.
// The ELUDOM after the END is left current, since a name after it is no longer in the module.
static void
parseBody(Compiler *compP)
{
NodeList items;
int closer;

    closer = (compP->lexer.token.code == '(')?')':KW_END;
    if( !acceptToken(compP, '(') )
    {
        expectToken(compP, KW_BEGIN);
    }
    compP->parens = compP->lexer.parens;
    startList(&items);
    while( !isCloser(compP->lexer.token.code) )
    {
        if( acceptToken(compP, ';') )
        {
            continue;
        }
        if( isDeclaration(compP->lexer.token.code) )
        {
            parseDeclaration(compP, &items);
            continue;
        }
        // These are mostly the actions of a routine whose BEGIN is wrong, so one message is enough.
        syntaxError(compP, "a declaration");
        do
        {
            recover(compP);
        } while( acceptToken(compP, ';') && !isDeclaration(compP->lexer.token.code) );
    }
    expectToken(compP, closer);
    if( compP->lexer.token.code != KW_ELUDOM )
    {
        syntaxError(compP, lexCodeText(compP, KW_ELUDOM));
    }
}

// Returns a module with nothing in it.
static Module *
newModule(Compiler *compP)
{
Module *moduleP;

    moduleP = arenaAlloc(&compP->arena, sizeof(Module));
    moduleP->pos = compP->lexer.token.pos;
    moduleP->lastDataPP = &moduleP->dataP;
    moduleP->lastExternalPP = &moduleP->externalsP;
    moduleP->lastRoutinePP = &moduleP->routinesP;
    moduleP->lastGlobalPP = &moduleP->globalsP;
    return( moduleP );
}

// Parses one module.
static void
parseModule(Compiler *compP)
{
Module *moduleP;
const char *nameP;

    moduleP = newModule(compP);
    compP->moduleP = moduleP;
    pushScope(compP);
    expectToken(compP, KW_MODULE);
    nameP = expectName(compP, &moduleP->pos);
    moduleP->nameP = nameP?nameP:"?";
    *compP->lastModulePP = moduleP;
    compP->lastModulePP = &moduleP->nextP;
    if( acceptToken(compP, '(') )
    {
        parseSwitches(compP);
        expectToken(compP, ')');
    }
    expectToken(compP, '=');
    if( compP->isRecovering )
    {
        popScope(compP);
        return;
    }
    parseBody(compP);
    findMain(compP, moduleP);
    closeScope(compP);
    acceptToken(compP, KW_ELUDOM);
}

// Parses all the modules of a file.
void
parseModules(Compiler *compP, SourceFile *fileP)
{
    compP->lexer.streamP = NULL;
    lexPush(compP, fileP);
    // An expression in a lexical function before the first module belongs to no module.
    compP->moduleP = newModule(compP);
    lexAdvance(compP);
    if( compP->lexer.token.code == LEX_END )
    {
        reportError(compP, compP->lexer.token.pos, "the file has no module");
    }
    while( compP->lexer.token.code != LEX_END )
    {
        parseModule(compP);
        // After an error only the word MODULE begins another module.
        while( compP->isRecovering && (compP->lexer.token.code != LEX_END) && (compP->lexer.token.code != KW_MODULE) )
        {
            if( (compP->lexer.token.code == KW_MACRO) || (compP->lexer.token.code == KW_KEYWORDMACRO) )
            {
                skipMacros(compP);
            }
            else
            {
                lexAdvance(compP);
            }
        }
        compP->isRecovering = false;
    }
}
