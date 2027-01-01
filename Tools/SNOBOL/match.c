// match.c - matches a subject and a pattern, and makes the new value of a replacement.
//
// The method is that of version 3.11 step by step, since what quickscan answers depends on its steps.
// Each part is named here by its procedure in the published source, SIL.
//
// A match goes from node to node, and each node that matches moves the cursor.
// What to do when a later node fails is on the history, which grows down from the end of the stack.
// The rest of the stack holds the match's frame, and above it what SIL has on its other stack.
// These are the starts of what is being named, the starts of the turns of ARBNO, and the outer
// patterns while one from an expression is matched.
//
// An expression in a pattern is code that run() must run, and it can start other matches.
// To allow that, match() saves its place in the frame, puts the expression on the stack and returns.
// It is called again with the value.
//
// Quickscan does not try what cannot match for want of characters.
// For that it must know whether each failure was for length alone, which is LENFCL in SIL.
// Here it is the flag SHORT, in a variable and in each entry of the history.
//
// SIL also makes this test inside the procedures of BAL, SPAN, ANY, NOTANY, RTAB and STAR.
// Those tests are left out, since the test at the node that follows, or at the first one inside, finds the
// same failure and does the same.
#include "snobol.h"

// The words of a frame, as offsets from it.
// The first two are the operands of the match, and hold the start and the end once it has matched.
enum matchFrame
{
    M_SUBJECT, M_PATTERN,
    M_CURRENT,                  // the pattern being matched, which can be one from an expression
    M_LAST,                     // the last place where the match can start
    M_BOTTOM,                   // how much history there was before this match
    M_OUTER,                    // the frame of the match this one is inside
    M_NODE, M_CURSOR,
    M_MOST,                     // the greatest cursor allowed
    M_SHORT,
    M_NAMES,                    // the last entry of the history that names something, or 0
    M_DEPTH,                    // how many patterns from expressions the current one is in
    M_WAY,                      // what match() was doing
    M_TARGET,                   // what is assigned to, while something allocates
    MATCH_FRAME
};

enum way
{
    BEGINNING, AT_NODE, NAMING,
    // These wait for a trace function of the program's.
    ASSIGNED,                   // at a node, when $ or @ has assigned
    NAMED,                      // after the match, when . has
    WRONG                       // at a node that had an error
};

// The first word of an entry of the history is a node with these flags, and the second is a cursor.
// With RETRY the node has matched, and the entry is what it does when a later one fails.
// Some of these have more words after the second.
// Node 0 with RETRY is the start of a match or of a pattern from an expression.
#define RETRY 0200000u
#define SHORT 0100000u
#define ENTRY_NODE 0077777u

#define SPARE (DEPTH + 20)      // the words left between the two ends of the stack

#define CHARACTERS 256
#define FIRST_CHARACTER 0777000u

static struct text subject;
static struct text object;
static int frame;               // the present match's frame, counted from the start of the stack
// Each of the last sets has a bit in the words of its characters, and setBit is the present one's.
// These are words since a match looks at one for each character it passes.
static word member[CHARACTERS];
static word setBit;
static int nextSet;             // the one to give up for another

// Puts a bit in the words of a text's characters, or takes it out.
static void
markSet(const struct text *textP, word bit, int add)
{
const word *wordP;
word *memberP;
word pair;
int at;

    wordP = textP->charsP;
    for( at = 0; at < textP->length; at++ )
    {
        pair = *wordP;
        if( (at & 1) != 0 )
        {
            wordP++;
        }
        else
        {
            pair >>= 9;
        }
        memberP = &member[pair & 0377];
        *memberP = add? (*memberP | bit): (*memberP & ~bit);
    }
}

// Makes the characters of a value the present set.
// Returns 1, or 0 when the value has no characters.
static int
makeSet(word value)
{
word *setP;
word bit;

    // A pattern used again has the same string.
    bit = 1;
    for( setP = &machine.root[CHARACTER_SET]; setP != &machine.root[LAST_SET + 1]; setP++ )
    {
        if( *setP == value )
        {
            setBit = bit;
            return( 1 );
        }
        bit <<= 1;
    }
    if( !textOf(value, &object) )
    {
        return( 0 );
    }
    setP = &machine.root[CHARACTER_SET + nextSet];
    setBit = (word)1 << nextSet;
    nextSet = (nextSet + 1) & (SETS - 1);
    // The table is emptied of the old set by that set's characters.
    textOf(*setP, &object);
    markSet(&object, setBit, 0);
    *setP = value;
    textOf(value, &object);
    markSet(&object, setBit, 1);
    return( 1 );
}

