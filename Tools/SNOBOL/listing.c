// listing.c - lists compiled code, for tests of the compiler on the host.
//
// Each statement is one line, with a bar between its operations.
// A distance is shown as > and the place it leads to, counted from the statement's start, and that
// place is shown as @ and the same number.
// An operation asked for a place has a ! after its name, and an expression is in braces.
//
// A pattern is a line for each node, with the node's offset, kind, next node, alternative, and lengths.
#include <stdio.h>
#include "snobol.h"

#define TARGETS 8               // the distances in one statement

static const char *const systemNames[] =
{
    "START", "NAME", "PLACE", "ASSIGN", "STORE", "STOREKEEP", "VALUEOF", "MAKENAME", "NOPLACE",
    "MATCH", "MATCHKEEP", "REPLACEMENT", "REPLACEKEEP", "JUMP", "GOTO", "GOING", "GOTONAME", "GOTOCODE",
    "CATCH", "NEGATE", "CAUGHT", "CHOSEN", "PASSED", "ENDEXPRESSION", "NEXT", "ERROR", "END",
    "RETURN", "FRETURN", "NRETURN", "UNDEFINED", "DEFINED", "FIELD", "OBJECT", "RENAMED",
    "KEYWORD", "KEYNAMED", "ITEM",
    "+", "-", "*", "/", "**", ".", "$", "|", "&", "@", "~", "#", "%", "?", "JOIN",
    "unary+", "unary-", "unary$", "unary?", "unary@", "unary^", "unary/", "unary#", "unary%", "unary|"
};

static const char *const nodeNames[] =
{
    "ABORT", "ARB", "BAL", "FAIL", "FENCE", "SUCCEED", "NAME", "ARBNO", "TRY", "REPEATED", "AGAIN", "SEARCH",
    "TEXT", "ANY", "BREAK", "BREAKX", "NOTANY", "SPAN", "LEN", "POS", "RPOS", "RTAB", "TAB", "EXPRESSION",
    "NAMENOW", "CURSOR", "NAMING"
};

int listingNodes;

static int targets[TARGETS];
static int targetCount;

static void listCode(const word *codeP, int length);

// Writes a value as it could be in a program.
static void
listValue(word value)
{
struct text text;
int at;
int quoted;

    if( IS_BLOCK(value) && (*BLOCK(value) >= CODE) && (*BLOCK(value) < OTHER) )
    {
        printf("{ ");
        listCode(BLOCK(value) + CODE_START, (int)(*BLOCK(value) & LENGTH) - 1);
        printf(" }");
        return;
    }
    if( !textOf(value, &text) )
    {
        printf("block");
        return;
    }
    quoted = (value == NULL_STRING) || (IS_BLOCK(value) && ((*BLOCK(value) & KIND) == STRING));
    printf(quoted? "'": "");
    for( at = 0; at < text.length; at++ )
    {
        putchar((int)(((at & 1) != 0)? (text.charsP[at >> 1] & 0377): (text.charsP[at >> 1] >> 9)));
    }
    printf(quoted? "'": "");
}

// Writes the name of a function.
static void
listFunction(int entry)
{
word name;
int bin;

    for( bin = 0; bin < BINS; bin++ )
    {
        for( name = machine.bin[bin]; name != 0; name = BLOCK(name)[NAME_NEXT] )
        {
            if( BLOCK(name)[NAME_FUNCTION] == SMALL(entry) )
            {
                listValue(name);
            }
        }
    }
}

// Writes the place a distance leads to.
static void
listDistance(int at, word distance)
{
int target;

    target = at + DISTANCE(distance);
    printf(" >%d", target);
    if( targetCount < TARGETS )
    {
        targets[targetCount++] = target;
    }
}

// Writes the mark of a place that a distance leads to.
static void
listTarget(int at)
{
int index;

    for( index = 0; index < targetCount; index++ )
    {
        if( targets[index] == at )
        {
            printf("@%d ", at);
            return;
        }
    }
}

