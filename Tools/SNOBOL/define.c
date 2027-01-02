// define.c - DEFINE, DATA, ARRAY and TABLE, the prototypes they read, and items and fields.
#include "snobol.h"

#define MOST_PAIRS 9000         // in one block, since the length of a block has a limit
#define MOST_ADDED 160          // in a block added to a table, when the program does not say

static struct text text;
static int at;

// Returns the character of the prototype at the place reached, or 0 at its end.
static int
prototypeCharacter(void)
{
word pair;

    if( at >= text.length )
    {
        return( 0 );
    }
    pair = text.charsP[at >> 1];
    return( (int)(((at & 1) != 0)? (pair & 0777): (pair >> 9)) );
}

// Stops the run when the stack has no room for another part of a prototype.
static void
checkStack(void)
{
    if( (machine.historyP - machine.topP) < 4 )
    {
        stopRun(STACK_OVERFLOW);
    }
}

// Reads one name of the prototype and puts it on the stack.
// Returns 1, or 0 when there is none there.
// It allocates.
static int
prototypeName(const word *prototypeP)
{
int character;
int letter;
int from;

    from = at;
    for( ;; )
    {
        character = prototypeCharacter();
        letter = character | ('a' - 'A');
        if( (letter < 'a') || (letter > 'z') )
        {
            if( (at == from) || (((character < '0') || (character > '9')) && (character != '.')
                && (character != '_')) )
            {
                break;
            }
        }
        at++;
    }
    if( at == from )
    {
        return( 0 );
    }
    checkStack();
    needRoom(NAME_WORDS(at - from));
    textOf(*prototypeP, &text);
    *machine.topP = findName(text.charsP, from, at - from);
    machine.topP++;
    return( 1 );
}

// Reads names with commas between them, any of which can be left out, up to a character.
// Returns how many there are, or -1 when something else is there.
// It allocates.
static int
prototypeList(const word *prototypeP, int last)
{
int count;

    count = 0;
    for( ;; )
    {
        count += prototypeName(prototypeP);
        if( prototypeCharacter() != ',' )
        {
            break;
        }
        at++;
    }
    return( (prototypeCharacter() == last)? count: -1 );
}

// Defines a function from a prototype and the label it starts at, which are two values on the stack.
// Returns NULL_STRING or an error.
// It allocates.
word
define(const word *argumentP)
{
word *firstP;
word *blockP;
word label;
word block;
int formals;
int locals;
int entry;
int count;

    if( !textOf(argumentP[0], &text) )
    {
        return( ILLEGAL_TYPE );
    }
    // The function's name and the others are put on the stack.
    firstP = machine.topP;
    at = 0;
    formals = -1;
    locals = -1;
    if( prototypeName(argumentP) && (prototypeCharacter() == '(') )
    {
        at++;
        formals = prototypeList(argumentP, ')');
        if( formals >= 0 )
        {
            at++;
            locals = prototypeList(argumentP, 0);
        }
    }
    if( locals < 0 )
    {
        machine.topP = firstP;
        return( BAD_PROTOTYPE );
    }

    label = NULL_STRING;
    if( argumentP[1] != NULL_STRING )
    {
        label = nameOf(argumentP + 1);
        if( !IS_VALUE(label) )
        {
            machine.topP = firstP;
            return( label );
        }
    }
    machine.root[0] = label;
    count = formals + locals + 1;
    block = allocate(OTHER | (word)((DEFINITION_NAME - BLOCK_DATA) + count));
    blockP = BLOCK(block);
    blockP[OTHER_TYPE] = DEFINITION;
    blockP[DEFINITION_LABEL] = (machine.root[0] != NULL_STRING)? machine.root[0]: *firstP;
    blockP[DEFINITION_FORMALS] = SMALL(formals);
    blockP[DEFINITION_LOCALS] = SMALL(locals);
    machine.topP = firstP;
    blockP += DEFINITION_NAME;
    while( --count >= 0 )
    {
        *blockP++ = *firstP++;
    }
    entry = entryOf(*machine.topP);
    machine.operation[entry] = OP_DEFINED;
    setDefinition(entry, block);
    return( NULL_STRING );
}

