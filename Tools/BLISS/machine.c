// machine.c - linkages, and the functions that BUILTIN declares.
// Each routine in an am1 file, each IOT and the like becomes a C function, and its call is
// then an ordinary call.
// Under the switch DIRECT most of them are instructions in place instead.
// The module has a list of those functions, and cwrite.c writes them.
//
// The block that an F10 linkage passes has the number of actuals, and then the actuals.
// A formal of such a routine is bound to its place in the block.

#include <string.h>

#include "bliss.h"
#include "constant.h"
#include "declare.h"
#include "direct.h"
#include "machine.h"
#include "parse.h"
#include "sequence.h"
#include "symbols.h"

#define NO_NUMBER (-1)
#define MAX_IOT 017777              // with the bit that makes the machine wait
#define MAX_CHANNEL 15
#define USUAL_LEVEL 4               // of a point on the Type 30
#define MAX_LEVEL 7
#define MAX_FLAG 6                  // the last program flag or sense switch
#define ALL_FLAGS 7

// What calls of BUILTIN functions need, apart from an IOT's.
typedef struct Builtin
{
    const char *nameP;
    MachineCode code;
    int least;                      // operands
    int most;
    int limit;                      // the largest value of a first operand that must be constant, or 0
    bool isNoValue;
    const char *prefixP;            // what the C function's name begins with
} Builtin;

static const Builtin gBuiltins[] =
{
    { "IOT", MACHINE_IOT, 1, 3, MAX_IOT, false, "Iot" },
    { "IOTSKIP", MACHINE_IOTSKIP, 1, 3, MAX_IOT, false, "IotSkip" },
    { "ROT", MACHINE_ROTATE, 2, 2, 0, false, "Rotate" },
    { "LSH", MACHINE_SHIFT, 2, 2, 0, false, NULL },
    { "TESTWORD", MACHINE_TEST_WORD, 0, 0, 0, false, "TestWord" },
    { "SENSE", MACHINE_SENSE, 1, 1, 0, false, "Sense" },
    { "FLAG", MACHINE_FLAG, 1, 1, 0, false, "Flag" },
    { "SETFLAG", MACHINE_SET_FLAG, 1, 1, 0, true, "SetFlag" },
    { "CLEARFLAG", MACHINE_CLEAR_FLAG, 1, 1, 0, true, "ClearFlag" },
    { "SBS_ON", MACHINE_SBS_ON, 0, 0, 0, true, "SbsOn" },
    { "SBS_OFF", MACHINE_SBS_OFF, 0, 0, 0, true, "SbsOff" },
    { "SBS_CLEAR", MACHINE_SBS_CLEAR, 0, 0, 0, true, "SbsClear" },
    { "SBS_REQUEST", MACHINE_SBS_REQUEST, 0, 1, MAX_CHANNEL, true, "SbsRequest" },
    { "SBS_ENABLE", MACHINE_SBS_ENABLE, 1, 1, MAX_CHANNEL, true, "SbsEnable" },
    { "SBS_DISABLE", MACHINE_SBS_DISABLE, 1, 1, MAX_CHANNEL, true, "SbsDisable" },
    { "DPY", MACHINE_DPY, 2, 3, 0, false, "Dpy" },
    { "DPYI", MACHINE_DPYI, 2, 3, 0, true, "Dpyi" },
    { "ACTUALCOUNT", MACHINE_ACTUAL_COUNT, 0, 0, 0, false, NULL },
    { "ACTUALPARAMETER", MACHINE_ACTUAL, 1, 1, 0, false, NULL },
    { "ARGPTR", MACHINE_BLOCK, 0, 0, 0, false, NULL },
    { "MACHOP", MACHINE_MACHOP, 1, 0, 0, false, NULL },
    { "MACHSKIP", MACHINE_MACHSKIP, 1, 0, 0, false, NULL }
};

// The first is the default.
static const Linkage gLinkages[] =
{
    { "BLISS18", LINKAGE_PLAIN, { 0 }, 0, { 0 }, 0, NO_NUMBER },
    { "BLISS", LINKAGE_PLAIN, { 0 }, 0, { 0 }, 0, NO_NUMBER },
    { "BLISS36C", LINKAGE_PLAIN, { 0 }, 0, { 0 }, 0, NO_NUMBER },
    { "FORTRAN_SUB", LINKAGE_BLOCK, { 0 }, 0, { 0 }, 0, NO_NUMBER },
    { "FORTRAN_FUNC", LINKAGE_BLOCK, { 0 }, 0, { 0 }, 0, NO_NUMBER }
};

// A call of a C function that holds machine instructions, or the same instructions in place.
typedef struct MachineCall
{
    Sequence sequence;
    Machine machine;
    const char *prefixP;
    NodeList actuals;
    int valueRegister;              // what the function returns, or NO_NUMBER if that is no register
    Node *outputsPP[REGISTER_COUNT]; // where each register's contents go, or NULL
    bool isNoValue;
    bool isInPlace;                 // the instructions are in place, with no function
} MachineCall;

