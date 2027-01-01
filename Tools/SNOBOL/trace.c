// trace.c - TRACE and STOPTR, and what is done when something traced happens.
//
// Each trace is a block of the heap, linked from machine.root[TRACES].
// It has the type of the trace, the place that is traced and a tag.
// With a function of the program's it also has code that calls it with the name and the tag.
//
// Nothing here runs that code, since run() is never called from inside.
// A function that finds such a trace leaves the code in machine.root[TRACE_CALL_CODE] and answers WANT_TRACE.
// run() then runs the code in a frame, and goes on where it was.
// A trace with no function writes its line here, and nothing allocates while it does.
#include "snobol.h"

// The types in the order of enum trace, and then by their first letters.
static const char types[] = "VALUE\0LABEL\0KEYWORD\0CALL\0RETURN\0FUNCTION\0V\0L\0K\0C\0R\0F";

// The words of code that call a function, without the first two of the block.
#define CALLING 8

// Makes the other parts look for traces when there can be any.
// The next statement then counts itself alone.
void
setTracing(void)
{
    machine.tracing = (machine.keyword[KEY_FTRACE] > 0)
                      || ((machine.keyword[KEY_TRACE] > 0) && (machine.root[TRACES] != 0));
    restartCount();
}

// Returns the trace of a type for a place, or 0.
// A place with no block stands for a keyword, which is found by its number alone.
word
findTrace(int type, word block, word offset)
{
const word *traceP;
word trace;

    for( trace = machine.root[TRACES]; trace != 0; trace = traceP[TRACED_NEXT] )
    {
        traceP = BLOCK(trace);
        if( (traceP[TRACED_OFFSET] == offset) && (traceP[TRACED_TYPE] == SMALL(type))
            && ((block == 0) || (traceP[TRACED_BLOCK] == block)) )
        {
            break;
        }
    }
    return( trace );
}

// Returns the number of the type of trace that a value names, as an integer value, or an error.
// It allocates.
static word
typeNamed(const word *valueP)
{
word name;
int type;

    if( *valueP == NULL_STRING )
    {
        return( SMALL(TRACE_VALUE) );
    }
    name = nameOf(valueP);
    if( !IS_VALUE(name) )
    {
        return( name );
    }
    type = findWord(types, TRACE_TYPES * 2, name);
    if( type >= TRACE_TYPES )
    {
        type -= TRACE_TYPES;
    }
    return( (type == TRACE_TYPES)? BAD_ARGUMENT: SMALL(type) );
}

// Changes the first two arguments of TRACE or STOPTR to the place that is traced.
// Returns the type of trace, or an error.
// It allocates.
static word
tracedPlace(word *argumentP)
{
word type;
word value;

    type = typeNamed(argumentP + 1);
    value = toPlace(argumentP);
    if( !IS_VALUE(value) )
    {
        return( value );
    }
    if( (type == SMALL(TRACE_KEYWORD)) && !IS_INTEGER(argumentP[0]) && (*BLOCK(argumentP[0]) < STRING) )
    {
        // No item has an offset below 0, so none is taken for a keyword.
        argumentP[1] = SMALL(-1 - findKeyword(argumentP[0]));
    }
    return( type );
}

// Makes one trace, or changes the one that is there.
// Notes:
// - The place, the tag and the function's name or 0 are four values on the stack.
// - The value that names the place is in machine.root[0].
// - It allocates.
static void
addTrace(int type, const word *argumentP)
{
word *blockP;
word trace;
word code;

    needRoom((BLOCK_DATA + CALLING) + (BLOCK_DATA + TRACED_LENGTH));
    code = 0;
    if( argumentP[3] != NULL_STRING )
    {
        code = takeBlock(CODE | CALLING);
        blockP = BLOCK(code);
        blockP[CODE_TYPE] = EXPRESSION_CODE;
        blockP += CODE_START;
        blockP[0] = DO(OP_NAME);
        blockP[1] = machine.root[0];
        blockP[2] = DO(OP_NAME);
        blockP[3] = argumentP[2];
        // A name that the function gives is not wanted, and must not be read from the input.
        blockP[4] = CALL(entryOf(argumentP[3]), 2) | PLACE_WANTED;
        blockP[5] = DO(OP_NOPLACE);
        blockP[6] = DO(OP_ENDEXPRESSION);
    }
    trace = findTrace(type, argumentP[0], argumentP[1]);
    if( trace == 0 )
    {
        trace = takeBlock(OTHER | TRACED_LENGTH);
        blockP = BLOCK(trace);
        blockP[OTHER_TYPE] = TRACED;
        blockP[TRACED_TYPE] = SMALL(type);
        blockP[TRACED_BLOCK] = argumentP[0];
        blockP[TRACED_OFFSET] = argumentP[1];
        blockP[TRACED_NEXT] = machine.root[TRACES];
        machine.root[TRACES] = trace;
        if( (type == TRACE_VALUE) && !IS_INTEGER(argumentP[0]) )
        {
            connectPlace(argumentP[0]);
        }
    }
    store(trace, TRACED_TAG, argumentP[2]);
    store(trace, TRACED_CODE, code);
}