// Makes a type of object from a prototype on the stack, and a function for the type and each field.
// Returns NULL_STRING or an error.
// It allocates.
word
defineType(const word *argumentP)
{
word *firstP;
word *blockP;
word block;
int fields;
int entry;

    if( !textOf(argumentP[0], &text) )
    {
        return( ILLEGAL_TYPE );
    }
    // The type's name and those of the fields are put on the stack.
    firstP = machine.topP;
    at = 0;
    fields = 0;
    if( prototypeName(argumentP) && (prototypeCharacter() == '(') )
    {
        at++;
        fields = prototypeList(argumentP, ')');
        at++;
    }
    machine.topP = firstP;
    if( (fields <= 0) || (at != text.length) )
    {
        return( BAD_PROTOTYPE );
    }

    machine.topP = firstP + fields + 1;
    block = allocate(OTHER | (word)(TYPE_HEADING + fields));
    machine.topP = firstP;
    blockP = BLOCK(block);
    blockP[OTHER_TYPE] = TYPE_DEFINITION;
    blockP[TYPE_NEXT] = machine.root[TYPES];
    blockP[TYPE_NAME] = *firstP;
    machine.root[TYPES] = block;
    blockP += TYPE_FIELDS;
    while( --fields >= 0 )
    {
        firstP++;
        *blockP++ = *firstP;
        entry = entryOf(*firstP);
        machine.operation[entry] = OP_FIELD;
        setDefinition(entry, *firstP);
    }
    entry = entryOf(*machine.topP);
    machine.operation[entry] = OP_OBJECT;
    setDefinition(entry, block);
    return( NULL_STRING );
}

// Makes an object of the type that an entry of the table of functions has.
// Its fields are the arguments, with nulls for those left out.
// It allocates.
word
makeObject(const word *argumentP, int count, int entry)
{
word *blockP;
word block;
int fields;

    fields = (int)(*BLOCK(machine.definition[entry]) & LENGTH) - TYPE_HEADING;
    block = allocate(OTHER | (word)((OBJECT_FIELDS - BLOCK_DATA) + fields));
    blockP = BLOCK(block);
    // The type may have moved.
    blockP[OTHER_TYPE] = machine.definition[entry];
    blockP += OBJECT_FIELDS;
    if( count > fields )
    {
        count = fields;
    }
    while( --count >= 0 )
    {
        *blockP++ = *argumentP++;
    }
    return( block );
}

// Changes the argument of a field's function, on the stack, to the place of the field.
// Returns NULL_STRING or an error.
// Notes:
// - The word after the argument must be free.
// - It allocates.
word
fieldPlace(word *argumentP, int count, int entry)
{
const word *typeP;
word name;
int fields;
int field;

    if( count != 1 )
    {
        stopRun(WRONG_COUNT);
    }
    name = machine.definition[entry];
    if( argumentP[0] == NULL_STRING )
    {
        return( NULL_NAME );
    }
    if( IS_OBJECT(argumentP[0]) )
    {
        typeP = BLOCK(BLOCK(argumentP[0])[OTHER_TYPE]);
        fields = (int)(*typeP & LENGTH) - TYPE_HEADING;
        for( field = 0; field < fields; field++ )
        {
            if( typeP[TYPE_FIELDS + field] == name )
            {
                argumentP[1] = SMALL(OBJECT_FIELDS + field);
                return( NULL_STRING );
            }
        }
        return( ILLEGAL_TYPE );
    }
    if( name != machine.root[VALUE_NAME] )
    {
        return( ILLEGAL_TYPE );
    }
    // VALUE of a string or a name is what it names.
    return( toPlace(argumentP) );
}