// Goes past the characters of the subject that are in the set, or those that are not.
// Returns the first place where that ends, or the limit.
static int
passSet(int at, int limit, int inside)
{
const word *wordP;
word pair;

    wordP = subject.charsP + (at >> 1);
    for( ; at < limit; at++ )
    {
        pair = *wordP;
        if( (at & 1) != 0 )
        {
            wordP++;
        }
        else
        {
            pair >>= 9;
        }
        if( ((member[pair & 0377] & setBit) != 0) != inside )
        {
            break;
        }
    }
    return( at );
}

// Goes past the shortest part of the subject whose parentheses balance.
// Returns the place after it, or -1 when there is none before the limit.
static int
passBalanced(int at, int limit)
{
word character;
int open;

    open = 0;
    while( at < limit )
    {
        character = subject.charsP[at >> 1];
        character = ((at & 1) != 0)? (character & LOW): (character >> 9);
        at++;
        if( character == '(' )
        {
            open++;
        }
        else if( character == ')' )
        {
            open--;
        }
        if( open <= 0 )
        {
            return( (open == 0)? at: -1 );
        }
    }
    return( -1 );
}

// Assigns a value to the name of a variable, or to what names a keyword, an item or a field.
// Returns NULL_STRING, WANT_TRACE or an error.
static word
assign(word target, word value)
{
static word place[3];

    // A name is found without allocating.
    place[0] = target;
    toPlace(place);
    place[2] = value;
    return( storePlace(place) );
}

// Leaves the subject on the stack, with the start and the end of what matched after it.
static word
matched(word *frameP, int from, int to)
{
    frameP[1] = SMALL(from);
    frameP[2] = SMALL(to);
    machine.topP = frameP + 3;
    return( NULL_STRING );
}

// Matches the subject and the pattern that are the last two values on the stack.
// Returns what match does.
// It allocates.
word
startMatch(void)
{
word *frameP;
word pattern;
int anchored;
int last;
int at;

    machine.matches++;
    frameP = machine.topP - 2;
again:
    pattern = frameP[M_PATTERN];
    if( !textOf(frameP[M_SUBJECT], &subject) )
    {
        if( realToString(frameP + M_SUBJECT) )
        {
            goto again;
        }
        return( ILLEGAL_TYPE );
    }
    anchored = (machine.keyword[KEY_ANCHOR] != 0);
    if( textOf(pattern, &object) )
    {
        // A string is only looked for.
        at = -1;
        if( !anchored )
        {
            at = findText(&subject, &object);
        }
        else if( (object.length <= subject.length) && hasText(&subject, 0, &object) )
        {
            at = 0;
        }
        return( (at < 0)? FAILURE: matched(frameP, at, at + object.length) );
    }
    if( IS_EXPRESSION(pattern) )
    {
        // An expression by itself is a pattern of one node.
        pattern = expressionPattern(frameP + M_PATTERN);
        frameP[M_PATTERN] = pattern;
        // The subject may have moved, but match() reads it again when it has the expression's value.
    }
    if( (*BLOCK(pattern) & KIND) != PATTERN )
    {
        if( realToString(frameP + M_PATTERN) )
        {
            goto again;
        }
        return( ILLEGAL_TYPE );
    }

    // This is SCNR.
    last = subject.length;
    if( machine.keyword[KEY_FULLSCAN] == 0 )
    {
        last -= leastLength(pattern);
        if( last < 0 )
        {
            return( FAILURE );
        }
    }
    if( anchored )
    {
        last = 0;
    }
    if( (machine.historyP - machine.topP) < (MATCH_FRAME + SPARE) )
    {
        return( ERROR(FULL_HISTORY) );
    }
    frameP[M_CURRENT] = pattern;
    frameP[M_LAST] = SMALL(last);
    frameP[M_BOTTOM] = SMALL((int)(machine.stackEndP - machine.historyP));
    frameP[M_OUTER] = SMALL(frame);
    // What match() keeps in variables is put here only when it stops for an expression.
    frameP[M_NODE] = SMALL(0);
    frameP[M_CURSOR] = SMALL(0);
    frameP[M_MOST] = SMALL(0);
    frameP[M_SHORT] = SMALL(0);
    frameP[M_NAMES] = SMALL(0);
    frameP[M_DEPTH] = SMALL(0);
    frameP[M_WAY] = SMALL(BEGINNING);
    frameP[M_TARGET] = NULL_STRING;
    machine.topP = frameP + MATCH_FRAME;
    machine.historyP -= 2;
    machine.historyP[1] = SMALL(0);
    machine.historyP[0] = INTEGER | RETRY | SHORT;
    frame = (int)(frameP - machine.stackP);
    return( match(NULL_STRING) );
}