// Declares the linkages that every program has, in the outermost scope.
void
declareLinkages(Compiler *compP)
{
SourcePos pos = { 0 };
size_t i;

    for( i = 0; i < (sizeof(gLinkages) / sizeof(gLinkages[0])); i++ )
    {
        addSymbol(compP, lexIntern(compP, gLinkages[i].nameP), pos, SYM_LINKAGE)->linkageP = &gLinkages[i];
    }
    compP->scopeP->linkageP = &gLinkages[0];
}

// Returns true if the routines of a linkage are in am1 files.
bool
isAm1Linkage(const Linkage *linkageP)
{
    return( linkageP && ((linkageP->type == LINKAGE_JSP) || (linkageP->type == LINKAGE_JDA)) );
}

// Returns true if a routine with one linkage can be called by the other.
static bool
isSameLinkage(const Linkage *leftP, const Linkage *rightP)
{
    return( (leftP->type == rightP->type) && (leftP->inputCount == rightP->inputCount)
        && (leftP->outputCount == rightP->outputCount) && (leftP->channel == rightP->channel)
        && !memcmp(leftP->inputs, rightP->inputs, sizeof(leftP->inputs))
        && !memcmp(leftP->outputs, rightP->outputs, sizeof(leftP->outputs)) );
}

// Returns an object's linkage, which is the usual one if it was given none.
static const Linkage *
objectLinkage(const Object *objectP)
{
    return( objectP->linkageP?objectP->linkageP:&gLinkages[0] );
}

// Returns the routine at an address that is its name, or NULL.
static Object *
routineAt(const Node *addressP)
{
    return( ((addressP->kind == NODE_NAME) && addressP->objectP->isRoutine && (addressP->offset == 0))?addressP->objectP:
        NULL );
}

// Returns the linkage of a call that names none.
const Linkage *
linkageOf(Compiler *compP, const Node *addressP)
{
const Object *objectP;

    return( (objectP = routineAt(addressP))?objectLinkage(objectP):compP->scopeP->linkageP );
}

// Reports a routine whose linkage in this module differs from the one in its definition.
void
checkLinkage(Compiler *compP, SourcePos pos, const Object *objectP, const Object *definedP)
{
    if( !isSameLinkage(objectLinkage(objectP), objectLinkage(definedP)) )
    {
        reportError(compP, pos, "'%s' has the linkage '%s' here, and '%s' on %s", objectP->nameP,
            objectLinkage(objectP)->nameP, objectLinkage(definedP)->nameP, lineText(compP, pos, definedP->pos));
    }
}

// Gives a routine the linkage that a declaration says it has.
// All its declarations must say the same.
void
setLinkage(Compiler *compP, SourcePos pos, Object *objectP, const Linkage *linkageP)
{
    if( objectP->linkageP && !isSameLinkage(objectP->linkageP, linkageP) )
    {
        reportError(compP, pos, "'%s' has the linkage '%s' here, and its earlier declaration says '%s'", objectP->nameP,
            linkageP->nameP, objectP->linkageP->nameP);
    }
    objectP->linkageP = linkageP;
}

// Parses where a linkage passes an actual, which is a register.
// Returns the register's number, or NO_NUMBER after reporting an error.
static int
parseLocation(Compiler *compP, const char *typeNameP)
{
SourcePos pos;
int number;

    pos = compP->lexer.token.pos;
    number = NO_NUMBER;
    if( acceptToken(compP, KW_REGISTER) )
    {
        if( !expectToken(compP, '=') || !parseNumber(compP, &number) )
        {
            return( NO_NUMBER );
        }
    }
    else if( compP->lexer.token.nameP && !strcmp(compP->lexer.token.nameP, "STANDARD") )
    {
        lexAdvance(compP);
    }
    if( (number != REGISTER_AC) && (number != REGISTER_IO) )
    {
        reportError(compP, pos, "a %s linkage passes its actuals in REGISTER = 0, which is AC, and REGISTER = 1, which is IO",
            typeNameP);
        return( NO_NUMBER );
    }
    return( number );
}

// Parses a list of registers, and stores how many there are.
static void
parseLocations(Compiler *compP, const char *typeNameP, int *registersP, int *countP)
{
SourcePos pos;
int number;
int i;

    if( (compP->lexer.token.code == ')') || (compP->lexer.token.code == ';') )
    {
        return;
    }
    do
    {
        pos = compP->lexer.token.pos;
        if( (number = parseLocation(compP, typeNameP)) == NO_NUMBER )
        {
            continue;
        }
        for( i = 0; (i < *countP) && (registersP[i] != number); i++ )
        {
        }
        if( i < *countP )
        {
            reportError(compP, pos, "REGISTER = %d is already in this list", number);
            continue;
        }
        registersP[(*countP)++] = number;
    } while( !compP->isRecovering && acceptToken(compP, ',') );
}

