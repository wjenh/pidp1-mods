// run.c - runs compiled code.
//
// run() is one loop.
// It never calls itself.
// A call of the program's functions leaves a frame on the stack.
// It keeps its place in local variables, and corrects them when a collection has moved the code.
#include <stdlib.h>
#include "snobol.h"

#ifdef __c1__
#include <pdp1/switches.h>
#endif

#define CHUNK 64                // the statements run between two looks at &STLIMIT and the switches
#define STOP_SWITCH 3

// What a call leaves on the stack, after the old values of the names it changes.
#define FRAME_CODE 0
#define FRAME_NEXT 1            // where to go on in the code
#define FRAME_FAIL 2            // where to go when it fails, or 0
#define FRAME_BASE 3            // the bottom of the caller's stack
#define FRAME_STATEMENT 4
#define FRAME_OPERATION 5       // the call itself
#define FRAME_DEFINITION 6
#define FRAME 7

// What an expression leaves on the stack while it is run, for a match or for EVAL.
#define INNER_CODE 0
#define INNER_NEXT 1
#define INNER_FAIL 2
#define INNER_BASE 3
#define INNER_WANTED 4
#define INNER 5

// What is wanted of an expression.
#define MATCH_VALUE 0
#define MATCH_NAME 1
#define EVAL_VALUE 2
#define EVAL_PLACE 3            // when it has one

// These say what is next after a trace, whether or not it had a function of the program's to call.
#define FIRST_TRACED 4
#define TRACED_VALUE 4          // what follows in the code
#define TRACED_ERROR 5          // the statement fails
#define TRACED_CALL 6           // the call goes on, and the level goes up
#define TRACED_RETURN 7         // the return goes on, and the level goes down
#define TRACED_LEVEL 8          // the rest of the return
#define TRACED_LABEL 9          // the goto, whose label is on the stack
#define TRACED_MATCH 10         // the match
#define TRACED_KEPT 11          // the value that was stored, which is on the stack after its place

// In place of a count of arguments, this says that the last operand of a renamed . or $ or @ is
// already a value.
#define VALUED (-1)

#define ONE_ARGUMENT ((word)1 << COUNT_SHIFT)
#define TWO_ARGUMENTS ((word)2 << COUNT_SHIFT)

static long counted;            // the statements before this chunk
static int chunk;
static long failures;

// Returns &STCOUNT.
long
statementCount(void)
{
    return( counted + (chunk - machine.left) );
}

// Returns &STFCOUNT.
long
failureCount(void)
{
    return( failures );
}

// Makes the next statement look at &STLIMIT, which has changed.
void
restartCount(void)
{
    counted = statementCount();
    chunk = 0;
    machine.left = 0;
}

// Adds the short counts of the statistics to the long ones.
void
gatherCounts(void)
{
    machine.arithmeticBefore += machine.arithmetic;
    machine.arithmetic = 0;
    machine.matchesBefore += machine.matches;
    machine.matches = 0;
}

// Starts another chunk of statements, or stops the run when there may be no more.
static void
countMore(void)
{
long more;

    counted += chunk;
    gatherCounts();
    more = machine.keyword[KEY_STLIMIT] - counted;
    if( more <= 0 )
    {
        machine.left = 0;
        chunk = 0;
        stopRun(STATEMENT_LIMIT);
    }
#ifdef __c1__
    if( getSenseSwitch(STOP_SWITCH) )
    {
        exit(1);
    }
#endif
    chunk = (more < CHUNK)? (int)more: CHUNK;
    if( machine.tracing )
    {
        // &STCOUNT may have a trace.
        chunk = 1;
    }
    machine.left = chunk - 1;
}

// Changes a value on the stack to the two words of the place it names.
// Returns NULL_STRING or an error.
// It allocates.
word
toPlace(word *valueP)
{
const word *blockP;
word name;

    if( IS_BLOCK(*valueP) )
    {
        blockP = BLOCK(*valueP);
        if( (*blockP >= OTHER) && (blockP[OTHER_TYPE] == PLACE_NAME) )
        {
            valueP[1] = blockP[PLACE_OFFSET];
            valueP[0] = blockP[PLACE_BLOCK];
            return( NULL_STRING );
        }
    }
    name = nameOf(valueP);
    if( IS_VALUE(name) )
    {
        valueP[0] = name;
        valueP[1] = SMALL(NAME_VALUE);
        return( NULL_STRING );
    }
    return( name );
}