// Returns the name of an argument or a local of a function of the program's, or of a field of a type.
// Returns FAILURE when there is none with that number, or an error.
// Notes:
// - The function's or the type's name and the number of the one wanted are two values on the stack.
// - It allocates.
word
partName(int operation, const word *argumentP)
{
const word *blockP;
word name;
long number;
int entry;
int first;
int count;

    name = nameOf(argumentP);
    if( (name == ILLEGAL_TYPE) || !toLong(argumentP[1], &number) )
    {
        return( ILLEGAL_TYPE );
    }
    // Version 3.11 looks at the number before it looks for the function.
    if( number <= 0 )
    {
        return( FAILURE );
    }
    // A name with no function has entry 0, which is never a function's.
    entry = IS_VALUE(name)? NUMBER(BLOCK(name)[NAME_FUNCTION]): 0;
    if( machine.operation[entry] != ((operation == OP_FIELDNAME)? OP_OBJECT: OP_DEFINED) )
    {
        return( BAD_ARGUMENT );
    }
    blockP = BLOCK(machine.definition[entry]);
    if( operation == OP_FIELDNAME )
    {
        first = TYPE_FIELDS;
        count = (int)(*blockP & LENGTH) - TYPE_HEADING;
    }
    else
    {
        first = DEFINITION_NAMES;
        count = PLAIN(blockP[DEFINITION_FORMALS]);
        if( operation == OP_LOCAL )
        {
            // The locals come after the arguments.
            first += count;
            count = PLAIN(blockP[DEFINITION_LOCALS]);
        }
    }
    return( (number > count)? FAILURE: blockP[first + (int)number - 1] );
}

// Reads one integer of the prototype, which is 0 when nothing is there.
// Returns 1, or 0 when it is a sign alone or is past LARGEST.
static int
prototypeInteger(long *numberP)
{
long number;
int character;
int sign;
int digits;

    number = 0;
    digits = 0;
    sign = prototypeCharacter();
    if( (sign == '-') || (sign == '+') )
    {
        at++;
        digits = -1;
    }
    for( ;; )
    {
        character = prototypeCharacter() - '0';
        if( (character < 0) || (character > 9) )
        {
            break;
        }
        if( number > ((LARGEST - character) / 10) )
        {
            return( 0 );
        }
        number = (number * 10) + character;
        digits = 1;
        at++;
    }
    *numberP = (sign == '-')? -number: number;
    return( digits >= 0 );
}

// Reads the bounds in an array's prototype.
// Returns the number of items, LENGTH + 1 when there are too many, or -1 when the prototype is wrong.
// Notes:
// - It puts a low bound and an extent on the stack for each dimension.
// - It allocates.
static int
prototypeBounds(const word *prototypeP)
{
long low;
long extent;
long size;

    at = 0;
    size = 1;
    for( ;; )
    {
        if( !prototypeInteger(&extent) )
        {
            return( -1 );
        }
        low = 1;
        if( prototypeCharacter() == ':' )
        {
            low = extent;
            at++;
            if( !prototypeInteger(&extent) )
            {
                return( -1 );
            }
            if( (low > 0) && (extent < (low - 1)) )
            {
                return( -1 );
            }
            // The extent could be past the largest long, and such an array is too large anyway.
            if( (low < 0) && (extent > (LARGEST + low - 1)) )
            {
                extent = LARGEST;
            }
            else
            {
                extent = (extent - low) + 1;
            }
            if( extent < 0 )
            {
                return( -1 );
            }
        }
        else if( extent <= 0 )
        {
            return( -1 );
        }
        if( extent > (long)LENGTH )
        {
            extent = LENGTH + 1;
        }
        size *= extent;
        if( size > (long)LENGTH )
        {
            size = LENGTH + 1;
        }
        checkStack();
        *machine.topP = newInteger(low);
        machine.topP[1] = SMALL((int)extent);
        machine.topP += 2;
        // The prototype may have moved.
        textOf(*prototypeP, &text);
        if( at == text.length )
        {
            return( (int)size );
        }
        if( prototypeCharacter() != ',' )
        {
            return( -1 );
        }
        at++;
    }
}