// Parses the locations of a JSP or JDA linkage.
static void
parseRegisterLinkage(Compiler *compP, SourcePos pos, const char *typeNameP, Linkage *linkageP)
{
    linkageP->type = strcmp(typeNameP, "JSP")?LINKAGE_JDA:LINKAGE_JSP;
    if( !acceptToken(compP, '(') )
    {
        return;
    }
    parseLocations(compP, typeNameP, linkageP->inputs, &linkageP->inputCount);
    if( acceptToken(compP, ';') )
    {
        parseLocations(compP, typeNameP, linkageP->outputs, &linkageP->outputCount);
    }
    expectToken(compP, ')');
    if( (linkageP->type == LINKAGE_JSP) && linkageP->inputCount
        && ((linkageP->inputs[0] == REGISTER_AC) || (linkageP->inputCount > 1)) )
    {
        reportError(compP, pos, "jsp puts the return address in AC, so a JSP linkage cannot pass an actual there");
    }
}

// Parses the locations of an F10 linkage, which can only be the block.
static void
parseBlockLinkage(Compiler *compP, Linkage *linkageP)
{
bool isGood;

    linkageP->type = LINKAGE_BLOCK;
    if( !acceptToken(compP, '(') )
    {
        return;
    }
    while( (compP->lexer.token.code != ')') && !compP->isRecovering )
    {
        isGood = (compP->lexer.token.code == ',')
            || (compP->lexer.token.nameP && !strcmp(compP->lexer.token.nameP, "STANDARD"));
        if( !isGood )
        {
            reportError(compP, compP->lexer.token.pos, "an F10 linkage passes every actual in a block, which is STANDARD");
            compP->isRecovering = true;
            return;
        }
        lexAdvance(compP);
    }
    expectToken(compP, ')');
}

// Parses the channel of an INTERRUPT linkage, if it has one.
static void
parseHandlerLinkage(Compiler *compP, SourcePos pos, Linkage *linkageP)
{
    linkageP->type = LINKAGE_INTERRUPT;
    if( !acceptToken(compP, '(') )
    {
        return;
    }
    if( parseNumber(compP, &linkageP->channel) && ((linkageP->channel < 0) || (linkageP->channel > MAX_CHANNEL)) )
    {
        reportError(compP, pos, "a break channel is from 0 to %d, not %d", MAX_CHANNEL, linkageP->channel);
        linkageP->channel = 0;
    }
    expectToken(compP, ')');
}

// Parses LINKAGE after the word itself.
void
parseLinkages(Compiler *compP)
{
const char *nameP;
const char *typeNameP;
Linkage *linkageP;
SourcePos pos;
SourcePos typePos;

    do
    {
        if( !(nameP = expectName(compP, &pos)) || !expectToken(compP, '=')
            || !(typeNameP = expectName(compP, &typePos)) )
        {
            return;
        }
        linkageP = arenaAlloc(&compP->arena, sizeof(Linkage));
        linkageP->nameP = nameP;
        linkageP->channel = NO_NUMBER;
        if( !strcmp(typeNameP, "JSP") || !strcmp(typeNameP, "JDA") )
        {
            parseRegisterLinkage(compP, typePos, typeNameP, linkageP);
        }
        else if( !strcmp(typeNameP, "F10") )
        {
            parseBlockLinkage(compP, linkageP);
        }
        else if( !strcmp(typeNameP, "INTERRUPT") )
        {
            parseHandlerLinkage(compP, typePos, linkageP);
        }
        else
        {
            reportError(compP, typePos, "'%s' is not a linkage type here, and those are JSP, JDA, F10 and INTERRUPT",
                typeNameP);
            compP->isRecovering = true;
            return;
        }
        if( acceptToken(compP, ':') && (compP->lexer.token.code != ',') && (compP->lexer.token.code != ';') )
        {
            reportError(compP, compP->lexer.token.pos,
                "%s cannot be in a linkage here, since no register can hold a variable", lexTokenText(compP));
            compP->isRecovering = true;
        }
        addSymbol(compP, nameP, pos, SYM_LINKAGE)->linkageP = linkageP;
    } while( !compP->isRecovering && acceptToken(compP, ',') );
}

// Parses BUILTIN after the word itself.
void
parseBuiltins(Compiler *compP)
{
const char *nameP;
SourcePos pos;
Symbol *symbolP;
size_t i;

    do
    {
        if( !(nameP = expectName(compP, &pos)) )
        {
            return;
        }
        for( i = 0; (i < (sizeof(gBuiltins) / sizeof(gBuiltins[0]))) && strcmp(nameP, gBuiltins[i].nameP); i++ )
        {
        }
        if( i == (sizeof(gBuiltins) / sizeof(gBuiltins[0])) )
        {
            reportError(compP, pos, "there is no BUILTIN function '%s'", nameP);
            addSymbol(compP, nameP, pos, SYM_ERROR);
            continue;
        }
        symbolP = addSymbol(compP, nameP, pos, SYM_FUNCTION);
        symbolP->function = FUNCTION_MACHINE;
        symbolP->builtinP = &gBuiltins[i];
    } while( acceptToken(compP, ',') );
}

