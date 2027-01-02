// compile.c - changes the text of a program, or a string of a running one, to code.
//
// It is one pass, with no tree.
// The operators waiting for their right operand are on a stack, and each part of an expression goes
// out once its operands have.
// Parentheses, calls and subscripts are marks on that stack, so nothing here calls itself.
// Code is made in machine.code and goes to a block of the heap when that is full.
// The positions kept here are counted from the start of the statement, since its code can move.
#include <string.h>
#include "snobol.h"

#define NEST 50                 // the operators and marks that can wait
#define ERROR_LIMIT 50          // the statements with errors, before the compiler gives up
#define NUMBER_COLUMN 72        // where a listing has the statements' numbers
#define NUMBER_WIDTH 5

#define HERE (machine.codeLength - start)
#define AT(position) machine.code[start + (position)]

// What waits on the stack is one of these, or the operation of a binary or a unary operator.
// Those from UNARY_NAME on are the unary operators that always mean the same.
enum waiting
{
    BOTTOM = FUNCTIONS, PARENTHESIS, FUNCTION, SUBSCRIPT,
    ASSIGNING, REPLACING,       // for the value after an equal sign
    UNARY_NAME, UNARY_EXPRESSION, UNARY_NEGATE, UNARY_KEYWORD
};

// What expression() is to compile.
enum part
{
    WHOLE, FIRST_OPERAND, AFTER_SUBJECT
};

// What operand() found.
enum found
{
    WRONG, COMPLETE, OPENED, MISSING
};

// The operators in the order of enum operation, and the four with a fixed meaning, are
//     binary   + - * / ^ . $ | & @ ~ # % ?
//     unary    + - $ ? @ ^ / # % |  and then  . * ~ &
#define VARIABLE_UNARY 10       // how many of the unary ones come before the four

// What a character can be, as bits, and above them its places among the operators, counted from 1.
#define CHARACTERS 128
#define LETTER 1
#define DIGIT 2
#define PART 4                  // in a name
#define BLANK 8
#define END 16                  // of the statement
#define TERMINATOR 32           // what can follow a number or a name
#define BREAK 64                // what cannot be part of an operand or an operator
#define BINARY(uses) (((uses) >> 8) & 017)
#define UNARY(uses) ((uses) >> 12)

#define A (LETTER | PART)
#define D (DIGIT | PART)
#define S (BLANK | TERMINATOR)
#define E (END | TERMINATOR | BREAK)
#define C (TERMINATOR | BREAK)
#define B BREAK
#define O(binary, unary) ((((binary) + 1) << 8) | (((unary) + 1) << 12))
// These are words since the compiler looks at one for each character.
// An exclamation point is another | and a backslash another ~.
static const int characterUses[CHARACTERS] =
{
    E, 0, 0, 0, 0, 0, 0, 0,
    0, S, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    S, O(7, 9), 0, O(11, 7), O(6, 2), O(12, 8), O(8, 13), 0,
    0, C, O(2, 11), O(0, 0), C, O(1, 1), PART | O(5, 10), O(3, 6),
    D, D, D, D, D, D, D, D,
    D, D, B, E, 0, B, C, O(13, 3),
    O(9, 4), A, A, A, A, A, A, A,
    A, A, A, A, A, A, A, A,
    A, A, A, A, A, A, A, A,
    A, A, A, 0, O(10, 12), C, O(4, 5), PART,
    0, A, A, A, A, A, A, A,
    A, A, A, A, A, A, A, A,
    A, A, A, A, A, A, A, A,
    A, A, A, 0, O(7, 9), 0, O(10, 12), 0,
};
#undef A
#undef D
#undef S
#undef E
#undef C
#undef B
#undef O

#define USES(c) (((c) < CHARACTERS)? characterUses[c]: 0)
#define IS(c, uses) ((USES(c) & (uses)) != 0)

// How tightly each binary operator binds, with joining last.
// An equal sign binds less than any of them.
static const unsigned char ranks[] =
{
    6, 6, 9, 8, 11, 12, 12, 3, 2, 5, 13, 7, 10, 1, 4
};

static const char badCharacter[] = "ILLEGAL CHARACTER IN ELEMENT";
static const char badBinary[] = "BINARY OPERATOR MISSING OR IN ERROR";
static const char badBreak[] = "ERRONEOUS OR MISSING BREAK CHARACTER";
static const char badEnd[] = "IMPROPERLY TERMINATED STATEMENT";
static const char badGoto[] = "ERROR IN GOTO";

static const char *messageP;    // what is wrong with the statement
static int errors;

static int at;                  // the place in the line
static int character;           // what is there, or 0 at the end of the statement's text
static word pairAt;             // the word of the line it is in, or 0
static int length;
static int previousLength;
static int ahead;               // 1 when the line is the next statement's
static int ended;               // 1 when there are no more lines
static int fromString;          // 1 when the text is a string and not lines
static int wrong;               // 1 when a statement of the string has an error
static int listing;
static int numberFirst;         // 1 when a listing has the numbers on the left

static int number;              // the statement's
static int start;               // where its code starts
static int lastAt;              // where the last operand's operation is
static int depth;               // the values the statement has on the stack so far
static int deepest;             // the most it has at one time, or more
static int tooLarge;

static int waiting[NEST];
static int entryAt[NEST];       // the function of a call, the last jump of a choice, or where the left operand's operation is
static int positionAt[NEST];
static int countAt[NEST];
static int nest;

