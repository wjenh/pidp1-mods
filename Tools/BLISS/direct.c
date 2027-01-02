// direct.c - what is written as machine instructions.
// These are the machine functions under the switch DIRECT, and the text in MACHOP and
// MACHSKIP.
//
// All of them become am1 text in parts, with the name of a segment after each part.
// AC and IO hold nothing when the text starts, and the code after it uses nothing that is
// left in them.
// Each operand is therefore a constant or a word that an instruction can name.

#include <ctype.h>
#include <string.h>

#include "bliss.h"
#include "constant.h"
#include "declare.h"
#include "direct.h"
#include "parse.h"
#include "symbols.h"

#define MAX_LAW 07777

// The text of some instructions while it is made.
typedef struct Am1Text
{
    Compiler *compP;
    Am1Part *firstP;
    Am1Part **lastPP;
} Am1Text;

// What the instructions in a MACHOP's strings are found to do.
typedef struct Am1Scan
{
    Am1Text text;
    MachineCode code;
    const char *overflowP;          // the last instruction that can set overflow with no szo after it, or NULL
    SourcePos overflowPos;
    const char *skipP;              // the last instruction if it can skip, or NULL
    SourcePos skipPos;
    int count;                      // of instructions
} Am1Scan;

// Returns true if an instruction can have a value as its operand.
// The value must be a constant or the contents of a local word.
bool
isAm1Operand(const Node *nodeP)
{
    return( isConstant(nodeP) || ((nodeP->kind == NODE_FETCH) && !nodeP->positionP && !nodeP->isChar
        && (nodeP->leftP->kind == NODE_NAME) && isLocalStorage(nodeP->leftP->objectP)) );
}

// Returns the bank that a program section gives an object, or ANY_BANK.
static int
bankOf(const Object *objectP)
{
    objectP = objectP->definedP?objectP->definedP:objectP;
    return( objectP->psectP?objectP->psectP->bank:ANY_BANK );
}

// Returns true if an address is a name that an instruction in the routine can use.
// An instruction reaches only the bank it is in, and c1 puts the segment and the routine
// together unless their program sections name different banks.
bool
isInReach(const Routine *routineP, const Node *addressP)
{
int dataBank;
int codeBank;

    if( (addressP->kind != NODE_NAME) || addressP->objectP->isRoutine )
    {
        return( false );
    }
    if( isLocalStorage(addressP->objectP) )
    {
        return( true );
    }
    dataBank = bankOf(addressP->objectP);
    codeBank = bankOf(routineP->objectP);
    return( (dataBank == codeBank) || (dataBank == ANY_BANK) || (codeBank == ANY_BANK) );
}

// Begins the text of some instructions.
static void
openText(Am1Text *textP, Compiler *compP)
{
    textP->compP = compP;
    textP->firstP = NULL;
    textP->lastPP = &textP->firstP;
}

// Adds a piece of text, and the name after it or NULL.
static void
addPart(Am1Text *textP, const char *pieceP, Node *nameP)
{
Am1Part *partP;

    partP = arenaAlloc(&textP->compP->arena, sizeof(Am1Part));
    partP->textP = pieceP;
    partP->nameP = nameP;
    *textP->lastPP = partP;
    textP->lastPP = &partP->nextP;
}

// Adds an instruction, and the name that is its operand or NULL.
static void
addInstruction(Am1Text *textP, const char *pieceP, Node *nameP)
{
    addPart(textP, textP->firstP?arenaPrint(&textP->compP->arena, "; %s", pieceP):pieceP, nameP);
}

// Adds an instruction that ends with a number.
static void
addNumbered(Am1Text *textP, const char *pieceP, int number)
{
    addInstruction(textP, arenaPrint(&textP->compP->arena, "%s %o", pieceP, (unsigned int)number), NULL);
}

// Adds an instruction whose operand is a segment.
static void
addNamed(Am1Text *textP, const char *pieceP, Object *objectP)
{
    addInstruction(textP, pieceP, makeName(textP->compP, objectP->pos, objectP));
}

// Adds what puts a value in AC.
static void
loadAc(Am1Text *textP, const Node *nodeP)
{
int inverse;

    if( !isConstant(nodeP) )
    {
        addInstruction(textP, "lac ", nodeP->leftP);
        return;
    }
    inverse = ~nodeP->value & WORD_MASK;
    if( nodeP->value == 0 )
    {
        addInstruction(textP, "cla", NULL);
    }
    else if( nodeP->value <= MAX_LAW )
    {
        addNumbered(textP, "law", nodeP->value);
    }
    else if( inverse <= MAX_LAW )
    {
        addNumbered(textP, "law i", inverse);
    }
    else
    {
        addInstruction(textP, arenaPrint(&textP->compP->arena, "lac [%o]", (unsigned int)nodeP->value), NULL);
    }
}