// Returns the C function that does what a call needs, and adds it to the module the first time.
static Object *
findMachine(Compiler *compP, SourcePos pos, const Machine *wantedP, const char *prefixP, bool isNoValue)
{
Machine **nextPP;
Machine *machineP;

    for( nextPP = &compP->moduleP->machinesP; (machineP = *nextPP); nextPP = &machineP->nextP )
    {
        if( (machineP->code == wantedP->code) && (machineP->routineP == wantedP->routineP)
            && (machineP->number == wantedP->number) && (machineP->inputs == wantedP->inputs)
            && (machineP->outputs == wantedP->outputs) && (machineP->objectP->isNoValue == isNoValue) )
        {
            return( machineP->objectP );
        }
    }
    machineP = arenaAlloc(&compP->arena, sizeof(Machine));
    *machineP = *wantedP;
    machineP->objectP = newObject(compP, prefixP, pos, STORE_OWN);
    machineP->objectP->isRoutine = true;
    machineP->objectP->isDefined = true;
    machineP->objectP->isNoValue = isNoValue;
    // A name from the program has no capitals.
    machineP->objectP->cNameP = arenaPrint(&compP->arena, "%s_%d", prefixP, ++compP->moduleP->names);
    *nextPP = machineP;
    return( machineP->objectP );
}

// Adds an actual to the call of a C function.
static void
addActual(MachineCall *callP, Node *nodeP)
{
    // A node that is in another list cannot be in this one.
    appendNode(&callP->actuals, copyNode(callP->sequence.compP, nodeP->pos, nodeP));
}

// Returns the node for a machine call, a call of the C function or the instructions in place.
static Node *
makeMachineNode(MachineCall *callP, bool needsValue)
{
Compiler *compP;
Machine *machineP;
Node *nodeP;

    compP = callP->sequence.compP;
    if( !callP->isInPlace )
    {
        nodeP = makeName(compP, callP->sequence.pos, findMachine(compP, callP->sequence.pos, &callP->machine, callP->prefixP,
            !needsValue));
        return( makeCall(compP, callP->sequence.pos, nodeP, callP->actuals.firstP, !needsValue) );
    }
    machineP = arenaAlloc(&compP->arena, sizeof(Machine));
    *machineP = callP->machine;
    nodeP = newNode(compP, NODE_INSTRUCTIONS, callP->sequence.pos);
    nodeP->machineP = machineP;
    nodeP->listP = callP->actuals.firstP;
    nodeP->isNoValue = !needsValue;
    markNode(nodeP);
    return( nodeP );
}

// Returns the tree of a call of a C function, with its outputs stored.
// The function stores each register that it does not return at an address passed to it.
static Node *
makeMachineCall(MachineCall *callP)
{
Compiler *compP;
SourcePos pos;
Object *localsPP[REGISTER_COUNT] = { NULL };
Object *valueP;
Node *nodeP;
Node *assignP;
bool needsValue;
bool hasOutputs;
int i;

    compP = callP->sequence.compP;
    pos = callP->sequence.pos;
    hasOutputs = false;
    needsValue = !callP->isNoValue;
    for( i = 0; i < REGISTER_COUNT; i++ )
    {
        if( !callP->outputsPP[i] )
        {
            continue;
        }
        hasOutputs = true;
        if( i == callP->valueRegister )
        {
            needsValue = true;
            continue;
        }
        localsPP[i] = newLocal(compP, compP->routineP, "OUTPUT", pos, STORE_LOCAL, 1);
        callP->machine.outputs |= 1u << i;
        addActual(callP, makeName(compP, pos, localsPP[i]));
    }
    nodeP = makeMachineNode(callP, needsValue);
    if( !hasOutputs )
    {
        return( closeSequence(&callP->sequence, nodeP) );
    }
    valueP = NULL;
    if( needsValue )
    {
        valueP = newLocal(compP, compP->routineP, "RESULT", pos, STORE_LOCAL, 1);
        nodeP = makeAssign(compP, pos, makeName(compP, pos, valueP), nodeP);
        if( callP->valueRegister != NO_NUMBER )
        {
            localsPP[callP->valueRegister] = valueP;
        }
    }
    appendNode(&callP->sequence.actions, nodeP);
    assignP = NULL;
    for( i = 0; i < REGISTER_COUNT; i++ )
    {
        if( !callP->outputsPP[i] )
        {
            continue;
        }
        if( assignP )
        {
            appendNode(&callP->sequence.actions, assignP);
        }
        assignP = makeAssign(compP, pos, callP->outputsPP[i], makeFetch(compP, pos, makeName(compP, pos, localsPP[i])));
    }
    if( callP->isNoValue )
    {
        assignP->isNoValue = true;
        return( closeSequence(&callP->sequence, assignP) );
    }
    appendNode(&callP->sequence.actions, assignP);
    return( closeSequence(&callP->sequence, makeFetch(compP, pos, makeName(compP, pos, valueP))) );
}

