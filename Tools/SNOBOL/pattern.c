// pattern.c - makes patterns.
//
// A pattern is a block of nodes, described in snobol.h.
// Every operation that has patterns for its operands copies their nodes to a new block.
// The first node is where a match starts, and its alternatives are linked by NODE_OTHER.
// An operand can also be a string, an integer or an expression, which becomes one node.
//
// The two lengths in a node are those of version 3.11, since the answers of quickscan depend on them.
// Joining adds the least length of the second pattern to both lengths of every node of the first.
#include "snobol.h"

static word *outP;              // where the next node goes in the new block

// Returns a length no larger than one word can hold.
// A length past the end of any string can be any such number.
static int
limited(int length)
{
    return( (length > LARGEST_SMALL)? LARGEST_SMALL: length );
}

// Returns the words of the nodes an operand becomes, or 0 when it cannot be part of a pattern.
// An integer or a real is changed to a string where it is.
// It allocates.
static int
partWords(word *valueP)
{
static struct text text;
word value;
word head;

    value = *valueP;
    if( IS_BLOCK(value) )
    {
        head = *BLOCK(value);
        if( (head & KIND) == PATTERN )
        {
            return( (int)(head & LENGTH) );
        }
        if( (head < ARRAY) || IS_EXPRESSION(value) )
        {
            return( LONG_NODE );
        }
    }
    if( value != NULL_STRING )
    {
        if( textOf(value, &text) )
        {
            *valueP = cutText(valueP, 0, text.length);
        }
        else if( !realToString(valueP) )
        {
            return( 0 );
        }
    }
    return( LONG_NODE );
}

// Returns the fewest characters that an operand can match.
// An expression counts as 1.
int
leastLength(word value)
{
const word *blockP;
const word *nodeP;
int least;
int node;

    if( value == NULL_STRING )
    {
        return( 0 );
    }
    blockP = BLOCK(value);
    if( *blockP < ARRAY )
    {
        return( (int)(*blockP & LENGTH) );
    }
    if( (*blockP & KIND) != PATTERN )
    {
        return( 1 );
    }
    least = LARGEST_SMALL;
    node = FIRST_NODE;
    do
    {
        nodeP = blockP + node;
        if( PLAIN(nodeP[NODE_LEAST]) < least )
        {
            least = PLAIN(nodeP[NODE_LEAST]);
        }
        node = PLAIN(nodeP[NODE_OTHER]);
    } while( node != 0 );
    return( least );
}

// Puts a node with no alternative in the new block.
static void
addNode(int kind, int next, int least, int rest)
{
    outP[NODE_KIND] = SMALL(kind);
    outP[NODE_NEXT] = SMALL(next);
    outP[NODE_OTHER] = SMALL(0);
    outP[NODE_LEAST] = SMALL(limited(least));
    outP[NODE_REST] = SMALL(limited(rest));
    outP += SHORT_NODE;
}

// Copies the nodes of an operand to a place in the new block.
// The nodes that end it go on with the node named by end, and more is added to every length.
static void
addPart(word value, int at, int more, int end)
{
const word *fromP;
const word *endP;
word *toP;
word kind;
word node;

    if( (value == NULL_STRING) || ((*BLOCK(value) & KIND) != PATTERN) )
    {
        addNode(((value != NULL_STRING) && (*BLOCK(value) >= CODE))? NODE_EXPRESSION: NODE_TEXT,
                end, leastLength(value) + more, more);
        *outP++ = value;
        return;
    }
    // This copies most of what a pattern is made of, so it goes a word at a time.
    fromP = BLOCK(value);
    endP = fromP + FIRST_NODE + (int)(*fromP & LENGTH);
    fromP += FIRST_NODE;
    toP = outP;
    at -= FIRST_NODE;
    while( fromP != endP )
    {
        kind = *fromP;
        *toP = kind;
        fromP++;
        toP++;

        node = *fromP;
        *toP = (node != SMALL(0))? SMALL(PLAIN(node) + at): SMALL(end);
        fromP++;
        toP++;

        node = *fromP;
        *toP = (node != SMALL(0))? SMALL(PLAIN(node) + at): node;
        fromP++;
        toP++;

        if( more == 0 )
        {
            *toP = *fromP;
            fromP++;
            toP++;
            *toP = *fromP;
        }
        else
        {
            *toP = SMALL(limited(PLAIN(*fromP) + more));
            fromP++;
            toP++;
            *toP = SMALL(limited(PLAIN(*fromP) + more));
        }
        fromP++;
        toP++;

        if( PLAIN(kind) >= FIRST_LONG )
        {
            *toP = *fromP;
            fromP++;
            toP++;
        }
    }
    outP = toP;
}