// Goes on with the match whose frame is the last one, given the value of the expression it wanted.
// Returns NULL_STRING when it has matched, FAILURE, an error of the statement's, WANT_VALUE, WANT_NAME
// or WANT_TRACE.
// Notes:
// - The value given can be FAILURE or an error.
// - With WANT_VALUE or WANT_NAME the expression is the last value on the stack.
// - With WANT_TRACE it must be called again after a trace, and the value given then is not used.
// - It allocates.
word
match(word result)
{
word *frameP;
word *historyP;
word *entryP;
const word *patternP;
const word *nodeP;
const word *blockP;
word argument;
word entry;
word value;
word tooShort;                  // SHORT, or 0 once a failure was for another reason
word node;                      // as it is in a pattern, an integer
long number;
int kind;
int cursor;
int to;                         // where the cursor goes when the node matches
int most;
int count;
int full;                       // &FULLSCAN, as 1 or 0
int names;
int found;

    frameP = machine.stackP + frame;
    historyP = machine.historyP;
    patternP = BLOCK(frameP[M_CURRENT]);
    full = (machine.keyword[KEY_FULLSCAN] != 0);
    count = 0;
    argument = result;
    if( frameP[M_WAY] == SMALL(BEGINNING) )
    {
        node = SMALL(FIRST_NODE);
        cursor = 0;
        most = subject.length;
        tooShort = SHORT;
        goto atNode;
    }

    node = frameP[M_NODE];
    cursor = PLAIN(frameP[M_CURSOR]);
    most = PLAIN(frameP[M_MOST]);
    tooShort = frameP[M_SHORT] & SHORT;
    textOf(frameP[M_SUBJECT], &subject);
    nodeP = patternP + PLAIN(node);
    switch( PLAIN(frameP[M_WAY]) )
    {
    case NAMING:
        names = PLAIN(frameP[M_NAMES]);
        goto haveTarget;
    case ASSIGNED:
        kind = PLAIN(nodeP[NODE_KIND]);
        to = cursor;
        goto assigned;
    case NAMED:
        frameP[M_WAY] = SMALL(NAMING);
        entryP = machine.stackEndP - PLAIN(frameP[M_NAMES]);
        goto named;
    case WRONG:
        goto failed;
    default:
        kind = PLAIN(nodeP[NODE_KIND]);
        if( IS_VALUE(result) )
        {
            goto haveArgument;
        }
        value = result;
        goto wrong;
    }

    // This is SCIN3, where a node is tried.
atNode:
    if( (historyP - machine.topP) < SPARE )
    {
        value = ERROR(FULL_HISTORY);
        goto over;
    }
    nodeP = patternP + PLAIN(node);
    if( !full && ((cursor + PLAIN(nodeP[NODE_LEAST])) > most) )
    {
        goto failedShort;
    }
    kind = PLAIN(nodeP[NODE_KIND]);
    if( kind >= FIRST_LONG )
    {
        argument = nodeP[NODE_ARGUMENT];
        if( kind == NODE_TEXT )
        {
            goto haveText;
        }
haveArgument:
        // The value of an expression can be another.
        if( IS_EXPRESSION(argument) && (kind != NODE_NAMING) )
        {
            frameP[M_WAY] = SMALL(AT_NODE);
            value = (kind < FIRST_NAMING)? WANT_VALUE: WANT_NAME;
            goto evaluate;
        }
        if( kind < NODE_LEN )
        {
            value = NULL_NAME;
            if( argument == NULL_STRING )
            {
                goto wrong;
            }
            value = ILLEGAL_TYPE;
            if( !makeSet(argument) )
            {
                goto wrong;
            }
        }
        else if( kind <= NODE_TAB )
        {
            if( IS_INTEGER(argument) )
            {
                count = NUMBER(argument);
            }
            else
            {
                value = ILLEGAL_TYPE;
                if( !toLong(argument, &number) )
                {
                    goto wrong;
                }
                count = LARGEST_SMALL;
                if( number < LARGEST_SMALL )
                {
                    count = (number < 0)? -1: (int)number;
                }
            }
            value = NEGATIVE_NUMBER;
            if( count < 0 )
            {
                goto wrong;
            }
        }
    }
    else
    {
        // These leave an entry that must be above the one for the node's alternative.
        if( nodeP[NODE_OTHER] != SMALL(0) )
        {
            historyP -= 2;
            historyP[1] = SMALL(cursor);
            historyP[0] = nodeP[NODE_OTHER] | tooShort;
        }
        else if( tooShort == 0 )
        {
            // For AGAIN this is a cursor, which is too small to have the flag.
            *historyP &= ~SHORT;
        }
    }

    to = cursor;
    switch( kind )
    {
    case NODE_ABORT:
        value = FAILURE;
        goto over;

    case NODE_ARB:
        tooShort = SHORT;
        goto retryNode;

    case NODE_BAL:
        cursor = passBalanced(cursor, most);
        tooShort = 0;
        if( cursor < 0 )
        {
            goto goBack;
        }
        tooShort = SHORT;
        goto retryNode;

    case NODE_FAIL:
        tooShort = 0;
        goto goBack;

    case NODE_NAME:
    case NODE_TRY:
        *machine.topP = SMALL(cursor);
        machine.topP++;
        // Falls through.
    case NODE_FENCE:
    case NODE_SUCCEED:
        goto retryNode;

    case NODE_ARBNO:
        // The first turn is tried only when what follows fails with none.
        node += SHORT_NODE;
        goto laterNode;

    case NODE_REPEATED:
        // EARB keeps where this turn started for AGAIN.
        machine.topP--;
        historyP--;
        *historyP = *machine.topP;
        node += SHORT_NODE;
laterNode:
        historyP -= 2;
        historyP[1] = SMALL(cursor);
        historyP[0] = node | SHORT;
        goto nextNode;

    case NODE_AGAIN:
        // ONAR does not try another turn after one that matched nothing.
        if( !full && (*historyP == SMALL(cursor)) )
        {
            *machine.topP = *historyP;
            machine.topP++;
            historyP++;
            goto goBack;
        }
        goto retryNode;

    case NODE_SEARCH:
        // The flag stays as it is, since this and BREAKX are one node to SIL.
        node = nodeP[NODE_NEXT];
        goto atNode;

    case NODE_ANY:
    case NODE_NOTANY:
        to = passSet(cursor, (cursor < subject.length)? (cursor + 1): cursor, kind == NODE_ANY);
        if( to == cursor )
        {
            goto failed;
        }
        break;

    case NODE_BREAK:
    case NODE_BREAKX:
        // The character that ends it can be the first of those left for what follows.
        count = (most < subject.length)? (most + 1): most;
        to = passSet(cursor, count, 0);
        if( kind == NODE_BREAK )
        {
            if( to == count )
            {
                goto failedShort;
            }
            break;
        }
        if( to == count )
        {
            // SALT takes the flag of the entry before, also when this is a second try.
            tooShort = SHORT;
            goto goBack;
        }
        cursor = to;
        goto retryNode;

    case NODE_SPAN:
        to = passSet(cursor, subject.length, 1);
        if( to == cursor )
        {
            goto failed;
        }
        break;

    case NODE_LEN:
        to = cursor + count;
        if( to > most )
        {
            goto failedShort;
        }
        break;

    case NODE_POS:
        if( (count > most) || (count < cursor) )
        {
            goto failedShort;
        }
        if( count > cursor )
        {
            goto failed;
        }
        break;

    case NODE_RPOS:
        count = subject.length - count;
        if( cursor > count )
        {
            goto failedShort;
        }
        if( cursor < count )
        {
            goto failed;
        }
        break;

    case NODE_RTAB:
        to = subject.length - count;
        if( cursor > to )
        {
            goto failedShort;
        }
        break;

    case NODE_TAB:
        to = count;
        if( (cursor > to) || (to > most) )
        {
            goto failedShort;
        }
        break;

    case NODE_NAMENOW:
        // This is ENMI.
        count = PLAIN(machine.topP[-1]);
        value = TOO_LONG;
        if( (cursor - count) > machine.maxLength )
        {
            goto wrong;
        }
        frameP[M_TARGET] = argument;
        machine.historyP = historyP;
        value = cutText(frameP + M_SUBJECT, count, cursor - count);
        // The patterns and the subject may have moved.
        patternP = BLOCK(frameP[M_CURRENT]);
        nodeP = patternP + PLAIN(node);
        textOf(frameP[M_SUBJECT], &subject);
        argument = frameP[M_TARGET];
        // Falls through.
    case NODE_CURSOR:
        if( kind == NODE_CURSOR )
        {
            value = SMALL(cursor);
        }
        value = assign(argument, value);
        if( value == WANT_TRACE )
        {
            frameP[M_WAY] = SMALL(ASSIGNED);
            goto evaluate;
        }
        if( !IS_VALUE(value) )
        {
            goto wrong;
        }
assigned:
        full = (machine.keyword[KEY_FULLSCAN] != 0);
        if( kind == NODE_CURSOR )
        {
            break;
        }
        machine.topP--;
        historyP--;
        *historyP = *machine.topP;
        goto retryNode;

    case NODE_NAMING:
        // This is ENME, whose assignment waits for the end of the match.
        historyP -= 3;
        historyP[2] = frameP[M_NAMES];
        historyP[1] = argument;
        machine.topP--;
        historyP[0] = *machine.topP;
        frameP[M_NAMES] = SMALL((int)(machine.stackEndP - historyP));
        goto retryNode;

    default:
        // This is a string, or STAR, whose value can be a string or a pattern.
haveText:
        blockP = BLOCK(argument);
        if( IS_BLOCK(argument) && ((*blockP & KIND) == STRING) )
        {
            // This is the common case, and textOf has the others.
            object.length = (int)(*blockP & LENGTH);
            object.charsP = blockP + STRING_TEXT;
            found = 1;
        }
        else
        {
            found = textOf(argument, &object);
        }
        if( found )
        {
            if( (subject.length - cursor) < object.length )
            {
                goto failedShort;
            }
            if( object.length != 0 )
            {
                // Most fail at the first character, which is quicker to look at here.
                entry = subject.charsP[cursor >> 1];
                if( (cursor & 1) != 0 )
                {
                    entry <<= 9;
                }
                if( ((entry ^ *object.charsP) & FIRST_CHARACTER) != 0 )
                {
                    goto failed;
                }
            }
            if( !hasText(&subject, cursor, &object) )
            {
                goto failed;
            }
            to = cursor + object.length;
            break;
        }
        value = ILLEGAL_TYPE;
        if( (*BLOCK(argument) & KIND) != PATTERN )
        {
            goto wrong;
        }
        count = most;
        if( !full )
        {
            count -= PLAIN(nodeP[NODE_REST]);
        }
        if( nodeP[NODE_OTHER] != SMALL(0) )
        {
            historyP -= 2;
            historyP[1] = SMALL(cursor);
            historyP[0] = nodeP[NODE_OTHER] | tooShort;
        }
        historyP -= 2;
        historyP[1] = SMALL(cursor);
        historyP[0] = INTEGER | RETRY | tooShort;
        entryP = machine.topP;
        entryP[0] = frameP[M_CURRENT];
        entryP[1] = node;
        entryP[2] = SMALL(most);
        machine.topP += 3;
        frameP[M_CURRENT] = argument;
        frameP[M_DEPTH]++;
        patternP = BLOCK(argument);
        most = count;
        node = SMALL(FIRST_NODE);
        tooShort = SHORT;
        goto atNode;
    }

    // The node has matched.
    // An entry with no alternative would do nothing but clear the flag below it.
    if( nodeP[NODE_OTHER] != SMALL(0) )
    {
        historyP -= 2;
        historyP[1] = SMALL(cursor);
        historyP[0] = nodeP[NODE_OTHER] | tooShort;
    }
    else if( tooShort == 0 )
    {
        *historyP &= ~SHORT;
    }
    cursor = to;
    goto nextNode;

retryNode:
    historyP -= 2;
    historyP[1] = SMALL(cursor);
    historyP[0] = node | RETRY | tooShort;

    // This is SCOK, which goes on to the next node.
nextNode:
    tooShort = SHORT;
    node = nodeP[NODE_NEXT];
    if( node != SMALL(0) )
    {
        goto atNode;
    }
    if( frameP[M_DEPTH] != SMALL(0) )
    {
        // A pattern from an expression has matched.
        // Its entries stay in the history, and one is added that goes back to them.
        frameP[M_DEPTH]--;
        historyP--;
        *historyP = frameP[M_CURRENT];
        machine.topP -= 3;
        entryP = machine.topP;
        frameP[M_CURRENT] = entryP[0];
        patternP = BLOCK(entryP[0]);
        node = entryP[1];
        most = PLAIN(entryP[2]);
        nodeP = patternP + PLAIN(node);
        goto retryNode;
    }

    // The pattern has matched, and this is NMD.
    // The entries that name something are linked from the last, so the links are reversed first.
    frameP[M_CURSOR] = SMALL(cursor);
    frameP[M_WAY] = SMALL(NAMING);
    count = PLAIN(frameP[M_NAMES]);
    names = 0;
    while( count != 0 )
    {
        entryP = machine.stackEndP - count;
        to = PLAIN(entryP[2]);
        entryP[2] = SMALL(names);
        names = count;
        count = to;
    }
    machine.historyP = historyP;
    while( names != 0 )
    {
        entryP = machine.stackEndP - names;
        value = TOO_LONG;
        if( (PLAIN(entryP[-1]) - PLAIN(entryP[0])) > machine.maxLength )
        {
            goto over;
        }
        argument = entryP[1];
        if( IS_EXPRESSION(argument) )
        {
            frameP[M_NAMES] = SMALL(names);
            value = WANT_NAME;
            goto evaluate;
        }
haveTarget:
        value = argument;
        if( !IS_VALUE(value) )
        {
            goto over;
        }
        entryP = machine.stackEndP - names;
        frameP[M_TARGET] = argument;
        value = cutText(frameP + M_SUBJECT, PLAIN(entryP[0]), PLAIN(entryP[-1]) - PLAIN(entryP[0]));
        value = assign(frameP[M_TARGET], value);
        if( value == WANT_TRACE )
        {
            frameP[M_NAMES] = SMALL(names);
            frameP[M_WAY] = SMALL(NAMED);
            goto evaluate;
        }
        if( !IS_VALUE(value) )
        {
            goto over;
        }
named:
        names = PLAIN(entryP[2]);
    }
    // The first entry of the history has where this start of the match was.
    entryP = machine.stackEndP - PLAIN(frameP[M_BOTTOM]);
    value = matched(frameP, PLAIN(entryP[-1]), PLAIN(frameP[M_CURSOR]));
    goto over;

wrong:
    if( value != FAILURE )
    {
        value = raiseError((int)(value & ENTRY));
        if( value == WANT_TRACE )
        {
            frameP[M_WAY] = SMALL(WRONG);
            goto evaluate;
        }
    }
    // This is SALF for a node that has left no entry, and then SALT.
failed:
    tooShort = 0;
failedShort:
    node = nodeP[NODE_OTHER];
    if( node != SMALL(0) )
    {
        goto atNode;
    }

    // This is SALF or SALT, by the flag, for the last entry.
goBack:
    entry = historyP[0];
    cursor = PLAIN(historyP[1]);
    historyP += 2;
    tooShort &= entry;
    node = entry & (INTEGER | ENTRY_NODE);
    if( (entry & RETRY) == 0 )
    {
        goto atNode;
    }
    if( node == SMALL(0) )
    {
        if( frameP[M_DEPTH] != SMALL(0) )
        {
            // A pattern from an expression has failed.
            frameP[M_DEPTH]--;
            machine.topP -= 3;
            entryP = machine.topP;
            frameP[M_CURRENT] = entryP[0];
            patternP = BLOCK(entryP[0]);
            most = PLAIN(entryP[2]);
            goto goBack;
        }
        // This is SCON, which starts the match one character later.
        value = FAILURE;
        if( (!full && (tooShort != 0)) || (cursor == PLAIN(frameP[M_LAST])) )
        {
            goto over;
        }
        cursor++;
        historyP -= 2;
        historyP[1] = SMALL(cursor);
        historyP[0] = INTEGER | RETRY | SHORT;
        tooShort = SHORT;
        node = SMALL(FIRST_NODE);
        goto atNode;
    }

    nodeP = patternP + PLAIN(node);
    kind = PLAIN(nodeP[NODE_KIND]);
    switch( kind )
    {
    case NODE_ARB:
    case NODE_BREAKX:
        // This is FARB, and BRKXF, which goes past the character that ended it and tries again.
        // A failure for length means that no longer part will do.
        count = most;
        if( !full )
        {
            count -= PLAIN(nodeP[NODE_REST]);
        }
        if( (!full && (tooShort != 0)) || (cursor >= count) )
        {
            tooShort = SHORT;
            goto goBack;
        }
        cursor++;
        if( kind == NODE_BREAKX )
        {
            argument = nodeP[NODE_ARGUMENT];
            goto haveArgument;
        }
        goto retryNode;

    case NODE_BAL:
        // This is BALF.
        if( full || (tooShort == 0) )
        {
            cursor = passBalanced(cursor, most);
            if( cursor >= 0 )
            {
                goto retryNode;
            }
        }
        tooShort = 0;
        goto goBack;

    case NODE_SUCCEED:
        goto retryNode;

    case NODE_NAME:
    case NODE_TRY:
        // FNME and ARBF forget where it started.
        machine.topP--;
        goto goBack;

    case NODE_NAMING:
        // This is DNME.
        *machine.topP = historyP[0];
        machine.topP++;
        frameP[M_NAMES] = historyP[2];
        historyP += 3;
        goto goBack;

    case NODE_NAMENOW:
    case NODE_AGAIN:
        // These are DNMI and ONRF.
        *machine.topP = *historyP;
        machine.topP++;
        historyP++;
        goto goBack;

    case NODE_EXPRESSION:
        // This is DSAR, which goes back into a pattern that had matched.
        entryP = machine.topP;
        entryP[0] = frameP[M_CURRENT];
        entryP[1] = node;
        entryP[2] = SMALL(most);
        machine.topP += 3;
        if( !full )
        {
            most -= PLAIN(nodeP[NODE_REST]);
        }
        frameP[M_CURRENT] = *historyP;
        historyP++;
        frameP[M_DEPTH]++;
        patternP = BLOCK(frameP[M_CURRENT]);
        goto goBack;

    default:
        // Going back over FENCE ends the match.
        value = FAILURE;
        goto over;
    }

    // The frame gets all that the match needs to go on.
evaluate:
    frameP[M_NODE] = node;
    frameP[M_CURSOR] = SMALL(cursor);
    frameP[M_MOST] = SMALL(most);
    frameP[M_SHORT] = INTEGER | tooShort;
    machine.historyP = historyP;
    if( value != WANT_TRACE )
    {
        *machine.topP = argument;
        machine.topP++;
    }
    return( value );

over:
    machine.historyP = machine.stackEndP - PLAIN(frameP[M_BOTTOM]);
    frame = PLAIN(frameP[M_OUTER]);
    return( value );
}