// Does TRACE, whose four arguments are on the stack.
// Returns NULL_STRING or an error.
// It allocates.
word
startTrace(word *argumentP)
{
word value;
int type;
int last;

    if( argumentP[3] != NULL_STRING )
    {
        value = nameOf(argumentP + 3);
        if( !IS_VALUE(value) )
        {
            return( value );
        }
        argumentP[3] = value;
    }
    machine.root[0] = argumentP[0];
    value = tracedPlace(argumentP);
    if( !IS_VALUE(value) )
    {
        return( value );
    }
    if( !IS_INTEGER(argumentP[0]) && (*BLOCK(argumentP[0]) < STRING) )
    {
        machine.root[0] = argumentP[0];
    }
    type = PLAIN(value);
    last = type;
    if( type == TRACE_FUNCTION )
    {
        type = TRACE_CALL;
        last = TRACE_RETURN;
    }
    for( ; type <= last; type++ )
    {
        addTrace(type, argumentP);
    }
    setTracing();
    return( NULL_STRING );
}

// Takes away one trace.
// Returns 1, or 0 when there is none.
static int
dropTrace(int type, word block, word offset)
{
word trace;
word before;
word next;

    trace = findTrace(type, block, offset);
    if( trace == 0 )
    {
        return( 0 );
    }
    next = BLOCK(trace)[TRACED_NEXT];
    if( machine.root[TRACES] == trace )
    {
        machine.root[TRACES] = next;
    }
    else
    {
        before = machine.root[TRACES];
        while( BLOCK(before)[TRACED_NEXT] != trace )
        {
            before = BLOCK(before)[TRACED_NEXT];
        }
        store(before, TRACED_NEXT, next);
    }
    if( (type == TRACE_VALUE) && !IS_INTEGER(block) )
    {
        freePlace(block, offset);
    }
    return( 1 );
}

// Does STOPTR, whose two arguments are on the stack.
// Returns NULL_STRING, FAILURE when there is no such trace, or an error.
// It allocates.
word
stopTrace(word *argumentP)
{
word value;
int type;
int last;

    value = tracedPlace(argumentP);
    if( !IS_VALUE(value) )
    {
        return( value );
    }
    type = PLAIN(value);
    last = type;
    if( type == TRACE_FUNCTION )
    {
        // As in version 3.11, the trace of a return stays when there is none of a call.
        type = TRACE_CALL;
        last = TRACE_RETURN;
    }
    value = NULL_STRING;
    for( ; (type <= last) && (value == NULL_STRING); type++ )
    {
        if( !dropTrace(type, argumentP[0], argumentP[1]) )
        {
            value = FAILURE;
        }
    }
    setTracing();
    return( value );
}

// Writes a value, with quotes around a string when that is asked.
void
tellValue(word value, int quoted)
{
static struct text text;

    quoted &= !IS_INTEGER(value);
    if( !textOf(value, &text) )
    {
        describe(value, &text);
        quoted = 0;
    }
    else if( IS_BLOCK(value) && (*BLOCK(value) >= ARRAY) )
    {
        // This is a large integer.
        quoted = 0;
    }
    if( quoted )
    {
        tell("'");
    }
    tellText(&text);
    if( quoted )
    {
        tell("'");
    }
}

// Writes an integer of any size.
void
tellLong(long number)
{
static struct text text;

    numberText(number, &text);
    tellText(&text);
}

// Starts a line, which goes where OUTPUT does.
static void
startLine(void)
{
    tellListing(1);
    tell("    STATEMENT ");
    tellValue(machine.statement, 0);
    tell(": ");
}

// Ends a line with the time.
static void
endLine(void)
{
    tell(",TIME = ");
    tellLong(milliseconds());
    tellLine();
    tellListing(0);
}

// Starts a line about a function with the level that called it.
static void
tellLevel(int level)
{
    startLine();
    tell("LEVEL ");
    tellNumber(level);
    tell(" ");
}

// Writes the line of a call, given the function's definition.
static void
tellCall(word definition)
{
const word *blockP;
const word *nameP;
int count;

    tellLevel(machine.level);
    tell("CALL OF ");
    blockP = BLOCK(definition);
    tellValue(blockP[DEFINITION_NAME], 0);
    tell("(");
    nameP = blockP + DEFINITION_NAMES;
    for( count = PLAIN(blockP[DEFINITION_FORMALS]); count > 0; count-- )
    {
        tellValue(BLOCK(*nameP)[NAME_VALUE], 1);
        nameP++;
        if( count > 1 )
        {
            tell(",");
        }
    }
    tell(")");
    endLine();
}