// Writes some words of code.
static void
listCode(const word *codeP, int length)
{
word value;
int entry;
int count;
int at;

    for( at = 0; at < length; at++ )
    {
        if( at > 0 )
        {
            printf(" | ");
        }
        listTarget(at);
        value = codeP[at];
        if( (value & FORM) != OPERATION )
        {
            listValue(value);
            continue;
        }
        entry = (int)(value & ENTRY);
        if( entry < FIRST_FUNCTION )
        {
            printf("%s", systemNames[entry]);
        }
        else
        {
            listFunction(entry);
        }
        printf(((value & PLACE_WANTED) != 0)? "!": "");
        count = (int)((value & COUNT_FIELD) >> COUNT_SHIFT);
        if( count == MANY )
        {
            count = NUMBER(codeP[++at]);
        }
        if( entry >= FIRST_PLACE )
        {
            printf((entry == OP_KEYWORD)? "": "/%d", count);
        }
        switch( entry )
        {
        case OP_START:
            printf(" %d", NUMBER(codeP[at + 1]));
            listDistance(at + 2, codeP[at + 2]);
            at += 2;
            break;
        case OP_JUMP:
        case OP_CATCH:
            at++;
            listDistance(at, codeP[at]);
            break;
        case OP_NAME:
        case OP_PLACE:
        case OP_ASSIGN:
        case OP_GOTO:
        case OP_KEYWORD:
            putchar(' ');
            listValue(codeP[++at]);
            break;
        default:
            break;
        }
    }
}

// Writes the name of each label at a place in the code.
static void
listLabels(word block, int offset)
{
const word *nameP;
word name;
int bin;

    for( bin = 0; bin < BINS; bin++ )
    {
        for( name = machine.bin[bin]; name != 0; name = nameP[NAME_NEXT] )
        {
            nameP = BLOCK(name);
            if( (nameP[NAME_CODE] == block) && (NUMBER(nameP[NAME_OFFSET]) == offset) )
            {
                listValue(name);
                printf(": ");
            }
        }
    }
}

// Returns the length of an operation and the words after it.
static int
operationWords(const word *codeP)
{
word value;

    value = *codeP;
    if( (value & FORM) != OPERATION )
    {
        return( 1 );
    }
    switch( value & ENTRY )
    {
    case OP_START:
        return( 3 );
    case OP_JUMP:
    case OP_CATCH:
    case OP_NAME:
    case OP_PLACE:
    case OP_ASSIGN:
    case OP_GOTO:
    case OP_KEYWORD:
        return( 2 );
    default:
        return( ((value & COUNT_FIELD) == ((word)MANY << COUNT_SHIFT))? 2: 1 );
    }
}

// Writes the nodes of a pattern.
void
listPattern(word pattern)
{
const word *nodeP;
int length;
int node;
int kind;

    length = BLOCK_DATA + (int)(*BLOCK(pattern) & LENGTH);
    node = FIRST_NODE;
    while( node < length )
    {
        nodeP = BLOCK(pattern) + node;
        kind = PLAIN(nodeP[NODE_KIND]);
        printf("%d %s next %d other %d least %d rest %d", node, nodeNames[kind], PLAIN(nodeP[NODE_NEXT]),
               PLAIN(nodeP[NODE_OTHER]), PLAIN(nodeP[NODE_LEAST]), PLAIN(nodeP[NODE_REST]));
        node += SHORT_NODE;
        if( kind >= FIRST_LONG )
        {
            putchar(' ');
            listValue(nodeP[NODE_ARGUMENT]);
            node++;
        }
        putchar('\n');
    }
}

// Writes all of the program's code.
void
listProgram(void)
{
const word *blockP;
word block;
int length;
int from;
int to;

    for( block = machine.root[FIRST_CODE]; block != 0; block = blockP[length] )
    {
        blockP = BLOCK(block);
        // The last two words are NEXT and the next block, or 0.
        length = BLOCK_DATA + (int)(blockP[BLOCK_HEAD] & LENGTH) - 1;
        for( from = CODE_START; from < (length - 1); from = to )
        {
            to = from;
            do
            {
                to += operationWords(blockP + to);
            } while( (to < (length - 1)) && (blockP[to] != DO(OP_START))
                     && (blockP[to] != DO(OP_END)) );
            targetCount = 0;
            listLabels(block, from);
            listCode(blockP + from, to - from);
            if( (targetCount > 0) && (targets[0] == (to - from)) )
            {
                printf(" | @%d", to - from);
            }
            putchar('\n');
        }
        if( blockP[length] != 0 )
        {
            printf("NEXT\n");
        }
    }
}