// Adds what puts a value in IO.
static void
loadIo(Am1Text *textP, const Node *nodeP)
{
    if( !isConstant(nodeP) )
    {
        addInstruction(textP, "lio ", nodeP->leftP);
    }
    else if( nodeP->value == 0 )
    {
        addInstruction(textP, "cli", NULL);
    }
    else
    {
        addInstruction(textP, arenaPrint(&textP->compP->arena, "lio [%o]", (unsigned int)nodeP->value), NULL);
    }
}

// Adds an IOT with what it needs in AC and IO, and stores what it leaves there.
// The operands are those for the registers in order, and then the segments for the outputs.
static void
addIot(Am1Text *textP, const Node *nodeP, Object *valueP)
{
const Machine *machineP;
const Node *operandP;
const Node *acP;
const Node *ioP;
bool isSkip;

    machineP = nodeP->machineP;
    isSkip = (machineP->code == MACHINE_IOTSKIP);
    operandP = nodeP->listP;
    acP = NULL;
    if( machineP->inputs & (1u << REGISTER_AC) )
    {
        acP = operandP;
        operandP = operandP->nextP;
    }
    ioP = NULL;
    if( machineP->inputs & (1u << REGISTER_IO) )
    {
        ioP = operandP;
        operandP = operandP->nextP;
    }
    if( isSkip )
    {
        addNumbered(textP, "law", 1);
        addNamed(textP, "dac ", valueP);
    }
    if( ioP )
    {
        loadIo(textP, ioP);
    }
    if( acP )
    {
        loadAc(textP, acP);
    }
    addInstruction(textP, arenaPrint(&textP->compP->arena, "%o", 0720000u | (unsigned int)machineP->number), NULL);
    if( isSkip )
    {
        // The skip passes over the dzm, which records that there was no skip.
        addNamed(textP, "dzm ", valueP);
    }
    if( machineP->outputs & (1u << REGISTER_AC) )
    {
        addNamed(textP, "dac ", operandP->objectP);
        operandP = operandP->nextP;
    }
    if( machineP->outputs & (1u << REGISTER_IO) )
    {
        addNamed(textP, "dio ", operandP->objectP);
    }
    if( !isSkip && valueP )
    {
        addNamed(textP, "dio ", valueP);
    }
}

// Adds the text of a MACHOP, with each name replaced by what it is when the program is linked.
static void
addGivenText(Am1Text *textP, const Routine *routineP, const Node *nodeP)
{
const Am1Part *partP;
Node *nameP;

    for( partP = nodeP->partsP; partP; partP = partP->nextP )
    {
        nameP = partP->nameP?resolveValue(textP->compP, partP->nameP):NULL;
        if( nameP && isConstant(nameP) )
        {
            addPart(textP, arenaPrint(&textP->compP->arena, "%s%o", partP->textP, (unsigned int)nameP->value), NULL);
            continue;
        }
        if( nameP && !isInReach(routineP, nameP) )
        {
            reportError(textP->compP, nodeP->pos, "'%s' is in bank %d and '%s' in bank %d, which its instructions cannot reach",
                nameP->objectP->nameP, bankOf(nameP->objectP), routineP->objectP->nameP, bankOf(routineP->objectP));
        }
        addPart(textP, partP->textP, nameP);
    }
}

// Returns the instructions of a machine function.
// The function's value goes to the segment valueP, or nowhere if that is NULL.
Am1Part *
makeMachineText(Compiler *compP, const Routine *routineP, const Node *nodeP, Object *valueP)
{
Am1Text text;
int number;

    openText(&text, compP);
    number = nodeP->machineP->number;
    switch( nodeP->machineP->code )
    {
    case MACHINE_IOT:
    case MACHINE_IOTSKIP:
        addIot(&text, nodeP, valueP);
        return( text.firstP );
    case MACHINE_TEST_WORD:
        addInstruction(&text, "lat", NULL);
        break;
    case MACHINE_SENSE:
    case MACHINE_FLAG:
        addNumbered(&text, "law", 1);
        // A switch's number is in the next octal digit.
        addNumbered(&text, (nodeP->machineP->code == MACHINE_FLAG)?"szf i":"szs i",
            (nodeP->machineP->code == MACHINE_FLAG)?number:(number * 8));
        addInstruction(&text, "cla", NULL);
        break;
    case MACHINE_SET_FLAG:
        addNumbered(&text, "stf", number);
        break;
    case MACHINE_CLEAR_FLAG:
        addNumbered(&text, "clf", number);
        break;
    case MACHINE_MACHSKIP:
        addNumbered(&text, "law", 1);
        addNamed(&text, "dac ", valueP);
        addPart(&text, "; ", NULL);
        addGivenText(&text, routineP, nodeP);
        addNamed(&text, "dzm ", valueP);
        return( text.firstP );
    case MACHINE_MACHOP:
        addGivenText(&text, routineP, nodeP);
        break;
    default:
        break;
    }
    if( valueP )
    {
        addNamed(&text, "dac ", valueP);
    }
    return( text.firstP );
}