// Makes an array from a prototype and the value of each item, which are two values on the stack.
// Returns it or an error.
// It allocates.
word
makeArray(word *argumentP)
{
word *firstP;
word *blockP;
word block;
word value;
int size;
int bounds;

    if( !textOf(argumentP[0], &text) )
    {
        return( ILLEGAL_TYPE );
    }
    if( IS_INTEGER(argumentP[0]) )
    {
        // The prototype that PROTOTYPE gives is a string.
        argumentP[0] = cutText(argumentP, 0, text.length);
    }
    firstP = machine.topP;
    size = prototypeBounds(argumentP);
    bounds = (int)(machine.topP - firstP);
    if( size < 0 )
    {
        machine.topP = firstP;
        return( BAD_PROTOTYPE );
    }
    if( size > ((int)LENGTH - ARRAY_HEADING - bounds) )
    {
        return( ERROR(TOO_LARGE) );
    }
    block = allocate(ARRAY | (word)(ARRAY_HEADING + bounds + size));
    machine.topP = firstP;
    blockP = BLOCK(block);
    blockP[ARRAY_PROTOTYPE] = argumentP[0];
    blockP[ARRAY_DIMENSIONS] = SMALL(bounds >> 1);
    blockP += ARRAY_BOUNDS;
    while( --bounds >= 0 )
    {
        *blockP++ = *firstP++;
    }
    value = argumentP[1];
    while( --size >= 0 )
    {
        *blockP++ = value;
    }
    return( block );
}

// Takes a block for some pairs of a table, which has an extension of 0 when the program did not say.
// It allocates.
static word
newTable(int pairs, int extension)
{
word block;
word *blockP;
int bins;

    // This gives a bin for each two to four pairs.
    bins = 1;
    while( (bins << 2) <= pairs )
    {
        bins <<= 1;
    }
    block = allocate(TABLE | (word)(TABLE_HEADING + bins + (pairs * PAIR)));
    blockP = BLOCK(block);
    blockP[TABLE_FREE] = SMALL(TABLE_BINS + bins);
    blockP[TABLE_EXTENSION] = SMALL(extension);
    blockP[TABLE_MASK] = SMALL(bins - 1);
    return( block );
}

// Returns a number that is the same for two keys that are the same.
// Those with an address, which a collection can change, all have the same one.
static int
keyNumber(word key)
{
const word *wordP;
const word *endP;
word number;
word head;

    number = key & LENGTH;
    if( IS_BLOCK(key) )
    {
        number = 0;
        wordP = BLOCK(key);
        head = *wordP;
        if( head < ARRAY )
        {
            wordP += (head < STRING)? NAME_TEXT: STRING_TEXT;
            endP = wordP + TEXT_WORDS((int)(head & LENGTH));
            while( wordP != endP )
            {
                number = (number >> 1) ^ *wordP;
                wordP++;
            }
        }
    }
    return( (int)((number ^ (number >> 7)) & LENGTH) );
}

// Puts the pair at an offset in the bin of its key, before those that are there.
static void
linkPair(word *blockP, int at)
{
word *binP;

    binP = blockP + TABLE_BINS + (keyNumber(blockP[at]) & PLAIN(blockP[TABLE_MASK]));
    blockP[at + PAIR_NEXT] = *binP;
    *binP = SMALL(at);
}

// Makes a table from its size and that of its extensions, which are two values on the stack.
// Returns it or an error.
// It allocates.
word
makeTable(const word *argumentP)
{
long pairs[2];
int which;

    for( which = 0; which < 2; which++ )
    {
        if( !toLong(argumentP[which], &pairs[which]) )
        {
            return( ILLEGAL_TYPE );
        }
    }
    for( which = 0; which < 2; which++ )
    {
        if( pairs[which] < 0 )
        {
            return( NEGATIVE_NUMBER );
        }
        if( pairs[which] > MOST_PAIRS )
        {
            return( ERROR(TOO_LARGE) );
        }
    }
    return( newTable((pairs[0] == 0)? PAIRS: (int)pairs[0], (int)pairs[1]) );
}