// Notes what is wrong with the statement.
// Returns 0, for its caller to return.
static int
fail(const char *textP)
{
    messageP = textP;
    return( 0 );
}

// Returns the character at a place in the line, or 0 past its end.
static int
characterAt(int index)
{
word pair;

    if( index >= length )
    {
        return( 0 );
    }
    pair = BLOCK(machine.root[SOURCE])[STRING_TEXT + (index >> 1)];
    return( (int)(((index & 1) != 0)? (pair & LOW): (pair >> 9)) );
}

// Goes to a place in the line.
static void
moveTo(int index)
{
    at = index;
    pairAt = 0;
    if( index < length )
    {
        pairAt = BLOCK(machine.root[SOURCE])[STRING_TEXT + (index >> 1)];
    }
    character = (int)(((index & 1) != 0)? (pairAt & LOW): (pairAt >> 9));
}

// Goes to the next character of the line, which may have moved since the last one was read.
static void
advance(void)
{
    at++;
    if( (at & 1) != 0 )
    {
        // An unused last half is 0.
        character = (int)(pairAt & LOW);
        return;
    }
    pairAt = 0;
    if( at < length )
    {
        pairAt = BLOCK(machine.root[SOURCE])[STRING_TEXT + (at >> 1)];
    }
    character = (int)(pairAt >> 9);
}

// Finds or makes the name with the characters from a place in the line to where it is now.
// It allocates.
static word
nameFrom(int from)
{
    needRoom(NAME_WORDS(at - from));
    return( findName(BLOCK(machine.root[SOURCE]) + STRING_TEXT, from, at - from) );
}

// Goes past the characters up to a blank or the end of the statement.
static void
passWord(void)
{
    while( !IS(character, BLANK | END) )
    {
        advance();
    }
}

// Writes some blanks in a message.
static void
tellBlanks(int count)
{
    while( --count >= 0 )
    {
        tell(" ");
    }
}

// Lists the line just read, with a statement's number unless that is 0.
static void
listLine(int statement)
{
static struct text text;
int width;
int rest;

    if( !listing )
    {
        return;
    }
    width = 1;
    for( rest = statement; rest > 9; rest /= 10 )
    {
        width++;
    }
    textOf(machine.root[SOURCE], &text);
    tellListing(1);
    if( numberFirst )
    {
        tellBlanks(NUMBER_WIDTH - width);
        if( statement != 0 )
        {
            tellNumber(statement);
        }
        else
        {
            tell(" ");
        }
        tell("  ");
        tellText(&text);
    }
    else
    {
        tellText(&text);
        if( statement != 0 )
        {
            tellBlanks((NUMBER_COLUMN - length) + (NUMBER_WIDTH - width));
            tell(" ");
            tellNumber(statement);
        }
    }
    tellLine();
    tellListing(0);
}

// Finds a quotation mark from a place in the line on.
// Returns its place, or the length when there is none.
static int
findQuote(int from, int quote)
{
const word *startP;
const word *wordP;
const word *endP;
word low;
word high;

    startP = BLOCK(machine.root[SOURCE]) + STRING_TEXT;
    wordP = startP + (from >> 1);
    endP = startP + TEXT_WORDS(length);
    low = (word)quote;
    high = low << 9;
    if( (from & 1) != 0 )
    {
        if( (*wordP & LOW) == low )
        {
            return( from );
        }
        wordP++;
    }
    while( wordP != endP )
    {
        if( (*wordP & HIGH) == high )
        {
            return( (int)(wordP - startP) << 1 );
        }
        if( (*wordP & LOW) == low )
        {
            return( ((int)(wordP - startP) << 1) + 1 );
        }
        wordP++;
    }
    return( length );
}

// Goes on with the lines of the file whose name is next in the line, between quotes.
// Stops the run when there is no name or the file cannot be read.
// It allocates.
static void
include(void)
{
static struct text text;
int error;
int from;
int to;

    from = at + 1;
    to = ((character == '\'') || (character == '"'))? findQuote(from, character): length;
    error = BAD_INCLUDE;
    if( to != length )
    {
        machine.root[0] = cutText(&machine.root[SOURCE], from, to - from);
        machine.root[0] = trimText(&machine.root[0]);
        if( machine.root[0] != NULL_STRING )
        {
            error = includeFile(&machine.root[0]);
        }
    }
    if( error != 0 )
    {
        textOf(machine.root[SOURCE], &text);
        tellText(&text);
        tellLine();
        stopRun(error);
    }
}

// Does what a control line asks, which is nothing when it is not known.
// It allocates.
static void
control(void)
{
static struct text name;
static struct text word1;
static word chars[4];
int folding;
int from;

    moveTo(1);
    while( IS(character, BLANK) )
    {
        advance();
    }
    from = at;
    passWord();
    folding = machine.folding;
    machine.folding = 1;
    textOf(nameFrom(from), &name);
    machine.folding = folding;
    while( IS(character, BLANK) )
    {
        advance();
    }
    word1.charsP = chars;
    word1.length = packText(chars, "UNLIST");
    if( compareText(&name, &word1) == 0 )
    {
        listing = 0;
    }
    word1.length = packText(chars, "LIST");
    if( compareText(&name, &word1) == 0 )
    {
        listing = 1;
        numberFirst = ((character | ('a' - 'A')) == 'l');
    }
    word1.length = packText(chars, "EJECT");
    if( listing && (compareText(&name, &word1) == 0) )
    {
        tellListing(1);
        tell("\f");
        tellListing(0);
    }
    word1.length = packText(chars, "CASE");
    if( compareText(&name, &word1) == 0 )
    {
        machine.folding = (IS(character, DIGIT) && (character != '0'));
    }
    // This is last because it allocates, which can move the name.
    word1.length = packText(chars, "INCLUDE");
    if( compareText(&name, &word1) == 0 )
    {
        include();
    }
    // The statement before this line has ended, and what looks at the character must see that.
    moveTo(length);
}