// Returns true if a character can be in a name.
static bool
isNameChar(int c)
{
    return( isalnum(c) || (c == '_') || (c == '$') );
}

// Returns what a name in a MACHOP stands for, a place or a number.
// Returns NULL after reporting an error.
static Node *
findOperand(Compiler *compP, SourcePos pos, const char *nameP)
{
const Symbol *symbolP;
Node *nodeP;

    symbolP = findSymbol(compP, nameP);
    if( !symbolP || (symbolP->kind == SYM_UNDECLARED) )
    {
        reportError(compP, pos, "'%s' is not declared", nameP);
        return( NULL );
    }
    nodeP = NULL;
    switch( symbolP->kind )
    {
    case SYM_ERROR:
        return( NULL );
    case SYM_DATA:
        nodeP = makeName(compP, pos, symbolP->objectP);
        break;
    case SYM_LITERAL:
    case SYM_BIND:
    case SYM_ACTUAL:
        nodeP = copyNode(compP, pos, symbolP->valueP);
        break;
    default:
        break;
    }
    if( !nodeP || (!isConstant(nodeP) && (nodeP->kind != NODE_LINKED)
        && ((nodeP->kind != NODE_NAME) || nodeP->objectP->isRoutine)) )
    {
        reportError(compP, pos, "'%s' is not a segment or a number, which is all that %% can name", nameP);
        return( NULL );
    }
    checkLevel(compP, pos, symbolP, nodeP);
    return( nodeP );
}

// Returns true if a word of an instruction is in a list that NULL ends.
static bool
isWordIn(const char *wordP, size_t length, const char *const *listPP)
{
    for( ; *listPP; listPP++ )
    {
        if( (strlen(*listPP) == length) && !strncmp(wordP, *listPP, length) )
        {
            return( true );
        }
    }
    return( false );
}

// Notes whether an instruction can skip or can set the overflow flag.
static void
noteInstruction(Am1Scan *scanP, SourcePos pos, const char *textP, size_t length)
{
static const char *const overflows[] = { "add", "sub", "jsp", "jda", "xct", NULL };
static const char *const skips[] =
{
    "sza", "spa", "sma", "szo", "spi", "sni", "szs", "szf", "szi", "skp", "sad", "sas", "isp", "div", NULL
};
static const char *const clears[] = { "szo", NULL };
static const char *const plus[] = { "spa", NULL };
static const char *const minus[] = { "sma", NULL };
static const char *const reverses[] = { "i", NULL };
const char *endP;
const char *wordP;
const char *firstP;
size_t size;
size_t firstSize;
int always;

    endP = textP + length;
    firstP = NULL;
    firstSize = 0;
    always = 0;
    while( textP < endP )
    {
        if( isspace((unsigned char)*textP) )
        {
            textP++;
            continue;
        }
        wordP = textP;
        while( (textP < endP) && !isspace((unsigned char)*textP) && (*textP != ',') )
        {
            textP++;
        }
        size = (size_t)(textP - wordP);
        if( (textP < endP) && (*textP == ',') )
        {
            // That was a label.
            textP++;
            continue;
        }
        if( !firstP )
        {
            firstP = wordP;
            firstSize = size;
        }
        if( isWordIn(wordP, size, clears) )
        {
            scanP->overflowP = NULL;
        }
        always |= (isWordIn(wordP, size, plus)?1:0) | (isWordIn(wordP, size, minus)?2:0)
            | (isWordIn(wordP, size, reverses)?4:0);
    }
    if( !firstP )
    {
        return;
    }
    scanP->count++;
    scanP->skipP = NULL;
    // AC is always plus or minus, so the opposite of a skip on both never skips.
    if( isWordIn(firstP, firstSize, skips) && (always != 7) )
    {
        scanP->skipP = arenaText(&scanP->text.compP->arena, firstP, firstSize);
        scanP->skipPos = pos;
    }
    if( isWordIn(firstP, firstSize, overflows) )
    {
        scanP->overflowP = arenaText(&scanP->text.compP->arena, firstP, firstSize);
        scanP->overflowPos = pos;
    }
}

// Returns how much of a string is before its comment and the blanks there.
static size_t
lengthOfCode(const Token *tokenP)
{
size_t length;
size_t i;

    length = tokenP->length;
    for( i = 0; (i + 1) < length; i++ )
    {
        if( (tokenP->textP[i] == '/') && (tokenP->textP[i + 1] == '/') )
        {
            length = i;
        }
    }
    while( length && (tokenP->textP[length - 1] == ' ') )
    {
        length--;
    }
    return( length );
}