// Changes a table and a key, which are two values on the stack, to the place of the key's value.
// Notes:
// - It makes a pair for a key that has none, even when the value is only read, as version 3.11 does.
// - The order of the pairs is the order of the rows when the table becomes an array.
// - It allocates.
static void
pairPlace(word *argumentP)
{
const word *pairP;
word *blockP;
word block;
word key;
word other;
word head;
word at;
int number;
int extension;
int free;

    key = argumentP[1];
    head = IS_BLOCK(key)? *BLOCK(key): 0;
    number = keyNumber(key);
    block = argumentP[0];
    for( ;; )
    {
        blockP = BLOCK(block);
        at = blockP[TABLE_BINS + (number & PLAIN(blockP[TABLE_MASK]))];
        while( at != 0 )
        {
            pairP = blockP + PLAIN(at);
            other = *pairP;
            // Two blocks can be equal only when their lengths are.
            if( (other == key) || ((head != 0) && IS_BLOCK(other) && (((*BLOCK(other) ^ head) & LENGTH) == 0)
                && identical(other, key)) )
            {
                argumentP[0] = block;
                argumentP[1] = SMALL(PLAIN(at) + PAIR_VALUE);
                return;
            }
            at = pairP[PAIR_NEXT];
        }
        if( blockP[TABLE_NEXT] == 0 )
        {
            break;
        }
        block = blockP[TABLE_NEXT];
    }

    argumentP[0] = block;
    free = PLAIN(blockP[TABLE_FREE]);
    if( free == BLOCK_END(blockP) )
    {
        extension = PLAIN(blockP[TABLE_EXTENSION]);
        number = extension;
        if( number == 0 )
        {
            // A key is looked for in one block after another, so each is twice the last to keep them few.
            // The limit is there because a new block is nearly all unused.
            number = ((free - FIRST_PAIR(blockP)) / PAIR) * 2;
            if( number < PAIRS )
            {
                number = PAIRS;
            }
            if( number > MOST_ADDED )
            {
                number = MOST_ADDED;
            }
        }
        block = newTable(number, extension);
        store(argumentP[0], TABLE_NEXT, block);
        argumentP[0] = block;
        free = PLAIN(BLOCK(block)[TABLE_FREE]);
    }
    store(argumentP[0], free, argumentP[1]);
    blockP = BLOCK(argumentP[0]);
    blockP[TABLE_FREE] = SMALL(free + PAIR);
    linkPair(blockP, free);
    argumentP[1] = SMALL(free + PAIR_VALUE);
}

// Changes an array or a table and its subscripts, on the stack, to the place of an item.
// Returns NULL_STRING, FAILURE when a subscript is out of its bounds, or an error.
// It allocates.
word
itemPlace(word *argumentP, int count)
{
const word *blockP;
word index;
word head;
long number;
long low;
int dimensions;
int extent;
int from;
int offset;

    head = ((count > 0) && IS_BLOCK(argumentP[0]))? (*BLOCK(argumentP[0]) & KIND): 0;
    if( head == TABLE )
    {
        if( count != 2 )
        {
            stopRun(WRONG_COUNT);
        }
        pairPlace(argumentP);
        return( NULL_STRING );
    }
    if( head != ARRAY )
    {
        return( BAD_REFERENCE );
    }
    count--;
    for( from = count; from > 0; from-- )
    {
        if( !IS_INTEGER(argumentP[from]) && !toLong(argumentP[from], &number) )
        {
            return( ILLEGAL_TYPE );
        }
    }
    blockP = BLOCK(argumentP[0]);
    dimensions = PLAIN(blockP[ARRAY_DIMENSIONS]);
    if( count > dimensions )
    {
        stopRun(WRONG_COUNT);
    }
    offset = 0;
    for( from = dimensions; from > 0; from-- )
    {
        // A subscript that is left out is 0.
        index = (from > count)? SMALL(0): argumentP[from];
        head = blockP[(ARRAY_BOUNDS - 2) + from + from];
        extent = PLAIN(blockP[(ARRAY_BOUNDS - 1) + from + from]);
        if( (index & head & INTEGER) != 0 )
        {
            number = NUMBER(index) - NUMBER(head);
        }
        else
        {
            toLong(index, &number);
            toLong(head, &low);
            // The difference of the largest two would be too large for a long.
            if( (number < low) || ((low < 0) && (number > (LARGEST + low))) )
            {
                return( FAILURE );
            }
            number -= low;
        }
        if( (number < 0) || (number >= extent) )
        {
            return( FAILURE );
        }
        offset = (offset * extent) + (int)number;
    }
    argumentP[1] = SMALL(ARRAY_BOUNDS + dimensions + dimensions + offset);
    return( NULL_STRING );
}