// Writes the line of a return, given the function's definition.
static void
tellReturn(word definition)
{
word name;

    tellLevel(machine.level - 1);
    tellValue(machine.root[RETURN_TYPE], 0);
    tell(" OF ");
    name = BLOCK(definition)[DEFINITION_NAME];
    tellValue(name, 0);
    // A function that fails, by FRETURN, has no value.
    if( (BLOCK(machine.root[RETURN_TYPE])[NAME_TEXT] >> 9) != 'F' )
    {
        tell(" = ");
        tellValue(BLOCK(name)[NAME_VALUE], 1);
    }
    endLine();
}

// Writes the line of a trace that is not of a function.
static void
tellTrace(const word *traceP)
{
word block;
long number;

    startLine();
    block = traceP[TRACED_BLOCK];
    switch( PLAIN(traceP[TRACED_TYPE]) )
    {
    case TRACE_LABEL:
        tell("TRANSFER TO ");
        tellValue(block, 0);
        break;
    case TRACE_KEYWORD:
        tell("&");
        tellValue(block, 0);
        tell(" = ");
        switch( -1 - NUMBER(traceP[TRACED_OFFSET]) )
        {
        case KEY_ERRTYPE:
            number = machine.errorType;
            break;
        case KEY_FNCLEVEL:
            number = machine.level;
            break;
        case KEY_STCOUNT:
            number = statementCount();
            break;
        default:
            number = failureCount();
            break;
        }
        tellLong(number);
        break;
    default:
        // What is not a variable has only its tag for a name.
        tellValue((*BLOCK(block) < STRING)? block: traceP[TRACED_TAG], 0);
        tell(" = ");
        tellValue(BLOCK(block)[PLAIN(traceP[TRACED_OFFSET])], 1);
        break;
    }
    endLine();
}

// Does one trace, if there is one and &TRACE lets it.
// A trace of a call or a return needs the function's definition.
// Returns NULL_STRING when it is done, or WANT_TRACE when run() must call the program's function.
static word
trace(int type, word block, word offset, word definition)
{
const word *traceP;
word found;

    if( machine.keyword[KEY_TRACE] <= 0 )
    {
        return( NULL_STRING );
    }
    found = findTrace(type, block, offset);
    if( found == 0 )
    {
        return( NULL_STRING );
    }
    machine.keyword[KEY_TRACE]--;
    traceP = BLOCK(found);
    if( traceP[TRACED_CODE] != 0 )
    {
        machine.root[TRACE_CALL_CODE] = traceP[TRACED_CODE];
        return( WANT_TRACE );
    }
    if( type == TRACE_CALL )
    {
        tellCall(definition);
    }
    else if( type == TRACE_RETURN )
    {
        tellReturn(definition);
    }
    else
    {
        tellTrace(traceP);
    }
    return( NULL_STRING );
}

// Traces a new value of a variable, an item or a field, which it has already.
// Returns NULL_STRING or WANT_TRACE.
word
traceValue(word block, word offset)
{
    return( trace(TRACE_VALUE, block, offset, 0) );
}

// Traces a change of a keyword, which has its new value already.
// Returns NULL_STRING or WANT_TRACE.
word
traceKeyword(int keyword)
{
    return( trace(TRACE_KEYWORD, 0, SMALL(-1 - keyword), 0) );
}

// Traces a goto to a label.
// Returns NULL_STRING or WANT_TRACE.
word
traceLabel(word name)
{
    return( trace(TRACE_LABEL, name, SMALL(NAME_VALUE), 0) );
}

// Traces a call or a return.
// Returns NULL_STRING or WANT_TRACE.
// Notes:
// - At a call the names of the arguments have their values, and the level is still the caller's.
// - At a return none of that has changed back yet.
// - &FTRACE writes a separate line, before the one of a trace.
word
traceFunction(int type, word definition)
{
    if( machine.keyword[KEY_FTRACE] > 0 )
    {
        machine.keyword[KEY_FTRACE]--;
        if( type == TRACE_CALL )
        {
            tellCall(definition);
        }
        else
        {
            tellReturn(definition);
        }
    }
    return( trace(type, BLOCK(definition)[DEFINITION_NAME], SMALL(NAME_VALUE), definition) );
}

// Puts on the stack what a trace function of the program's must not change, and stops all tracing.
// The function's own return puts &STNO back.
// It allocates.
void
suspendTraces(void)
{
    *machine.topP = machine.lastStatement;
    machine.topP++;
    *machine.topP = newInteger(machine.keyword[KEY_TRACE]);
    machine.topP++;
    *machine.topP = newInteger(machine.keyword[KEY_FTRACE]);
    machine.topP++;
    machine.keyword[KEY_TRACE] = 0;
    machine.keyword[KEY_FTRACE] = 0;
    setTracing();
}

// Takes back what suspendTraces kept, given where that is on the stack.
void
resumeTraces(const word *keptP)
{
    machine.lastStatement = keptP[0];
    toLong(keptP[1], &machine.keyword[KEY_TRACE]);
    toLong(keptP[2], &machine.keyword[KEY_FTRACE]);
    setTracing();
}