// Returns a call of a routine in an am1 file.
static Node *
makeRegisterCall(Compiler *compP, SourcePos pos, Node *addressP, const Linkage *linkageP, const Actuals *actualsP,
    bool isNoValue)
{
MachineCall call = { 0 };
Node *inputsPP[REGISTER_COUNT] = { NULL };
Node *inputP;
Node *nextP;
bool keepsAll;
int i;

    if( (actualsP->inputs > linkageP->inputCount) || (actualsP->outputs > linkageP->outputCount) )
    {
        reportError(compP, pos, "the linkage '%s' has %d inputs and %d outputs, and this call has %d and %d", linkageP->nameP,
            linkageP->inputCount, linkageP->outputCount, actualsP->inputs, actualsP->outputs);
        return( makeConstant(compP, pos, 0) );
    }
    openSequence(&call.sequence, compP, pos);
    startList(&call.actuals);
    call.machine.code = (linkageP->type == LINKAGE_JSP)?MACHINE_JSP:MACHINE_JDA;
    call.machine.routineP = routineAt(addressP);
    call.machine.number = NO_NUMBER;
    call.prefixP = (linkageP->type == LINKAGE_JSP)?"Jsp":"Jda";
    call.valueRegister = REGISTER_AC;
    call.isNoValue = isNoValue || (call.machine.routineP && call.machine.routineP->isNoValue);
    // The actuals of the C function are in the order of the registers.
    keepsAll = (actualsP->outputs > 0) || ((linkageP->inputCount > 1) && (linkageP->inputs[0] != REGISTER_AC));
    if( !call.machine.routineP )
    {
        addActual(&call, keepsAll?keepValue(&call.sequence, addressP):addressP);
    }
    for( inputP = actualsP->inputsP, i = 0; inputP; inputP = nextP, i++ )
    {
        nextP = inputP->nextP;
        inputsPP[linkageP->inputs[i]] = keepsAll?keepValue(&call.sequence, inputP):inputP;
    }
    for( i = 0; i < linkageP->inputCount; i++ )
    {
        call.machine.inputs |= 1u << linkageP->inputs[i];
    }
    for( i = 0; i < REGISTER_COUNT; i++ )
    {
        if( call.machine.inputs & (1u << i) )
        {
            addActual(&call, inputsPP[i]?inputsPP[i]:makeConstant(compP, pos, 0));
        }
    }
    for( i = 0; i < actualsP->outputs; i++ )
    {
        if( actualsP->outputsPP[i] )
        {
            call.outputsPP[linkageP->outputs[i]] = keepPlace(&call.sequence, actualsP->outputsPP[i]);
        }
    }
    return( makeMachineCall(&call) );
}

// Returns a call that passes the address of a block with its actuals.
static Node *
makeBlockCall(Compiler *compP, SourcePos pos, Node *addressP, const Actuals *actualsP, bool isNoValue)
{
Sequence sequence;
Object *blockP;
Node *actualP;
Node *nextP;
int i;

    openSequence(&sequence, compP, pos);
    addressP = keepValue(&sequence, addressP);
    blockP = newLocal(compP, compP->routineP, "BLOCK", pos, STORE_LOCAL, actualsP->inputs + 1);
    appendNode(&sequence.actions, makeAssign(compP, pos, makeName(compP, pos, blockP),
        makeConstant(compP, pos, actualsP->inputs)));
    for( actualP = actualsP->inputsP, i = 1; actualP; actualP = nextP, i++ )
    {
        nextP = actualP->nextP;
        actualP->nextP = NULL;
        appendNode(&sequence.actions, makeAssign(compP, actualP->pos,
            makeIndex(compP, pos, makeName(compP, pos, blockP), makeConstant(compP, pos, i)), actualP));
    }
    return( closeSequence(&sequence, makeCall(compP, pos, addressP, makeName(compP, pos, blockP), isNoValue)) );
}