// Takes the block for a pattern of so many words, and sets outP to its first node.
// It allocates.
static word
startPattern(int words)
{
word block;

    if( words >= (int)LENGTH )
    {
        stopRun(TOO_LARGE);
    }
    block = allocate(PATTERN | (word)words);
    outP = BLOCK(block) + FIRST_NODE;
    return( block );
}

// Makes a pattern of one node with an argument.
// It allocates.
static word
oneNode(int kind, int least, const word *argumentP)
{
word block;

    block = startPattern(LONG_NODE);
    addNode(kind, 0, least, 0);
    *outP = *argumentP;
    return( block );
}

// Makes the pattern of BREAKX.
// Notes:
// - SEARCH comes first, and any alternative goes to that node.
// - When match.c goes back to BREAKX and finds no more, only what came before is left to try.
// - It allocates.
static word
breakxPattern(const word *argumentP)
{
word block;

    block = startPattern(SHORT_NODE + LONG_NODE);
    addNode(NODE_SEARCH, FIRST_NODE + SHORT_NODE, 0, 0);
    addNode(NODE_BREAKX, 0, 0, 0);
    *outP = *argumentP;
    return( block );
}

// Makes a pattern of an expression.
// It allocates.
word
expressionPattern(const word *valueP)
{
    return( oneNode(NODE_EXPRESSION, 1, valueP) );
}

// Returns a primitive pattern, by its place among the keywords.
// It allocates.
word
primitivePattern(int which)
{
static const word none = INTEGER;
word block;

    if( which == (KEY_REM - KEY_ABORT) )
    {
        return( oneNode(NODE_RTAB, 0, &none) );
    }
    block = startPattern(SHORT_NODE);
    addNode(NODE_ABORT + which, 0, 0, 0);
    return( block );
}

// Joins two values, the second of which is in the word after the first.
// Returns a string or a pattern, the other value when one is null, or an error.
// It allocates.
word
joinValues(word *pairP)
{
word block;
int left;
int right;

    block = joinText(pairP);
    if( (block == ILLEGAL_TYPE) && (realToString(pairP) | realToString(pairP + 1)) )
    {
        block = joinText(pairP);
    }
    if( block != ILLEGAL_TYPE )
    {
        return( block );
    }
    left = partWords(pairP);
    right = partWords(pairP + 1);
    if( (left == 0) || (right == 0) )
    {
        return( ILLEGAL_TYPE );
    }
    block = startPattern(left + right);
    addPart(pairP[0], FIRST_NODE, leastLength(pairP[1]), FIRST_NODE + left);
    addPart(pairP[1], FIRST_NODE + left, 0, 0);
    return( block );
}