// Returns the value in a place, FAILURE when it has input and there is no more, or an error.
// It allocates.
static word
placeValue(const word *placeP)
{
const word *blockP;

    if( IS_INTEGER(placeP[0]) )
    {
        return( keywordValue(NUMBER(placeP[0])) );
    }
    blockP = BLOCK(placeP[0]);
    if( MAY_CONNECT(*blockP) )
    {
        return( readPlace(placeP[0], placeP[1]) );
    }
    return( blockP[NUMBER(placeP[1])] );
}

// Puts a value in a place, all three words on the stack.
// Returns NULL_STRING, WANT_TRACE or an error.
word
storePlace(const word *placeP)
{
const word *blockP;

    if( IS_INTEGER(placeP[0]) )
    {
        return( setKeyword(NUMBER(placeP[0]), placeP[2]) );
    }
    blockP = BLOCK(placeP[0]);
    if( MAY_CONNECT(*blockP) )
    {
        return( writePlace(placeP[0], placeP[1], placeP[2]) );
    }
    store(placeP[0], NUMBER(placeP[1]), placeP[2]);
    return( NULL_STRING );
}

// Returns the value that names a place.
// It allocates.
static word
placeName(const word *placeP)
{
word *blockP;
word block;

    if( !IS_INTEGER(placeP[0]) && (*BLOCK(placeP[0]) < STRING) )
    {
        return( placeP[0] );
    }
    block = allocate(OTHER | PLACE_LENGTH);
    blockP = BLOCK(block);
    blockP[OTHER_TYPE] = PLACE_NAME;
    blockP[PLACE_BLOCK] = placeP[0];
    blockP[PLACE_OFFSET] = placeP[1];
    return( block );
}

// Returns 1 when code makes the name that . or $ or @ assigns to, and then does that.
static int
isTarget(const word *codeP)
{
    return( (codeP[0] == DO(OP_MAKENAME)) && ((codeP[1] & FORM) == OPERATION)
            && TAKES_NAME(codeP[1] & ENTRY) );
}

// Returns 1 when the match before a place in the code is to give what it matched.
// The operation is then ? or another name of that.
static int
isScan(const word *codeP)
{
    return( (codeP[-1] != DO(OP_MATCH)) && (codeP[-1] != DO(OP_MATCHKEEP)) );
}