// Reads lines up to one that is part of a statement.
// Returns 1 when it goes on with the last statement, or 0 when it starts one or there are no more.
// It allocates.
static int
nextLine(void)
{
word line;

    if( fromString )
    {
        ahead = 1;
        return( 0 );
    }
    machine.root[PREVIOUS] = machine.root[SOURCE];
    previousLength = length;
    for( ;; )
    {
        line = readLine();
        if( !IS_VALUE(line) )
        {
            if( line != FAILURE )
            {
                stopRun((int)(line ^ OPERATION));
            }
            ended = 1;
            ahead = 1;
            length = 0;
            return( 0 );
        }
        machine.root[SOURCE] = line;
        length = (line == NULL_STRING)? 0: (int)(*BLOCK(line) & LENGTH);
        at = 0;
        switch( characterAt(0) )
        {
        case '*':
            listLine(0);
            break;
        case '-':
            control();
            break;
        case '+':
        case '.':
            listLine(number);
            at = 1;
            return( 1 );
        default:
            listLine(number + 1);
            ahead = 1;
            return( 0 );
        }
    }
}

// Goes to the next character that is not a blank, in the next line when that goes on with this one.
// Returns 1 when there was a blank or an end of a line, or 0.
// It allocates.
static int
skipBlanks(void)
{
int any;

    any = 0;
    while( !ahead )
    {
        while( IS(character, BLANK) )
        {
            advance();
            any = 1;
        }
        if( character != 0 )
        {
            break;
        }
        any = 1;
        if( nextLine() )
        {
            moveTo(at);
        }
    }
    return( any );
}

// Copies the code before this statement to a block, and moves the statement's to the start.
// It allocates.
static void
flush(void)
{
word *blockP;
word block;
word name;
word next;
int position;

    if( start == 0 )
    {
        return;
    }
    block = allocate(CODE | (word)(start + 3));
    blockP = BLOCK(block);
    blockP[CODE_TYPE] = PROGRAM_CODE;
    memcpy(blockP + CODE_START, machine.code, (size_t)start * sizeof(word));
    // The next block is put after this when it is made.
    blockP[CODE_START + start] = DO(OP_NEXT);
    blockP[CODE_START + start + 1] = 0;
    if( machine.root[LAST_CODE] == 0 )
    {
        machine.root[FIRST_CODE] = block;
    }
    else
    {
        store(machine.root[LAST_CODE], BLOCK_DATA
              + (int)(*BLOCK(machine.root[LAST_CODE]) & LENGTH) - 1, block);
    }
    machine.root[LAST_CODE] = block;

    name = machine.root[LABELS];
    machine.root[LABELS] = SMALL(0);
    while( IS_BLOCK(name) )
    {
        blockP = BLOCK(name);
        next = blockP[NAME_CODE];
        position = NUMBER(blockP[NAME_OFFSET]);
        if( position < start )
        {
            store(name, NAME_CODE, block);
            blockP[NAME_OFFSET] = SMALL(position + CODE_START);
        }
        else
        {
            store(name, NAME_CODE, machine.root[LABELS]);
            blockP[NAME_OFFSET] = SMALL(position - start);
            machine.root[LABELS] = name;
        }
        name = next;
    }

    machine.codeLength -= start;
    memmove(machine.code, machine.code + start, (size_t)machine.codeLength * sizeof(word));
    start = 0;
}

// Adds a word to the code.
// It allocates, and does not need the word after that.
static void
put(word value)
{
    machine.code[machine.codeLength++] = value;
    if( machine.codeLength == CODE_BUFFER )
    {
        flush();
        if( machine.codeLength == CODE_BUFFER )
        {
            // The statement is an error, and its last word is used again.
            tooLarge = 1;
            machine.codeLength--;
        }
    }
}

// Adds a word that puts a value on the stack.
static void
putValue(word value)
{
    lastAt = HERE;
    if( ++depth > deepest )
    {
        deepest = depth;
        tooLarge |= (deepest > DEPTH);
    }
    put(value);
}

// Adds an operation that takes arguments and gives a value.
static void
putCall(int entry, int count)
{
    lastAt = HERE;
    depth -= count - 1;
    if( count < MANY )
    {
        put(CALL(entry, count));
        return;
    }
    put(CALL(entry, MANY));
    put(SMALL(count));
}

// Sets the distance in a word of the code to a later one.
static void
setDistance(int position, int target)
{
    AT(position) = SMALL(target - position);
}

// Returns 1 when a word of the code is the name of a variable, or 0.
static int
isVariable(word value)
{
    return( IS_BLOCK(value) && (*BLOCK(value) < STRING) );
}