// Makes a pattern that matches either of two values.
// It allocates.
static word
eitherPattern(word *pairP)
{
word *blockP;
word block;
int left;
int right;
int node;

    left = partWords(pairP);
    right = partWords(pairP + 1);
    if( (left == 0) || (right == 0) )
    {
        return( ILLEGAL_TYPE );
    }
    block = startPattern(left + right);
    addPart(pairP[0], FIRST_NODE, 0, 0);
    addPart(pairP[1], FIRST_NODE + left, 0, 0);
    // The second goes after the last alternative of the first.
    blockP = BLOCK(block) + NODE_OTHER;
    node = FIRST_NODE;
    while( blockP[node] != SMALL(0) )
    {
        node = PLAIN(blockP[node]);
    }
    blockP[node] = SMALL(FIRST_NODE + left);
    return( block );
}

// Makes a pattern that gives what a value matches to the target after it.
// It allocates.
static word
namingPattern(int kind, word *pairP)
{
word block;
int least;
int words;

    words = partWords(pairP);
    if( words == 0 )
    {
        return( ILLEGAL_TYPE );
    }
    block = startPattern(SHORT_NODE + words + LONG_NODE);
    least = leastLength(pairP[0]);
    addNode(NODE_NAME, FIRST_NODE + SHORT_NODE, least, least);
    addPart(pairP[0], FIRST_NODE + SHORT_NODE, 0, FIRST_NODE + SHORT_NODE + words);
    addNode(kind, 0, 0, 0);
    *outP = pairP[1];
    return( block );
}

// Makes a pattern that repeats a value any number of times.
// match.c finds TRY just after ARBNO, and AGAIN just after REPEATED.
// It allocates.
static word
repeatPattern(word *valueP)
{
word block;
int words;
int end;

    words = partWords(valueP);
    if( words == 0 )
    {
        return( ILLEGAL_TYPE );
    }
    block = startPattern(words + (SHORT_NODE * 4));
    end = FIRST_NODE + (SHORT_NODE * 2) + words;
    addNode(NODE_ARBNO, 0, 0, 0);
    addNode(NODE_TRY, FIRST_NODE + (SHORT_NODE * 2), 0, 0);
    addPart(*valueP, FIRST_NODE + (SHORT_NODE * 2), 0, end);
    addNode(NODE_REPEATED, 0, 0, 0);
    addNode(NODE_AGAIN, FIRST_NODE + SHORT_NODE, 0, 0);
    return( block );
}

// Makes a pattern by an operator or a function, with its operands on the stack.
// Returns the pattern or an error.
// It allocates.
word
makePattern(int operation, word *argumentP)
{
static struct text text;
long number;
int kind;
int least;

    switch( operation )
    {
    case OP_OR:
        return( eitherPattern(argumentP) );
    case OP_NAMING:
        return( namingPattern(NODE_NAMING, argumentP) );
    case OP_NAMENOW:
        return( namingPattern(NODE_NAMENOW, argumentP) );
    case OP_CURSOR:
        return( oneNode(NODE_CURSOR, 0, argumentP) );
    case OP_ARBNO:
        return( repeatPattern(argumentP) );
    default:
        break;
    }

    kind = NODE_ANY + (operation - OP_ANY);
    if( kind < NODE_LEN )
    {
        if( *argumentP == NULL_STRING )
        {
            return( NULL_NAME );
        }
        if( !IS_EXPRESSION(*argumentP) && !textOf(*argumentP, &text) )
        {
            return( ILLEGAL_TYPE );
        }
        if( kind == NODE_BREAKX )
        {
            return( breakxPattern(argumentP) );
        }
        least = (kind != NODE_BREAK);
    }
    else
    {
        least = 0;
        if( !IS_EXPRESSION(*argumentP) )
        {
            if( !toLong(*argumentP, &number) )
            {
                return( ILLEGAL_TYPE );
            }
            if( number < 0 )
            {
                return( NEGATIVE_NUMBER );
            }
            // No string is as long as this limit, so any larger number does the same.
            *argumentP = SMALL((number > LARGEST_SMALL)? LARGEST_SMALL: (int)number);
            least = (kind == NODE_LEN)? PLAIN(*argumentP): 0;
        }
    }
    return( oneNode(kind, least, argumentP) );
}