// Returns a call by a linkage.
Node *
makeLinkedCall(Compiler *compP, SourcePos pos, Node *addressP, const Linkage *linkageP, const Actuals *actualsP,
    bool isNoValue)
{
const Object *objectP;

    objectP = routineAt(addressP);
    if( objectP && !isSameLinkage(objectLinkage(objectP), linkageP) )
    {
        reportError(compP, pos, "'%s' has the linkage '%s', and this call has '%s'", objectP->nameP,
            objectLinkage(objectP)->nameP, linkageP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    if( linkageP->type == LINKAGE_INTERRUPT )
    {
        reportError(compP, pos, "a routine with the linkage '%s' is called only by a break", linkageP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    if( actualsP->outputs && !isAm1Linkage(linkageP) )
    {
        reportError(compP, actualsP->outputPos, "the linkage '%s' has no outputs", linkageP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    if( (linkageP->type == LINKAGE_PLAIN) || !compP->routineP )
    {
        // Outside a routine any call is an error, which is reported where the value is needed.
        return( makeCall(compP, pos, addressP, actualsP->inputsP, isNoValue) );
    }
    if( linkageP->type == LINKAGE_BLOCK )
    {
        return( makeBlockCall(compP, pos, addressP, actualsP, isNoValue) );
    }
    return( makeRegisterCall(compP, pos, addressP, linkageP, actualsP, isNoValue) );
}

// Binds the formals of an F10 routine to their places in the block.
// The routine's only formal in C is the address of the block.
static void
bindFormals(Compiler *compP, SourcePos pos, Routine *routineP)
{
Object *blockP;
Symbol *symbolP;
int i;

    blockP = newLocal(compP, routineP, "BLOCK", pos, STORE_FORMAL, 1);
    for( i = 0; i < routineP->formalCount; i++ )
    {
        symbolP = findInScope(compP, routineP->formalsPP[i]->nameP);
        symbolP->kind = SYM_BIND;
        symbolP->objectP = NULL;
        symbolP->valueP = makeIndex(compP, pos, makeFetch(compP, pos, makeName(compP, pos, blockP)),
            makeConstant(compP, pos, i + 1));
    }
    routineP->formalsPP = arenaAlloc(&compP->arena, sizeof(Object *));
    routineP->formalsPP[0] = blockP;
    routineP->formalCount = 1;
    // A call can have any number of actuals.
    routineP->objectP->formals = -1;
}

// Checks that a routine of this module can have its linkage, and makes its formals what
// the linkage needs.
void
checkBody(Compiler *compP, SourcePos pos, Routine *routineP)
{
const Object *objectP;
const Linkage *linkageP;

    objectP = routineP->objectP;
    linkageP = objectLinkage(objectP);
    switch( linkageP->type )
    {
    case LINKAGE_PLAIN:
        break;
    case LINKAGE_BLOCK:
        bindFormals(compP, pos, routineP);
        break;
    case LINKAGE_JSP:
    case LINKAGE_JDA:
        reportError(compP, pos, "the linkage '%s' is only for a routine in an am1 file", linkageP->nameP);
        break;
    case LINKAGE_INTERRUPT:
        if( routineP->formalCount || !objectP->isNoValue )
        {
            reportError(compP, pos, "'%s' handles breaks, so it must be NOVALUE and have no formals", objectP->nameP);
        }
        break;
    }
}

// Reports a use of the break system that the program's handlers do not allow.
// firstP is the first handler, or NULL if the program has none.
static void
checkBreakUse(Compiler *compP, const Machine *machineP, const Object *firstP)
{
bool hasChannel;

    switch( machineP->code )
    {
    case MACHINE_SBS_ON:
        if( !firstP )
        {
            reportError(compP, machineP->objectP->pos, "SBS_ON needs a routine with an INTERRUPT linkage");
        }
        break;
    case MACHINE_SBS_REQUEST:
    case MACHINE_SBS_ENABLE:
    case MACHINE_SBS_DISABLE:
        hasChannel = firstP && (firstP->linkageP->channel != NO_NUMBER);
        if( (machineP->number != NO_NUMBER) && !hasChannel )
        {
            reportError(compP, machineP->objectP->pos,
                "a break channel needs a routine with the linkage INTERRUPT and a channel");
        }
        break;
    default:
        break;
    }
}

// Checks the break handlers of all the modules against each other, and the uses of breaks
// against them.
void
checkHandlers(Compiler *compP)
{
const Module *moduleP;
const Routine *routineP;
const Machine *machineP;
const Object *objectP;
const Object *firstP;
const Object *handlersPP[MAX_CHANNEL + 1] = { NULL };
int channel;

    firstP = NULL;
    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        for( routineP = moduleP->routinesP; routineP; routineP = routineP->nextP )
        {
            objectP = routineP->objectP;
            if( objectLinkage(objectP)->type != LINKAGE_INTERRUPT )
            {
                continue;
            }
            channel = objectP->linkageP->channel;
            if( firstP && ((channel == NO_NUMBER) != (firstP->linkageP->channel == NO_NUMBER)) )
            {
                reportError(compP, objectP->pos, "'%s' has %s channel, and the handler on %s has %s", objectP->nameP,
                    (channel == NO_NUMBER)?"no":"a", lineText(compP, objectP->pos, firstP->pos),
                    (channel == NO_NUMBER)?"one":"none");
                continue;
            }
            firstP = objectP;
            channel = (channel == NO_NUMBER)?0:channel;
            if( handlersPP[channel] )
            {
                reportError(compP, objectP->pos, "'%s' and the handler on %s are for the same breaks", objectP->nameP,
                    lineText(compP, objectP->pos, handlersPP[channel]->pos));
            }
            handlersPP[channel] = objectP;
        }
    }
    for( moduleP = compP->modulesP; moduleP; moduleP = moduleP->nextP )
    {
        for( machineP = moduleP->machinesP; machineP; machineP = machineP->nextP )
        {
            checkBreakUse(compP, machineP, firstP);
        }
    }
}

// Stores a first operand that must be known at compile time.
// Returns false after reporting an error.
static bool
takeNumber(Compiler *compP, const Symbol *symbolP, const Node *nodeP, int *numberP)
{
const Builtin *builtinP;

    builtinP = symbolP->builtinP;
    if( !isConstant(nodeP) )
    {
        reportError(compP, nodeP->pos, "the first operand of '%s' must be a compile-time constant", symbolP->nameP);
        return( false );
    }
    *numberP = nodeP->value;
    if( nodeP->value > builtinP->limit )
    {
        if( builtinP->limit == MAX_IOT )
        {
            reportError(compP, nodeP->pos, "the code of an IOT is from 0 to %%O'%o', not %%O'%o'", MAX_IOT, nodeP->value);
        }
        else
        {
            reportError(compP, nodeP->pos, "a break channel is from 0 to %d, not %d", MAX_CHANNEL, signedValue(nodeP->value));
        }
        return( false );
    }
    return( true );
}

// Returns the tree of an IOT.
// Its operands after the code are the contents of IO and AC before the IOT.
static Node *
makeIot(Compiler *compP, SourcePos pos, const Builtin *builtinP, int number, const Actuals *actualsP)
{
static const int inputRegisters[] = { REGISTER_IO, REGISTER_AC };
MachineCall call = { 0 };
Node *inputsPP[REGISTER_COUNT] = { NULL };
Node *inputP;
Node *nextP;
int i;

    openSequence(&call.sequence, compP, pos);
    startList(&call.actuals);
    call.machine.code = builtinP->code;
    call.machine.number = number;
    call.prefixP = builtinP->prefixP;
    call.isInPlace = isDirectHere(compP);
    call.valueRegister = (builtinP->code == MACHINE_IOT)?REGISTER_IO:NO_NUMBER;
    for( inputP = actualsP->inputsP->nextP, i = 0; inputP; inputP = nextP, i++ )
    {
        nextP = inputP->nextP;
        inputsPP[inputRegisters[i]] = keepValue(&call.sequence, inputP);
        call.machine.inputs |= 1u << inputRegisters[i];
    }
    for( i = 0; i < REGISTER_COUNT; i++ )
    {
        if( inputsPP[i] )
        {
            addActual(&call, inputsPP[i]);
        }
    }
    // An IOT returns IO, so its one output is AC.
    for( i = 0; i < actualsP->outputs; i++ )
    {
        if( actualsP->outputsPP[i] )
        {
            call.outputsPP[((builtinP->code == MACHINE_IOT) || i)?REGISTER_AC:REGISTER_IO]
                = keepPlace(&call.sequence, actualsP->outputsPP[i]);
        }
    }
    return( makeMachineCall(&call) );
}

// Returns a shift that brings in zeros on both sides.
static Node *
makeShift(Compiler *compP, SourcePos pos, Node *valueP, Node *countP)
{
int count;

    valueP->nextP = NULL;
    if( !isConstant(countP) )
    {
        valueP->nextP = countP;
        return( makeLibraryCall(compP, pos, "BlLogicalShift", valueP) );
    }
    count = signedValue(countP->value);
    if( (count >= 0) || (count <= -BITS_PER_VALUE) )
    {
        return( makeBinary(compP, pos, OP_SHIFT, valueP, makeNumber(compP, pos, (count < 0)?BITS_PER_VALUE:count)) );
    }
    return( makeBinary(compP, pos, OP_AND, makeBinary(compP, pos, OP_SHIFT, valueP, countP),
        makeConstant(compP, pos, WORD_MASK >> -count)) );
}

// Returns a function that gives an actual of the routine, or the block they are in.
static Node *
makeBlockFunction(Compiler *compP, SourcePos pos, const Symbol *symbolP, Node *numberP)
{
const Routine *routineP;
Node *blockP;

    routineP = compP->routineP;
    if( !routineP || (objectLinkage(routineP->objectP)->type != LINKAGE_BLOCK) )
    {
        reportError(compP, pos, "'%s' is only for a routine with an F10 linkage", symbolP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    blockP = makeFetch(compP, pos, makeName(compP, pos, routineP->formalsPP[0]));
    if( symbolP->builtinP->code == MACHINE_BLOCK )
    {
        return( blockP );
    }
    return( makeFetch(compP, pos, numberP?makeIndex(compP, pos, blockP, numberP):blockP) );
}

// Returns true if a function without an IOT is done in place under the switch DIRECT.
// The number of a flag or a switch is then part of an instruction, so it must be known.
static bool
isInPlace(Compiler *compP, MachineCode code, const Node *operandP)
{
int last;

    if( !isDirectHere(compP) )
    {
        return( false );
    }
    switch( code )
    {
    case MACHINE_TEST_WORD:
        return( true );
    case MACHINE_SENSE:
    case MACHINE_FLAG:
    case MACHINE_SET_FLAG:
    case MACHINE_CLEAR_FLAG:
        last = ((code == MACHINE_SET_FLAG) || (code == MACHINE_CLEAR_FLAG))?ALL_FLAGS:MAX_FLAG;
        return( isConstant(operandP) && (operandP->value >= 1) && (operandP->value <= last) );
    default:
        return( false );
    }
}

// Returns the tree of a BUILTIN function whose operands have been checked.
static Node *
makeMachineFunction(Compiler *compP, SourcePos pos, const Symbol *symbolP, const Actuals *actualsP)
{
const Builtin *builtinP;
MachineCall call = { 0 };
Node *operandP;
Node *nextP;
int number;

    builtinP = symbolP->builtinP;
    operandP = actualsP->inputsP;
    number = NO_NUMBER;
    if( builtinP->limit && operandP && !takeNumber(compP, symbolP, operandP, &number) )
    {
        return( makeConstant(compP, pos, 0) );
    }
    switch( builtinP->code )
    {
    case MACHINE_IOT:
    case MACHINE_IOTSKIP:
        return( makeIot(compP, pos, builtinP, number, actualsP) );
    case MACHINE_SHIFT:
        return( makeShift(compP, pos, operandP, operandP->nextP) );
    case MACHINE_ACTUAL_COUNT:
    case MACHINE_ACTUAL:
    case MACHINE_BLOCK:
        return( makeBlockFunction(compP, pos, symbolP, operandP) );
    case MACHINE_ROTATE:
        if( !isConstant(operandP->nextP) )
        {
            return( makeLibraryCall(compP, pos, "BlRotate", operandP) );
        }
        number = signedValue(operandP->nextP->value);
        operandP->nextP = NULL;
        break;
    case MACHINE_DPY:
    case MACHINE_DPYI:
        number = USUAL_LEVEL;
        if( (nextP = operandP->nextP->nextP) )
        {
            if( !isConstant(nextP) || (nextP->value > MAX_LEVEL) )
            {
                reportError(compP, nextP->pos, "the level of a point must be a constant from 0 to %d", MAX_LEVEL);
                return( makeConstant(compP, pos, 0) );
            }
            number = nextP->value;
            operandP->nextP->nextP = NULL;
        }
        break;
    default:
        operandP = builtinP->limit?NULL:operandP;
        break;
    }
    openSequence(&call.sequence, compP, pos);
    startList(&call.actuals);
    if( (call.isInPlace = isInPlace(compP, builtinP->code, operandP)) && operandP )
    {
        number = operandP->value;
        operandP = NULL;
    }
    for( ; operandP; operandP = nextP )
    {
        nextP = operandP->nextP;
        addActual(&call, operandP);
    }
    call.machine.code = builtinP->code;
    call.machine.number = number;
    call.prefixP = builtinP->prefixP;
    call.valueRegister = NO_NUMBER;
    call.isNoValue = builtinP->isNoValue;
    return( makeMachineCall(&call) );
}

// Parses a BUILTIN function after its name.
Node *
parseMachineFunction(Compiler *compP, const Symbol *symbolP, SourcePos pos)
{
const Builtin *builtinP;
Actuals actuals;
int mostOutputs;

    builtinP = symbolP->builtinP;
    if( (builtinP->code == MACHINE_MACHOP) || (builtinP->code == MACHINE_MACHSKIP) )
    {
        return( parseAm1Function(compP, symbolP, builtinP->code, pos) );
    }
    parseActuals(compP, &actuals);
    if( compP->isRecovering )
    {
        return( makeConstant(compP, pos, 0) );
    }
    mostOutputs = (builtinP->code == MACHINE_IOT)?1:((builtinP->code == MACHINE_IOTSKIP)?2:0);
    if( (actuals.inputs < builtinP->least) || (actuals.inputs > builtinP->most) || (actuals.outputs > mostOutputs) )
    {
        reportError(compP, pos, "'%s' cannot have %d operand%s and %d output%s", symbolP->nameP, actuals.inputs,
            (actuals.inputs == 1)?"":"s", actuals.outputs, (actuals.outputs == 1)?"":"s");
        return( makeConstant(compP, pos, 0) );
    }
    if( !compP->routineP )
    {
        reportError(compP, pos, "'%s' must be in a routine", symbolP->nameP);
        return( makeConstant(compP, pos, 0) );
    }
    return( makeMachineFunction(compP, pos, symbolP, &actuals) );
}