// Changes the operand whose operation is at a position to give a place.
// Returns the word that must follow the operand's code.
static word
asPlace(int position)
{
word value;

    value = AT(position);
    depth++;
    if( isVariable(value) )
    {
        AT(position) = DO(OP_PLACE);
        return( value );
    }
    if( ((value & FORM) == OPERATION) && ((value & ENTRY) >= (word)FIRST_PLACE) )
    {
        AT(position) = value | PLACE_WANTED;
    }
    return( DO(OP_NOPLACE) );
}

// Changes the last operand to give a name.
// An expression stays as it is, since what it names is found later.
static void
wantName(void)
{
word value;

    value = AT(lastAt);
    if( isVariable(value) )
    {
        AT(lastAt) = DO(OP_NAME);
        put(value);
    }
    else if( !IS_BLOCK(value) || (*BLOCK(value) < CODE) || (*BLOCK(value) >= OTHER) )
    {
        put(asPlace(lastAt));
        put(DO(OP_MAKENAME));
    }
}

// Moves the code from a position on to a separate block, and puts that in its place as a constant.
// It allocates.
static void
cutOut(int from)
{
word *blockP;
word block;
int size;

    size = HERE - from;
    block = allocate(CODE | (word)(size + 1));
    blockP = BLOCK(block);
    blockP[CODE_TYPE] = EXPRESSION_CODE;
    memcpy(blockP + CODE_START, &AT(from), (size_t)size * sizeof(word));
    machine.codeLength = start + from;
    lastAt = from;
    put(block);
}

// Puts something on the stack to wait for its operand.
static void
hold(int what, int entry)
{
    if( nest == NEST )
    {
        tooLarge = 1;
        return;
    }
    waiting[nest] = what;
    entryAt[nest] = entry;
    positionAt[nest] = HERE;
    countAt[nest] = 0;
    nest++;
}

// Gives the operand just finished to the unary operators before it.
// It allocates.
static void
applyUnary(void)
{
int what;
int from;

    for( ;; )
    {
        what = waiting[nest - 1];
        from = positionAt[nest - 1];
        if( ((what < FIRST_UNARY) || (what >= FIRST_FUNCTION)) && (what < UNARY_NAME) )
        {
            return;
        }
        nest--;
        switch( what )
        {
        case UNARY_NAME:
            wantName();
            break;
        case UNARY_EXPRESSION:
            put(asPlace(lastAt));
            depth--;
            put(DO(OP_ENDEXPRESSION));
            cutOut(from);
            break;
        case UNARY_NEGATE:
            put(DO(OP_NEGATE));
            lastAt = HERE;
            put(DO(OP_CAUGHT));
            setDistance(from + 1, lastAt);
            // The two words that OP_CATCH left are gone when the value is there.
            depth -= 2;
            break;
        case UNARY_KEYWORD:
            if( isVariable(AT(lastAt)) )
            {
                from = findKeyword(AT(lastAt));
                AT(lastAt) = DO(OP_KEYWORD);
                put(SMALL(from));
                break;
            }
            wantName();
            putCall(OP_KEYNAMED, 1);
            break;
        case OP_CURSOR:
            wantName();
            putCall(what, 1);
            break;
        default:
            putCall(what, 1);
            break;
        }
    }
}

// Sends out the binary operators that bind their operands before a new one does.
// With FUNCTIONS for the new one, sends out all up to a mark, and the equal signs.
// It allocates.
static void
applyBinary(int next)
{
int what;
int rank;

    rank = (next == FUNCTIONS)? 0: (int)ranks[next - FIRST_BINARY];
    for( ;; )
    {
        what = waiting[nest - 1];
        if( (next == FUNCTIONS) && ((what == ASSIGNING) || (what == REPLACING)) )
        {
            nest--;
            lastAt = HERE;
            depth -= (what == ASSIGNING)? 2: 5;
            put(DO((what == ASSIGNING)? OP_STOREKEEP: OP_REPLACEKEEP));
            continue;
        }
        if( (what < FIRST_BINARY) || (what > OP_JOIN)
            || ((int)ranks[what - FIRST_BINARY] < rank)
            || (((int)ranks[what - FIRST_BINARY] == rank)
                && ((next == OP_POWER) || (next == OP_BINARY_NOT))) )
        {
            return;
        }
        nest--;
        if( (what == OP_NAMING) || (what == OP_NAMENOW) )
        {
            wantName();
        }
        putCall(what, 2);
    }
}

// Makes room for two words of code at a position, before what is already there.
// A statement that is too large keeps its code as it is, since the two words were not added to it.
// It allocates.
static void
makeRoom(int from)
{
    put(NULL_STRING);
    put(NULL_STRING);
    if( tooLarge )
    {
        return;
    }
    memmove(&AT(from + 2), &AT(from), (size_t)(HERE - from - 2) * sizeof(word));
}

// Makes the operand before an equal sign give a place, for an assignment.
// After a ? it is what was matched that is replaced, and the subject gives a place and its value.
// It allocates.
static void
equalSign(void)
{
int from;
word follows;

    // This leaves a ? that waits.
    applyBinary(OP_BINARY_AND);
    if( waiting[nest - 1] != OP_SCAN )
    {
        put(asPlace(lastAt));
        hold(ASSIGNING, 0);
        return;
    }
    from = positionAt[nest - 1];
    makeRoom(from);
    follows = asPlace(entryAt[nest - 1]);
    AT(from) = follows;
    AT(from + 1) = DO(OP_VALUEOF);
    // The match leaves two words more.
    depth += 2;
    put(DO(OP_MATCHKEEP));
    waiting[nest - 1] = REPLACING;
}