// Makes the new value of a subject from the four values given.
// Returns a string, a pattern or an error.
// Notes:
// - The values are the subject, the start and the end of what matched, and what replaces that.
// - It allocates.
word
replaceMatched(word *valueP)
{
word *toP;
word block;
int start;
int end;
int tail;

    textOf(valueP[0], &subject);
    start = PLAIN(valueP[1]);
    end = PLAIN(valueP[2]);
    tail = subject.length - end;
    if( (start == 0) && (tail == 0) )
    {
        return( valueP[3] );
    }
    if( textOf(valueP[3], &object) )
    {
        if( object.length > (machine.maxLength - start - tail) )
        {
            return( TOO_LONG );
        }
        if( (start + tail + object.length) == 0 )
        {
            return( NULL_STRING );
        }
        block = allocate(STRING | (word)(start + tail + object.length));
        // The strings may have moved.
        textOf(valueP[0], &subject);
        textOf(valueP[3], &object);
        toP = BLOCK(block) + STRING_TEXT;
        copyText(toP, 0, subject.charsP, 0, start);
        copyText(toP, start, object.charsP, 0, object.length);
        copyText(toP, start + object.length, subject.charsP, end, tail);
        return( block );
    }
    // What is left before and after becomes part of a pattern, or of a string when the value is a real.
    valueP[1] = cutText(valueP, end, tail);
    valueP[2] = cutText(valueP, 0, start);
    block = joinValues(valueP + 2);
    if( !IS_VALUE(block) )
    {
        return( block );
    }
    valueP[2] = block;
    valueP[3] = valueP[1];
    return( joinValues(valueP + 2) );
}