// Runs the program from the place the compiler left, until it ends.
void
run(void)
{
const word *pcP;                // the next word of the code
const word *failP;              // where to go when the statement fails, or NULL in a goto
word *spP;                      // the next free word of the stack
word *baseP;                    // the bottom of the statement's part of it
word *blockP;
word *namesP;
word running;                   // the block pcP is in
word operation;
word value;
word other;
int number;
int count;
int action;
int scanning;                   // 1 when a match is to give what it matched
int applied;                    // the arguments of what APPLY calls, when they are MANY, or see VALUED

    running = machine.root[RUNNING];
    pcP = BLOCK(running) + machine.start;
    failP = NULL;
    spP = machine.topP;
    baseP = spP;
    applied = 0;
    machine.statement = SMALL(0);
    machine.lastStatement = SMALL(0);

    for( ;; )
    {
        operation = *pcP;
        pcP++;
        if( ((operation & INTEGER) != 0) || (operation == NULL_STRING) )
        {
            *spP = operation;
            spP++;
            continue;
        }
        if( (operation & OPERATION) == 0 )
        {
            blockP = BLOCK(operation);
            if( *blockP < FLAGGED )
            {
                *spP = blockP[NAME_VALUE];
                spP++;
                continue;
            }
            if( *blockP >= STRING )
            {
                *spP = operation;
                spP++;
                continue;
            }
            machine.topP = spP;
            value = readPlace(operation, SMALL(NAME_VALUE));
        }
        else
        {
            // APPLY and RENAMED come back here with the operation of what they are to call.
again:
            action = machine.operation[operation & ENTRY];
            // A case that has a value, or none, leaves it in value and breaks.
            // One that has taken care of everything continues.
            switch( action )
            {
            case OP_START:
                machine.lastStatement = machine.statement;
                machine.statement = *pcP;
                pcP++;
                failP = pcP + DISTANCE(*pcP);
                pcP++;
                spP = baseP;
                if( --machine.left < 0 )
                {
                    countMore();
                    if( machine.tracing )
                    {
                        value = traceKeyword(KEY_STCOUNT);
                        number = TRACED_VALUE;
                        goto traced;
                    }
                }
                continue;

            case OP_NAME:
                *spP = *pcP;
                spP++;
                pcP++;
                continue;

            case OP_PLACE:
                *spP = *pcP;
                spP++;
                pcP++;
                *spP = SMALL(NAME_VALUE);
                spP++;
                continue;

            case OP_ASSIGN:
                other = *pcP;
                pcP++;
                spP--;
                value = *spP;
                blockP = BLOCK(other);
                if( *blockP < FLAGGED )
                {
                    GIVE_NAME(other, blockP, value);
                    continue;
                }
                value = writePlace(other, SMALL(NAME_VALUE), value);
                break;

            case OP_STORE:
                spP -= 3;
                value = storePlace(spP);
                break;

            case OP_REPLACEKEEP:
                machine.topP = spP;
                value = replaceMatched(spP - 4);
                spP -= 3;
                if( !IS_VALUE(value) )
                {
                    break;
                }
                spP[-1] = value;
                // Falls through.
            case OP_STOREKEEP:
                machine.topP = spP;
                value = storePlace(spP - 3);
                if( value == WANT_TRACE )
                {
                    number = TRACED_KEPT;
                    goto traced;
                }
                if( !IS_VALUE(value) )
                {
                    break;
                }
kept:
                spP -= 3;
                value = spP[2];
                if( IS_INTEGER(spP[0]) )
                {
                    // A keyword has the integer of what it was given.
                    value = keywordValue(NUMBER(spP[0]));
                }
                break;

            case OP_VALUEOF:
                machine.topP = spP;
                value = placeValue(spP - 2);
                break;

            case OP_MAKENAME:
                machine.topP = spP;
                value = placeName(spP - 2);
                spP -= 2;
                break;

            case OP_NOPLACE:
                if( *pcP == DO(OP_ENDEXPRESSION) )
                {
                    // An expression can give either, and what is wanted is known at its end.
                    continue;
                }
                if( isTarget(pcP) )
                {
                    if( machine.operation[pcP[1] & ENTRY] == OP_RENAMED )
                    {
                        // The function given to the operator takes any value.
                        applied = VALUED;
                        pcP++;
                        continue;
                    }
                    if( IS_EXPRESSION(spP[-1]) )
                    {
                        // A function can give the expression that names what is assigned to.
                        pcP++;
                        continue;
                    }
                }
                value = (*pcP == DO(OP_GOTONAME))? ERROR(BAD_GOTO): NOT_A_NAME;
                break;

            case OP_MATCH:
            case OP_MATCHKEEP:
            case OP_SCAN:
                scanning = isScan(pcP);
                machine.topP = spP;
                value = startMatch();
matched:
                spP = machine.topP;
                if( (value == WANT_VALUE) || (value == WANT_NAME) )
                {
                    // The match goes on when the expression has been run.
                    spP--;
                    other = *spP;
                    number = (value == WANT_NAME)? MATCH_NAME: MATCH_VALUE;
                    goto inner;
                }
                if( value == WANT_TRACE )
                {
                    number = TRACED_MATCH;
                    goto traced;
                }
                if( !IS_VALUE(value) )
                {
                    break;
                }
                if( scanning )
                {
                    spP -= 3;
                    value = cutText(spP, NUMBER(spP[1]), NUMBER(spP[2]) - NUMBER(spP[1]));
                    break;
                }
                // What a match leaves is already on the stack.
                spP--;
                value = *spP;
                break;

            case OP_EVAL:
                if( (operation & COUNT_FIELD) != ONE_ARGUMENT )
                {
                    stopRun(WRONG_COUNT);
                }
                machine.topP = spP;
                value = toExpression(spP - 1);
                spP--;
                if( !IS_EXPRESSION(value) )
                {
                    break;
                }
                if( (machine.historyP - spP) < (INNER + DEPTH + DEPTH) )
                {
                    stopRun(STACK_OVERFLOW);
                }
                other = value;
                number = ((operation & PLACE_WANTED) != 0)? EVAL_PLACE: EVAL_VALUE;
inner:
                // Runs the expression in other, for what number says.
                // One match can run any number of them, more than a short count holds.
                if( machine.arithmetic > LARGEST_SMALL )
                {
                    gatherCounts();
                }
                blockP = BLOCK(running);
                spP[INNER_CODE] = machine.root[RUNNING];
                spP[INNER_NEXT] = SMALL((int)(pcP - blockP));
                spP[INNER_FAIL] = SMALL((failP == NULL)? 0: (int)(failP - blockP));
                spP[INNER_BASE] = SMALL((int)(baseP - machine.stackP));
                spP[INNER_WANTED] = SMALL(number);
                spP += INNER;
                baseP = spP;
                running = other;
                machine.root[RUNNING] = running;
                blockP = BLOCK(running);
                pcP = blockP + CODE_START;
                // The last word is ENDEXPRESSION, which finds no value when it is reached this way.
                failP = blockP + (int)(*blockP & LENGTH) + (BLOCK_DATA - 1);
                continue;

            case OP_ENDEXPRESSION:
                count = (int)(spP - baseP);
                machine.topP = spP;
                spP = baseP - INNER;
                action = PLAIN(spP[INNER_WANTED]);
                value = FAILURE;
                other = 0;
                if( count == 1 )
                {
                    value = (action == MATCH_NAME)? NOT_A_NAME: *baseP;
                }
                else if( (count != 0) && (action == EVAL_PLACE) )
                {
                    value = baseP[0];
                    other = baseP[1];
                }
                else if( (count != 0) && (action < FIRST_TRACED) )
                {
                    value = (action == MATCH_NAME)? placeName(baseP): placeValue(baseP);
                }
                running = spP[INNER_CODE];
                machine.root[RUNNING] = running;
                blockP = BLOCK(running);
                pcP = blockP + NUMBER(spP[INNER_NEXT]);
                number = NUMBER(spP[INNER_FAIL]);
                failP = (number == 0)? NULL: (blockP + number);
                baseP = machine.stackP + NUMBER(spP[INNER_BASE]);
                if( action >= FIRST_TRACED )
                {
                    spP -= SAVED_BY_TRACE;
                    resumeTraces(spP);
                    number = action;
                    goto resumed;
                }
                if( action >= EVAL_VALUE )
                {
                    if( other != 0 )
                    {
                        // This is a place, so NOPLACE is skipped.
                        *spP = value;
                        spP++;
                        value = other;
                        pcP++;
                    }
                    break;
                }
                scanning = isScan(pcP);
                machine.topP = spP;
                value = match(value);
                goto matched;

            case OP_REPLACEMENT:
                machine.topP = spP;
                value = replaceMatched(spP - 4);
                spP -= 6;
                if( IS_VALUE(value) )
                {
                    spP[2] = value;
                    value = storePlace(spP);
                }
                break;

            case OP_JUMP:
                pcP += DISTANCE(*pcP);
                continue;

            case OP_GOING:
                failP = NULL;
                continue;

            case OP_GOTONAME:
                pcP = spP - 2;
                if( IS_INTEGER(*pcP) || (*BLOCK(*pcP) >= STRING) )
                {
                    stopRun(BAD_GOTO);
                }
                // The name on the stack is used in place of the code's.
                // Falls through.
            case OP_GOTO:
                if( machine.tracing )
                {
                    *spP = *pcP;
                    pcP = BLOCK(running);
                    value = traceLabel(*spP);
                    spP++;
                    number = TRACED_LABEL;
                    goto traced;
                }
transfer:
                blockP = BLOCK(*pcP);
                if( blockP[NAME_CODE] == 0 )
                {
                    stopRun(BAD_GOTO);
                }
                running = blockP[NAME_CODE];
                machine.root[RUNNING] = running;
                pcP = BLOCK(running) + NUMBER(blockP[NAME_OFFSET]);
                continue;

            case OP_GOTOCODE:
            case OP_NEXT:
                other = (operation == DO(OP_NEXT))? *pcP: spP[-1];
                if( !IS_BLOCK(other) || ((*BLOCK(other) & KIND) != CODE)
                    || (BLOCK(other)[CODE_TYPE] != PROGRAM_CODE) )
                {
                    stopRun(BAD_GOTO);
                }
                running = other;
                machine.root[RUNNING] = running;
                pcP = BLOCK(running) + CODE_START;
                continue;

            case OP_CATCH:
                *spP++ = SMALL((int)(baseP - machine.stackP));
                *spP++ = SMALL((failP == NULL)? 0: (int)(failP - BLOCK(running)));
                baseP = spP;
                failP = pcP + DISTANCE(*pcP);
                pcP++;
                continue;

            case OP_NEGATE:
            case OP_CAUGHT:
            case OP_CHOSEN:
            case OP_PASSED:
                // The first and the third are reached when the operand succeeds, and the others when it fails.
                value = spP[-1];
                spP = baseP - 2;
                number = NUMBER(spP[1]);
                failP = (number == 0)? NULL: (BLOCK(running) + number);
                baseP = machine.stackP + NUMBER(spP[0]);
                if( action == OP_PASSED )
                {
                    continue;
                }
                if( action != OP_CHOSEN )
                {
                    value = (action == OP_NEGATE)? FAILURE: NULL_STRING;
                }
                break;

            case OP_ERROR:
                stopRun(BAD_STATEMENT);
                continue;

            case OP_END:
                endRun();
                return;

            case OP_DEFINED:
                count = (int)((operation & COUNT_FIELD) >> COUNT_SHIFT);
                if( count == MANY )
                {
                    count = (applied != 0)? applied: NUMBER(*pcP++);
                    applied = 0;
                }
                other = machine.definition[operation & ENTRY];
                blockP = BLOCK(other);
                if( BLOCK(blockP[DEFINITION_LABEL])[NAME_CODE] == 0 )
                {
                    value = NO_ENTRY_LABEL;
                    break;
                }
                number = NUMBER(blockP[DEFINITION_FORMALS]);
                if( count > number )
                {
                    spP -= count - number;
                    count = number;
                }
                number += NUMBER(blockP[DEFINITION_LOCALS]);
                if( (machine.historyP - spP) < (number + FRAME + DEPTH + DEPTH) )
                {
                    stopRun(STACK_OVERFLOW);
                }
                for( ; count <= number; count++ )
                {
                    *spP = NULL_STRING;
                    spP++;
                }

                // Each name changes values with its word on the stack, the function's name first.
                namesP = blockP + DEFINITION_NAME;
                blockP = BLOCK(*namesP);
                spP[-1] = blockP[NAME_VALUE];
                blockP[NAME_VALUE] = NULL_STRING;
                spP -= number + 1;
                while( --number >= 0 )
                {
                    namesP++;
                    blockP = BLOCK(*namesP);
                    value = *spP;
                    *spP = blockP[NAME_VALUE];
                    spP++;
                    GIVE_NAME(*namesP, blockP, value);
                }
                spP++;

                blockP = BLOCK(running);
                spP[FRAME_CODE] = running;
                spP[FRAME_NEXT] = SMALL((int)(pcP - blockP));
                spP[FRAME_FAIL] = SMALL((failP == NULL)? 0: (int)(failP - blockP));
                spP[FRAME_BASE] = SMALL((int)(baseP - machine.stackP));
                spP[FRAME_STATEMENT] = machine.statement;
                spP[FRAME_OPERATION] = operation;
                spP[FRAME_DEFINITION] = other;
                spP += FRAME;
                baseP = spP;

                blockP = BLOCK(BLOCK(other)[DEFINITION_LABEL]);
                running = blockP[NAME_CODE];
                machine.root[RUNNING] = running;
                pcP = BLOCK(running) + NUMBER(blockP[NAME_OFFSET]);
                if( machine.tracing )
                {
                    // The failure address is in the caller's code, and a frame of this one's cannot hold it.
                    failP = NULL;
                    value = traceFunction(TRACE_CALL, other);
                    number = TRACED_CALL;
                    goto traced;
                }
                machine.level++;
                continue;

            case OP_RETURN:
            case OP_FRETURN:
            case OP_NRETURN:
                if( machine.level == 0 )
                {
                    stopRun(RETURN_FROM_ZERO);
                }
                machine.root[RETURN_TYPE] = *pcP;
                if( machine.tracing )
                {
                    failP = NULL;
                    value = traceFunction(TRACE_RETURN, baseP[FRAME_DEFINITION - FRAME]);
                    number = TRACED_RETURN;
                    goto traced;
                }
                machine.level--;
leaving:
                spP = baseP - FRAME;

                running = spP[FRAME_CODE];
                machine.root[RUNNING] = running;
                blockP = BLOCK(running);
                pcP = blockP + NUMBER(spP[FRAME_NEXT]);
                number = NUMBER(spP[FRAME_FAIL]);
                failP = (number == 0)? NULL: (blockP + number);
                baseP = machine.stackP + NUMBER(spP[FRAME_BASE]);
                machine.statement = spP[FRAME_STATEMENT];

                // The names get their old values back in the reverse order, so that one which is
                // there twice ends with its first.
                // One of these made since the last collection was noted when the name first had it.
                blockP = BLOCK(spP[FRAME_DEFINITION]);
                count = NUMBER(blockP[DEFINITION_FORMALS]) + NUMBER(blockP[DEFINITION_LOCALS]);
                operation = spP[FRAME_OPERATION];
                namesP = blockP + DEFINITION_NAME;
                value = BLOCK(*namesP)[NAME_VALUE];
                namesP += count;
                spP--;
                other = *spP;
                while( --count >= 0 )
                {
                    spP--;
                    BLOCK(*namesP)[NAME_VALUE] = *spP;
                    namesP--;
                }
                BLOCK(*namesP)[NAME_VALUE] = other;

                if( action == OP_RETURN )
                {
                    break;
                }
                if( action == OP_FRETURN )
                {
                    value = FAILURE;
                    break;
                }
                *spP = value;
                machine.topP = spP + 1;
                value = toPlace(spP);
                if( !IS_VALUE(value) )
                {
                    // SIL also gives this error for a value of another type.
                    value = NULL_NAME;
                    break;
                }
placed:
                // The two words of a place are at spP.
                if( (operation & PLACE_WANTED) != 0 )
                {
                    spP++;
                    value = *spP;
                    pcP++;
                    break;
                }
                machine.topP = spP + 2;
                value = placeValue(spP);
                break;

            case OP_ITEM:
            case OP_FIELD:
            case OP_OBJECT:
                count = (int)((operation & COUNT_FIELD) >> COUNT_SHIFT);
                if( count == MANY )
                {
                    count = (applied != 0)? applied: NUMBER(*pcP++);
                    applied = 0;
                }
                machine.topP = spP;
                spP -= count;
                number = (int)(operation & ENTRY);
                if( action == OP_OBJECT )
                {
                    value = makeObject(spP, count, number);
                    break;
                }
                value = (action == OP_ITEM)? itemPlace(spP, count): fieldPlace(spP, count, number);
                if( !IS_VALUE(value) )
                {
                    break;
                }
                if( ((operation & PLACE_WANTED) != 0) || IS_INTEGER(*spP)
                    || ((machine.placed != 0) && (*BLOCK(*spP) >= ARRAY)) )
                {
                    goto placed;
                }
                // The variable that VALUE names is not read from the input.
                value = BLOCK(spP[0])[PLAIN(spP[1])];
                break;

            case OP_KEYWORD:
            case OP_KEYNAMED:
                if( action == OP_KEYWORD )
                {
                    number = NUMBER(*pcP);
                    pcP++;
                }
                else
                {
                    machine.topP = spP;
                    value = nameOf(spP - 1);
                    spP--;
                    if( !IS_VALUE(value) )
                    {
                        break;
                    }
                    number = findKeyword(value);
                }
                // The place of one that cannot be changed is an error, which NOPLACE finds.
                if( ((operation & PLACE_WANTED) != 0) && (number < FIRST_PROTECTED) )
                {
                    *spP = SMALL(number);
                    spP++;
                    value = SMALL(0);
                    pcP++;
                    break;
                }
                machine.topP = spP;
                value = keywordValue(number);
                break;

            case OP_ADD:
            case OP_SUBTRACT:
                other = spP[-1];
                value = spP[-2];
                if( (other & value & INTEGER) != 0 )
                {
                    number = NUMBER(other);
                    if( action == OP_SUBTRACT )
                    {
                        number = -number;
                    }
                    number += NUMBER(value);
                    if( (number <= LARGEST_SMALL) && (number >= -LARGEST_SMALL) )
                    {
                        spP--;
                        spP[-1] = SMALL(number);
                        machine.arithmetic++;
                        continue;
                    }
                }
                machine.topP = spP;
                value = arithmetic((action == OP_ADD)? ADD: SUBTRACT, value, other);
                spP -= 2;
                break;

            case OP_MULTIPLY:
            case OP_DIVIDE:
            case OP_POWER:
                machine.topP = spP;
                value = arithmetic((action == OP_MULTIPLY)? MULTIPLY: ((action == OP_DIVIDE)? DIVIDE: POWER),
                                   spP[-2], spP[-1]);
                spP -= 2;
                break;

            case OP_JOIN:
                machine.topP = spP;
                value = joinValues(spP - 2);
                spP -= 2;
                break;

            case OP_OR:
            case OP_NAMING:
            case OP_NAMENOW:
            case OP_CURSOR:
                count = (action == OP_CURSOR)? 1: 2;
                machine.topP = spP;
                value = makePattern(action, spP - count);
                spP -= count;
                break;

            case OP_PLUS:
            case OP_MINUS:
                machine.topP = spP;
                value = arithmetic((action == OP_PLUS)? ADD: SUBTRACT, SMALL(0), spP[-1]);
                spP--;
                break;

            case OP_INDIRECT:
                machine.topP = spP;
                value = toPlace(spP - 1);
                if( !IS_VALUE(value) )
                {
                    break;
                }
                spP--;
                goto placed;

            case OP_QUERY:
                spP[-1] = NULL_STRING;
                continue;

            case OP_APPLY:
                count = (int)((operation & COUNT_FIELD) >> COUNT_SHIFT);
                if( count == MANY )
                {
                    count = NUMBER(*pcP);
                    pcP++;
                }
                if( count < 2 )
                {
                    stopRun(WRONG_COUNT);
                }
                machine.topP = spP;
                value = nameOf(spP - count);
                if( !IS_VALUE(value) )
                {
                    break;
                }
                other = BLOCK(value)[NAME_FUNCTION];
                if( other == 0 )
                {
                    value = UNDEFINED_FUNCTION;
                    break;
                }
                // The arguments move down over the function's name.
                for( number = 1 - count; number < 0; number++ )
                {
                    spP[number - 1] = spP[number];
                }
                spP--;
                count--;
                if( count >= MANY )
                {
                    applied = count;
                    count = MANY;
                }
                operation = CALL(PLAIN(other), count) | (operation & PLACE_WANTED);
moved:
                // A collection may have moved the code.
                if( machine.root[RUNNING] != running )
                {
                    value = machine.root[RUNNING];
                    pcP = BLOCK(value) + (pcP - BLOCK(running));
                    if( failP != NULL )
                    {
                        failP = BLOCK(value) + (failP - BLOCK(running));
                    }
                    running = value;
                }
                goto again;

            case OP_RENAMED:
                // The entry behind this one has the meaning, but this one's operands may not fit it.
                number = PLAIN(machine.definition[operation & ENTRY]);
                action = machine.operation[number];
                if( (action >= FIRST_BINARY) && (action < FIRST_FUNCTION)
                    && ((operation & COUNT_FIELD) != ((action < FIRST_UNARY)? TWO_ARGUMENTS: ONE_ARGUMENT)) )
                {
                    stopRun(WRONG_COUNT);
                }
                if( TAKES_NAME(operation & ENTRY) && (applied != VALUED) && !IS_EXPRESSION(spP[-1]) )
                {
                    // The last operand was compiled as a name, and its value is wanted.
                    machine.topP = spP;
                    value = toPlace(spP - 1);
                    if( IS_VALUE(value) )
                    {
                        machine.topP = spP + 1;
                        value = placeValue(spP - 1);
                    }
                    if( !IS_VALUE(value) )
                    {
                        break;
                    }
                    spP[-1] = value;
                }
                applied = (applied == VALUED)? 0: applied;
                operation = (operation & ~(word)ENTRY) | (word)number;
                goto moved;

            case OP_SIZE:
                // This is the common case, and callFunction has the others.
                other = spP[-1];
                if( IS_BLOCK(other) && ((*BLOCK(other) & KIND) == STRING)
                    && ((operation & COUNT_FIELD) == ONE_ARGUMENT) )
                {
                    spP[-1] = SMALL((int)(*BLOCK(other) & LENGTH));
                    continue;
                }
                goto function;

            case OP_EQ:
            case OP_NE:
            case OP_LT:
            case OP_LE:
            case OP_GT:
            case OP_GE:
                // With one argument, which only APPLY can give, there may be nothing under it.
                other = spP[-1];
                value = ((operation & COUNT_FIELD) == TWO_ARGUMENTS)? spP[-2]: NULL_STRING;
                if( (other & value & INTEGER) != 0 )
                {
                    spP -= 2;
                    number = NUMBER(value) - NUMBER(other);
                    switch( action )
                    {
                    case OP_EQ:
                        number = (number == 0);
                        break;
                    case OP_NE:
                        number = (number != 0);
                        break;
                    case OP_LT:
                        number = (number < 0);
                        break;
                    case OP_LE:
                        number = (number <= 0);
                        break;
                    case OP_GT:
                        number = (number > 0);
                        break;
                    default:
                        number = (number >= 0);
                        break;
                    }
                    if( number )
                    {
                        *spP = NULL_STRING;
                        spP++;
                        continue;
                    }
                    value = FAILURE;
                    break;
                }
                // Falls through.
            default:
function:
                if( action < FIRST_FUNCTION )
                {
                    value = UNDEFINED_FUNCTION;
                    break;
                }
                count = (int)((operation & COUNT_FIELD) >> COUNT_SHIFT);
                if( count == MANY )
                {
                    count = (applied != 0)? applied: NUMBER(*pcP++);
                    applied = 0;
                }
                // The compiler has added the nulls a call lacks, but not to one by APPLY.
                if( count != (int)argumentCount[action - FIRST_FUNCTION] )
                {
                    stopRun(WRONG_COUNT);
                }
                machine.topP = spP;
                value = callFunction(action, spP - count);
                spP -= count;
                break;

traced:
                // Something may have been traced, and number says what is next.
                if( value == WANT_TRACE )
                {
                    if( (machine.historyP - spP) < (SAVED_BY_TRACE + INNER + DEPTH + DEPTH) )
                    {
                        stopRun(STACK_OVERFLOW);
                    }
                    machine.topP = spP;
                    suspendTraces();
                    spP = machine.topP;
                    other = machine.root[TRACE_CALL_CODE];
                    goto inner;
                }
resumed:
                switch( number )
                {
                case TRACED_CALL:
                    machine.level++;
                    value = traceKeyword(KEY_FNCLEVEL);
                    number = TRACED_VALUE;
                    goto traced;
                case TRACED_RETURN:
                    // A trace function has changed &RTNTYPE by its own return.
                    machine.root[RETURN_TYPE] = *pcP;
                    machine.level--;
                    value = traceKeyword(KEY_FNCLEVEL);
                    number = TRACED_LEVEL;
                    goto traced;
                case TRACED_LEVEL:
                    machine.root[RETURN_TYPE] = *pcP;
                    action = machine.operation[pcP[-1] & ENTRY];
                    goto leaving;
                case TRACED_LABEL:
                    spP--;
                    pcP = spP;
                    goto transfer;
                case TRACED_MATCH:
                    scanning = isScan(pcP);
                    machine.topP = spP;
                    value = match(NULL_STRING);
                    goto matched;
                case TRACED_KEPT:
                    goto kept;
                default:
                    value = (number == TRACED_ERROR)? FAILURE: NULL_STRING;
                    break;
                }
                break;
            }
        }

        if( machine.root[RUNNING] != running )
        {
            // A collection moved the code.
            other = machine.root[RUNNING];
            pcP = BLOCK(other) + (pcP - BLOCK(running));
            if( failP != NULL )
            {
                failP = BLOCK(other) + (failP - BLOCK(running));
            }
            running = other;
        }
        if( IS_VALUE(value) )
        {
            *spP = value;
            spP++;
            continue;
        }
        if( value != FAILURE )
        {
            number = TRACED_VALUE;
            if( value != WANT_TRACE )
            {
                value = raiseError((int)(value & ENTRY));
                number = TRACED_ERROR;
            }
            if( value == WANT_TRACE )
            {
                goto traced;
            }
        }
        if( failP == NULL )
        {
            stopRun(FAILURE_IN_GOTO);
        }
        spP = baseP;
        pcP = failP;
        if( (*pcP != DO(OP_CAUGHT)) && (*pcP != DO(OP_PASSED)) && (*pcP != DO(OP_ENDEXPRESSION)) )
        {
            failures++;
            if( machine.tracing )
            {
                value = traceKeyword(KEY_STFCOUNT);
                number = TRACED_VALUE;
                goto traced;
            }
        }
    }
}