// Makes an array of two columns from the pairs of a table whose values are not null.
// Returns it, or FAILURE when there is none.
// It allocates.
word
arrayOf(const word *tableP)
{
static word chars[2];
const word *blockP;
const word *pairP;
const word *endP;
word *pairsP;
word *toP;
word block;
word array;
int pairs;
int count;

    pairs = 0;
    for( block = *tableP; block != 0; block = blockP[TABLE_NEXT] )
    {
        blockP = BLOCK(block);
        endP = blockP + PLAIN(blockP[TABLE_FREE]);
        for( pairP = blockP + FIRST_PAIR(blockP); pairP != endP; pairP += PAIR )
        {
            if( pairP[PAIR_VALUE] != NULL_STRING )
            {
                pairs++;
            }
        }
    }
    if( pairs == 0 )
    {
        return( FAILURE );
    }
    if( pairs > (((int)LENGTH - ARRAY_HEADING - 4) >> 1) )
    {
        return( ERROR(TOO_LARGE) );
    }

    // The prototype is the number of pairs and ",2".
    pairsP = machine.topP;
    machine.topP += 2;
    pairsP[0] = SMALL(pairs);
    pairsP[1] = NULL_STRING;
    count = packText(chars, ",2");
    pairsP[1] = allocate(STRING | (word)count);
    copyText(BLOCK(pairsP[1]) + STRING_TEXT, 0, chars, 0, count);
    pairsP[0] = joinText(pairsP);
    if( !IS_VALUE(pairsP[0]) )
    {
        machine.topP = pairsP;
        return( pairsP[0] );
    }
    array = allocate(ARRAY | (word)(ARRAY_HEADING + 4 + pairs + pairs));
    machine.topP = pairsP;

    toP = BLOCK(array);
    toP[ARRAY_PROTOTYPE] = pairsP[0];
    toP[ARRAY_DIMENSIONS] = SMALL(2);
    toP += ARRAY_BOUNDS;
    *toP++ = SMALL(1);
    *toP++ = SMALL(pairs);
    *toP++ = SMALL(1);
    *toP++ = SMALL(2);
    pairsP = toP + pairs;
    for( block = *tableP; block != 0; block = blockP[TABLE_NEXT] )
    {
        blockP = BLOCK(block);
        endP = blockP + PLAIN(blockP[TABLE_FREE]);
        for( pairP = blockP + FIRST_PAIR(blockP); pairP != endP; pairP += PAIR )
        {
            if( pairP[PAIR_VALUE] != NULL_STRING )
            {
                *toP++ = *pairP;
                *pairsP++ = pairP[PAIR_VALUE];
            }
        }
    }
    return( array );
}

// Makes a table from an array of two columns.
// Returns it, or FAILURE when the array has another shape.
// It allocates.
word
tableOf(const word *arrayP)
{
const word *fromP;
word *blockP;
word block;
int pairs;
int first;
int at;

    fromP = BLOCK(*arrayP);
    if( (fromP[ARRAY_DIMENSIONS] != SMALL(2)) || (fromP[ARRAY_BOUNDS + 3] != SMALL(2)) )
    {
        return( FAILURE );
    }
    pairs = PLAIN(fromP[ARRAY_BOUNDS + 1]);
    if( pairs > MOST_PAIRS )
    {
        return( ERROR(TOO_LARGE) );
    }
    block = newTable(pairs, 0);
    blockP = BLOCK(block);
    first = FIRST_PAIR(blockP);
    at = first + (pairs * PAIR);
    blockP[TABLE_FREE] = SMALL(at);
    // From the last to the first, so that of two pairs with one key the first is found.
    fromP = BLOCK(*arrayP) + ARRAY_BOUNDS + 4 + pairs;
    while( at != first )
    {
        at -= PAIR;
        fromP--;
        blockP[at] = *fromP;
        blockP[at + PAIR_VALUE] = fromP[pairs];
        linkPair(blockP, at);
    }
    return( block );
}