// Notes what each instruction in a string does.
static void
noteInstructions(Am1Scan *scanP, const Token *tokenP, size_t length)
{
size_t start;
size_t i;

    for( start = 0, i = 0; i <= length; i++ )
    {
        if( (i == length) || (tokenP->textP[i] == ';') )
        {
            noteInstruction(scanP, tokenP->pos, tokenP->textP + start, i - start);
            start = i + 1;
        }
    }
}

// Adds one string of a MACHOP to its text, with the names in the string bound as they are here.
static void
scanString(Am1Scan *scanP, const Token *tokenP)
{
Compiler *compP;
Node *nameP;
char *pieceP;
char *nameTextP;
size_t length;
size_t count;
size_t start;
size_t i;

    compP = scanP->text.compP;
    length = lengthOfCode(tokenP);
    noteInstructions(scanP, tokenP, length);
    // A string after the first begins with a separator.
    pieceP = arenaAlloc(&compP->arena, length + 3);
    count = 0;
    if( scanP->text.firstP )
    {
        pieceP[count++] = ';';
        pieceP[count++] = ' ';
    }
    for( i = 0; i < length; )
    {
        if( !isprint((unsigned char)tokenP->textP[i]) )
        {
            reportError(compP, tokenP->pos, "a character in this string is not one that am1 takes");
            return;
        }
        if( tokenP->textP[i] != '%' )
        {
            pieceP[count++] = tokenP->textP[i++];
            continue;
        }
        i++;
        if( (i < length) && (tokenP->textP[i] == '%') )
        {
            pieceP[count++] = tokenP->textP[i++];
            continue;
        }
        for( start = i; (i < length) && isNameChar((unsigned char)tokenP->textP[i]); i++ )
        {
        }
        if( i == start )
        {
            reportError(compP, tokenP->pos, "%% needs a name after it here, and %%%% is a percent sign");
            return;
        }
        nameTextP = arenaText(&compP->arena, tokenP->textP + start, i - start);
        for( start = 0; nameTextP[start]; start++ )
        {
            nameTextP[start] = (char)toupper((unsigned char)nameTextP[start]);
        }
        if( (nameP = findOperand(compP, tokenP->pos, lexIntern(compP, nameTextP))) )
        {
            addPart(&scanP->text, arenaText(&compP->arena, pieceP, count), nameP);
            count = 0;
        }
    }
    addPart(&scanP->text, arenaText(&compP->arena, pieceP, count), NULL);
}

// Warns about instructions whose end is not as c1 needs it.
static void
checkEnd(const Am1Scan *scanP)
{
    if( scanP->overflowP )
    {
        reportWarning(scanP->text.compP, scanP->overflowPos,
            "'%s' can set the overflow flag, which c1 needs clear, and no szo is after it", scanP->overflowP);
    }
    if( scanP->skipP && (scanP->code == MACHINE_MACHOP) )
    {
        reportWarning(scanP->text.compP, scanP->skipPos, "'%s' is the last instruction, and can skip one that c1 writes",
            scanP->skipP);
    }
}

// Parses a MACHOP or MACHSKIP after its name.
Node *
parseAm1Function(Compiler *compP, const Symbol *symbolP, MachineCode code, SourcePos pos)
{
Am1Scan scan = { 0 };
Machine *machineP;
Node *nodeP;
Token token;

    openText(&scan.text, compP);
    scan.code = code;
    expectToken(compP, '(');
    do
    {
        token = compP->lexer.token;
        if( (token.code != LEX_STRING) || (token.stringKind > STRING_ASCII) )
        {
            reportError(compP, token.pos, "each operand of '%s' must be a string, which is am1 text", symbolP->nameP);
            compP->isRecovering = true;
            return( makeConstant(compP, pos, 0) );
        }
        scanString(&scan, &token);
        lexAdvance(compP);
    } while( acceptToken(compP, ',') );
    if( !expectToken(compP, ')') )
    {
        return( makeConstant(compP, pos, 0) );
    }
    if( !compP->routineP )
    {
        reportError(compP, pos, "'%s' must be in a routine", symbolP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    if( !scan.count )
    {
        reportError(compP, pos, "'%s' has no instruction", symbolP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    checkEnd(&scan);
    if( compP->isInterpreted )
    {
        reportWarning(compP, pos, "c1 -interp has no machine instructions, so it stops when it gets here");
    }
    machineP = arenaAlloc(&compP->arena, sizeof(Machine));
    machineP->code = code;
    nodeP = newNode(compP, NODE_INSTRUCTIONS, pos);
    nodeP->machineP = machineP;
    nodeP->partsP = scan.text.firstP;
    markNode(nodeP);
    return( nodeP );
}