// Ends an expression of a choice that is not its last, whose mark was just taken from the stack.
// It is run with a place to go to when it fails, where the next one starts.
// It allocates.
static void
endAlternative(void)
{
int from;
int jump;

    from = positionAt[nest];
    makeRoom(from);
    AT(from) = DO(OP_CATCH);
    if( entryAt[nest] == 0 )
    {
        // OP_CATCH leaves two words on the stack, also under what this expression has put there.
        depth += 2;
        deepest += 2;
        tooLarge |= (deepest > DEPTH);
    }
    depth--;
    put(DO(OP_CHOSEN));
    put(DO(OP_JUMP));
    // Each jump has the position of the one before it until the end is known.
    jump = HERE;
    put(SMALL(entryAt[nest]));
    entryAt[nest] = jump;
    setDistance(from + 1, HERE);
    put(DO(OP_PASSED));
    positionAt[nest] = HERE;
}

// Makes the jumps of a choice, if there is one in the parentheses, go to its end.
static void
endChoice(void)
{
int jump;
int before;

    jump = entryAt[nest];
    if( jump == 0 )
    {
        return;
    }
    // This is OP_CHOSEN, since a choice gives no place.
    lastAt = jump - 2;
    depth -= 2;
    while( jump != 0 )
    {
        before = NUMBER(AT(jump));
        setDistance(jump, HERE);
        jump = before;
    }
}

// Returns the binary operator in the line and goes past it.
// It is OP_JOIN when there is none, since the blank before was the operator.
static int
binaryOperator(void)
{
int size;
int found;
int next;

    size = 1;
    found = character;
    if( (found == '*') && (characterAt(at + 1) == '*') )
    {
        size = 2;
        found = '^';
    }
    found = BINARY(USES(found));
    next = characterAt(at + size);
    if( (found == 0) || ((next != 0) && !IS(next, BLANK)) )
    {
        return( OP_JOIN );
    }
    moveTo(at + size);
    return( FIRST_BINARY - 1 + found );
}

// Compiles a string between quotes.
// Returns WRONG or COMPLETE.
// It allocates.
static int
literal(void)
{
static struct text line;
static struct text constant;
word *constantP;
word value;
int from;
int size;
int index;

    from = at + 1;
    index = findQuote(from, character);
    if( index == length )
    {
        moveTo(length);
        return( fail("UNCLOSED LITERAL") );
    }
    size = index - from;
    moveTo(index + 1);
    if( size == 0 )
    {
        putValue(NULL_STRING);
        return( COMPLETE );
    }
    // The same string may be a constant already, and its place depends on its length and its ends.
    index = (characterAt(from) + (characterAt(index - 1) << 2) + (size << 3)) & (CONSTANTS - 1);
    constantP = &machine.constant[index];
    value = *constantP;
    if( (value != 0) && ((int)(*BLOCK(value) & LENGTH) == size) )
    {
        textOf(machine.root[SOURCE], &line);
        textOf(value, &constant);
        if( hasText(&line, from, &constant) )
        {
            putValue(value);
            return( COMPLETE );
        }
    }
    value = cutText(&machine.root[SOURCE], from, size);
    *constantP = value;
    machine.constants = CONSTANTS;
    putValue(value);
    return( COMPLETE );
}

// Compiles an integer or a real.
// Returns WRONG or COMPLETE.
// It allocates.
static int
numeral(void)
{
long number;
word value;
int from;
int real;

    from = at;
    while( IS(character, DIGIT) )
    {
        advance();
    }
    real = (character == '.');
    if( real )
    {
        do
        {
            advance();
        } while( IS(character, DIGIT) );
    }
    if( !IS(character, TERMINATOR) )
    {
        return( fail(badCharacter) );
    }
    machine.root[0] = cutText(&machine.root[SOURCE], from, at - from);
    if( real )
    {
        value = realOf(machine.root[0]);
        if( !IS_VALUE(value) )
        {
            return( fail("ERRONEOUS REAL NUMBER") );
        }
        putValue(value);
        return( COMPLETE );
    }
    if( !toLong(machine.root[0], &number) )
    {
        return( fail("ERRONEOUS INTEGER") );
    }
    putValue(newInteger(number));
    return( COMPLETE );
}

// Compiles a variable, or the start of a call or of an item.
// Returns WRONG, COMPLETE or OPENED.
// It allocates.
static int
nameOperand(void)
{
word name;
int from;

    from = at;
    while( IS(character, PART) )
    {
        advance();
    }
    if( (character != '(') && (character != '<') && (character != '[') && !IS(character, TERMINATOR) )
    {
        return( fail(badCharacter) );
    }
    name = nameFrom(from);
    if( character == '(' )
    {
        hold(FUNCTION, entryOf(name));
        advance();
        return( OPENED );
    }
    if( IS(character, TERMINATOR) )
    {
        putValue(name);
        return( COMPLETE );
    }
    hold(SUBSCRIPT, OP_ITEM);
    putValue(name);
    countAt[nest - 1] = 1;
    advance();
    return( OPENED );
}

// Compiles an operand with the unary operators before it, up to a parenthesis that opens.
// It allocates.
static int
operand(void)
{
int found;

    skipBlanks();
    if( IS(character, BREAK) )
    {
        found = waiting[nest - 1];
        if( (found >= FIRST_BINARY) && (found <= OP_JOIN) )
        {
            return( fail(badEnd) );
        }
        putValue(NULL_STRING);
        return( MISSING );
    }
    while( ((found = UNARY(USES(character)) - 1) >= 0) && !IS(characterAt(at + 1), TERMINATOR) )
    {
        found = (found < VARIABLE_UNARY)? (FIRST_UNARY + found)
                : (UNARY_NAME + (found - VARIABLE_UNARY));
        hold(found, 0);
        if( found == UNARY_NEGATE )
        {
            depth += 2;
            put(DO(OP_CATCH));
            put(SMALL(0));
        }
        advance();
    }
    if( IS(character, LETTER) )
    {
        return( nameOperand() );
    }
    if( IS(character, DIGIT) )
    {
        return( numeral() );
    }
    if( (character == '\'') || (character == '"') )
    {
        return( literal() );
    }
    if( character == '(' )
    {
        hold(PARENTHESIS, 0);
        advance();
        return( OPENED );
    }
    return( fail(badCharacter) );
}

// Ends a call or an item, whose arguments are complete.
// It allocates.
static void
endCall(int entry, int count)
{
int fixed;

    fixed = fixedCount(entry);
    while( (fixed != ANY_COUNT) && (count < fixed) )
    {
        putValue(NULL_STRING);
        count++;
    }
    putCall(entry, count);
}

// Compiles an entire expression, only its first operand, or what follows a statement's subject.
// Returns 1 and stops at the character after it, or 0 when it is wrong.
// It allocates.
static int
expression(int part)
{
int found;
int blank;
int what;

    nest = 0;
    hold(BOTTOM, 0);
    if( part == AFTER_SUBJECT )
    {
        // A match is what ? does, with the subject on its left.
        hold(OP_SCAN, lastAt);
    }
    for( ;; )
    {
        found = operand();
        if( found == WRONG )
        {
            return( 0 );
        }
        // An operand can end the call or the parentheses it is in, which are then an operand.
        while( found != OPENED )
        {
            if( tooLarge )
            {
                return( 0 );
            }
            blank = 1;
            if( found == COMPLETE )
            {
                applyUnary();
                if( (part == FIRST_OPERAND) && (nest == 1) )
                {
                    return( 1 );
                }
                blank = skipBlanks();
            }
            if( !blank && (!IS(character, BREAK) || (character == '=') || (character == ':')) )
            {
                return( fail(badBinary) );
            }
            if( (character == '=') && (found == COMPLETE) )
            {
                equalSign();
                advance();
                break;
            }
            if( !IS(character, BREAK) )
            {
                what = binaryOperator();
                applyBinary(what);
                hold(what, lastAt);
                break;
            }
            applyBinary(FUNCTIONS);
            nest--;
            what = waiting[nest];
            if( what == BOTTOM )
            {
                return( 1 );
            }
            countAt[nest]++;
            if( character == ',' )
            {
                if( what == PARENTHESIS )
                {
                    endAlternative();
                }
                nest++;
                found = OPENED;
            }
            else if( (what == SUBSCRIPT)? ((character == '>') || (character == ']'))
                     : (character == ')') )
            {
                if( what == PARENTHESIS )
                {
                    endChoice();
                }
                else
                {
                    endCall(entryAt[nest], countAt[nest]);
                }
                found = COMPLETE;
            }
            else
            {
                return( fail(badBreak) );
            }
            advance();
        }
        if( tooLarge )
        {
            return( 0 );
        }
    }
}

// Compiles one goto, from the character that opens it.
// Returns 1, or 0 when it is wrong.
// It allocates.
static int
oneGoto(void)
{
int from;
int toCode;

    toCode = (character == '<') || (character == '[');
    if( !toCode && (character != '(') )
    {
        return( fail(badGoto) );
    }
    from = HERE;
    put(DO(OP_GOING));
    advance();
    if( !expression(WHOLE) )
    {
        return( 0 );
    }
    if( toCode? ((character != '>') && (character != ']')): (character != ')') )
    {
        return( fail(badGoto) );
    }
    advance();
    if( toCode )
    {
        put(DO(OP_GOTOCODE));
    }
    else if( (HERE == (from + 2)) && isVariable(AT(from + 1)) )
    {
        AT(from) = DO(OP_GOTO);
    }
    else
    {
        put(asPlace(lastAt));
        put(DO(OP_GOTONAME));
    }
    return( 1 );
}

// Compiles what follows the colon, and gives the position to go to when the statement fails.
// Returns 1, or 0 when it is wrong.
// It allocates.
static int
gotos(int *failedP)
{
int first;
int jump;

    advance();
    skipBlanks();
    *failedP = HERE;
    if( IS(character, END) )
    {
        return( 1 );
    }
    first = 0;
    jump = 0;
    if( IS(character, LETTER) )
    {
        first = character | ('a' - 'A');
        advance();
        if( first == 'f' )
        {
            jump = HERE;
            put(DO(OP_JUMP));
            put(SMALL(0));
            *failedP = HERE;
        }
        else if( first != 's' )
        {
            return( fail(badGoto) );
        }
    }
    if( !oneGoto() )
    {
        return( 0 );
    }
    skipBlanks();
    if( first == 's' )
    {
        *failedP = HERE;
    }
    else if( first == 'f' )
    {
        setDistance(jump + 1, HERE);
    }
    if( (first != 0) && !IS(character, END) )
    {
        // The second is for the other result.
        if( (character | ('a' - 'A')) != ((first == 's')? 'f': 's') )
        {
            return( fail(badGoto) );
        }
        advance();
        if( !oneGoto() )
        {
            return( 0 );
        }
        skipBlanks();
    }
    return( IS(character, END)? 1: fail(badGoto) );
}

// Compiles the object after an equal sign.
// It allocates.
static int
object(void)
{
    advance();
    return( expression(WHOLE) );
}

// Compiles a statement after its label.
// Returns 1, or 0 when it is wrong.
// It allocates.
static int
body(void)
{
int failed;
int alone;

    put(DO(OP_START));
    put(SMALL(number));
    put(SMALL(0));
    if( character != ':' )
    {
        if( IS(character, BREAK) )
        {
            return( fail("ERRONEOUS SUBJECT") );
        }
        failed = HERE;
        if( !expression(FIRST_OPERAND) )
        {
            return( 0 );
        }
        if( !skipBlanks() && !IS(character, END) )
        {
            return( fail(badBreak) );
        }
        alone = (HERE == (failed + 1)) && isVariable(AT(failed));
        if( character == '=' )
        {
            if( alone )
            {
                machine.codeLength--;
                machine.root[SUBJECT] = AT(failed);
                if( !object() )
                {
                    return( 0 );
                }
                put(DO(OP_ASSIGN));
                put(machine.root[SUBJECT]);
            }
            else
            {
                put(asPlace(lastAt));
                if( !object() )
                {
                    return( 0 );
                }
                put(DO(OP_STORE));
            }
        }
        else if( !IS(character, BREAK) )
        {
            if( character == '?' )
            {
                // SPITBOL also allows the operator here.
                binaryOperator();
            }
            if( !expression(AFTER_SUBJECT) )
            {
                return( 0 );
            }
            // The last operation is that of the entire expression, and its value is not used.
            AT(lastAt) = (AT(lastAt) == DO(OP_REPLACEKEEP))? DO(OP_REPLACEMENT): DO(OP_MATCH);
        }
        else if( alone )
        {
            // The variable is not used, so INPUT alone reads nothing.
            machine.codeLength--;
        }
        if( !IS(character, END) && (character != ':') )
        {
            return( fail(badBreak) );
        }
    }
    failed = HERE;
    if( (character == ':') && !gotos(&failed) )
    {
        return( 0 );
    }
    setDistance(2, failed);
    return( !tooLarge );
}

// Shows what is wrong with a statement of the program's.
static void
tellWrong(void)
{
static struct text text;
int marker;

    marker = at;
    textOf(machine.root[SOURCE], &text);
    if( ahead )
    {
        marker = previousLength;
        textOf(machine.root[PREVIOUS], &text);
    }
    tellText(&text);
    tellLine();
    tellBlanks(marker);
    tell("^");
    tellLine();
    tell("*** ");
    tell(tooLarge? "STATEMENT TOO LARGE": messageP);
    tellLine();
    tellLine();
    if( ++errors > ERROR_LIMIT )
    {
        stopRun(COMPILE_LIMIT);
    }
}

// Puts an operation that is an error in place of the code of a wrong statement, and goes to its end.
// It allocates.
static void
wrongStatement(void)
{
    if( !fromString )
    {
        tellWrong();
    }
    wrong = 1;
    machine.codeLength = start;
    tooLarge = 0;
    put(DO(OP_START));
    put(SMALL(number));
    put(SMALL(1));
    put(DO(OP_ERROR));
    if( ahead )
    {
        return;
    }
    while( !IS(character, END) )
    {
        advance();
    }
    if( character == 0 )
    {
        while( nextLine() )
        {
        }
    }
}

// Compiles the statement at the place in the line.
// Returns 1, or 0 when it was the one with the label END.
// It allocates.
static int
statement(void)
{
word *nameP;
word name;
int good;

    if( number < LARGEST_SMALL )
    {
        number++;
    }
    start = machine.codeLength;
    depth = 0;
    deepest = 0;
    good = 1;
    if( IS(character, LETTER | DIGIT) )
    {
        good = at;
        passWord();
        name = nameFrom(good);
        nameP = BLOCK(name);
        if( nameP[NAME_CODE] == machine.root[RETURN_LABELS] )
        {
            // These always end a function.
            good = 1;
        }
        else if( (nameP[NAME_CODE] != 0) && !fromString )
        {
            good = fail("PREVIOUSLY DEFINED LABEL");
        }
        else
        {
            // A string can give a label a new place.
            // One already among the labels in the buffer has the next of those in NAME_CODE.
            good = 1;
            if( (nameP[NAME_CODE] == 0) || (IS_BLOCK(nameP[NAME_CODE]) && (*BLOCK(nameP[NAME_CODE]) >= CODE)) )
            {
                store(name, NAME_CODE, machine.root[LABELS]);
                machine.root[LABELS] = name;
            }
            nameP[NAME_OFFSET] = SMALL(start);
            if( name == machine.root[END_LABEL] )
            {
                return( 0 );
            }
        }
    }
    else if( !IS(character, BLANK | END) )
    {
        good = fail("ERRONEOUS LABEL");
    }
    if( good )
    {
        skipBlanks();
        good = IS(character, END) || body();
    }
    if( !good )
    {
        wrongStatement();
    }
    return( 1 );
}

// Finds the operator with some characters and so many operands.
// Returns its entry, -1 when what it means is fixed, or 0 when it is not an operator.
int
findOperation(const struct text *textP, int operands)
{
int found;

    found = (textP->length > 0)? (int)(textP->charsP[0] >> 9): 0;
    if( (operands == 2) && (textP->length == 2) && (textP->charsP[0] == (((word)'*' << 9) | '*')) )
    {
        found = '^';
    }
    else if( textP->length != 1 )
    {
        return( 0 );
    }
    if( operands == 2 )
    {
        if( IS(found, BLANK) )
        {
            return( OP_JOIN );
        }
        found = BINARY(USES(found)) - 1;
        return( (found < 0)? 0: (FIRST_BINARY + found) );
    }
    found = UNARY(USES(found)) - 1;
    if( found < 0 )
    {
        return( 0 );
    }
    return( (found < VARIABLE_UNARY)? (FIRST_UNARY + found): -1 );
}

// Compiles the string being read as an expression.
// Returns the expression, or FAILURE.
// It allocates.
static word
stringExpression(void)
{
    start = 0;
    depth = 0;
    deepest = 0;
    // One character may be left, as version 3.11 allows.
    if( !expression(WHOLE) || ((at + 1) < length) )
    {
        machine.codeLength = 0;
        return( FAILURE );
    }
    put(asPlace(lastAt));
    put(DO(OP_ENDEXPRESSION));
    if( tooLarge )
    {
        machine.codeLength = 0;
        return( FAILURE );
    }
    cutOut(0);
    machine.codeLength = 0;
    return( machine.code[0] );
}

// Compiles the string being read as statements.
// Returns the first block of code, or FAILURE.
// Notes:
// - Labels before an error keep their new places.
// - It allocates.
static word
stringStatements(void)
{
word code;

    machine.root[FIRST_CODE] = 0;
    machine.root[LAST_CODE] = 0;
    while( statement() && !wrong && (character != 0) )
    {
        advance();
    }
    // The run ends when it comes to the end of the code.
    put(DO(OP_END));
    start = machine.codeLength;
    flush();
    code = wrong? FAILURE: machine.root[FIRST_CODE];
    machine.root[FIRST_CODE] = 0;
    machine.root[LAST_CODE] = 0;
    return( code );
}

// Empties the table of strings that the compiler looks among.
static void
dropConstants(void)
{
    memset(machine.constant, 0, sizeof(machine.constant));
    machine.constants = 0;
}

// Compiles a string, name or integer on the stack.
// Returns code or an expression, or FAILURE when there is an error in it.
// It allocates.
word
compileText(const word *valueP, int asExpression)
{
static struct text text;
word code;

    textOf(*valueP, &text);
    length = text.length;
    code = *valueP;
    if( !IS_BLOCK(code) || ((*BLOCK(code) & KIND) != STRING) )
    {
        code = cutText(valueP, 0, length);
    }
    machine.root[SOURCE] = code;
    fromString = 1;
    wrong = 0;
    tooLarge = 0;
    ahead = 0;
    machine.codeLength = 0;
    moveTo(0);
    code = asExpression? stringExpression(): stringStatements();
    machine.root[SOURCE] = 0;
    machine.root[PREVIOUS] = 0;
    machine.root[SUBJECT] = 0;
    tooLarge = 0;
    dropConstants();
    return( code );
}

// Ends the code with the END statement, whose line can have the label to start at.
// Sets where the program starts.
// It allocates.
static void
endStatement(void)
{
word *nameP;
int from;

    while( IS(character, BLANK) )
    {
        advance();
    }
    machine.root[SUBJECT] = 0;
    if( !IS(character, END) )
    {
        from = at;
        passWord();
        machine.root[SUBJECT] = nameFrom(from);
    }
    put(DO(OP_END));
    start = machine.codeLength;
    flush();
    machine.root[RUNNING] = machine.root[FIRST_CODE];
    machine.start = CODE_START;
    if( machine.root[SUBJECT] != 0 )
    {
        nameP = BLOCK(machine.root[SUBJECT]);
        if( !IS_BLOCK(nameP[NAME_CODE]) )
        {
            stopRun(BAD_END);
        }
        machine.root[RUNNING] = nameP[NAME_CODE];
        machine.start = NUMBER(nameP[NAME_OFFSET]);
    }
}

// Compiles the entire program.
// Leaves its first code block in root[RUNNING] and where to start in machine.start.
// It allocates.
void
compileProgram(void)
{
    machine.root[END_LABEL] = knownName("END");
    machine.root[LABELS] = SMALL(0);
    while( nextLine() )
    {
    }
    do
    {
        // This statement ended at a semicolon, or the line is the next one's.
        if( !ahead )
        {
            advance();
            if( character == '*' )
            {
                while( nextLine() )
                {
                }
            }
        }
        if( ended )
        {
            stopRun(READING_ERROR);
        }
        if( ahead )
        {
            ahead = 0;
            moveTo(0);
        }
    } while( statement() );
    machine.root[INCLUDED] = 0;
    endStatement();
    dropConstants();
}
