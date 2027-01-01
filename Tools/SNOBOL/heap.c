// heap.c - the blocks of SNOBOL4's heap, and the collector.
//
// The heap is one run of words.
// Blocks are taken from its low end and never change their order, so the newest are always the last.
// A collection marks what can be reached, gives each marked block its new address, corrects every
// pointer, and moves the blocks down.
// Usually only the blocks made since the last collection are collected.
// The older ones are then neither marked nor moved.
// Their pointers to new blocks are found by looking at the blocks, names among them, that were changed
// since the last collection.
// Those are linked through BLOCK_MARK, which has no other use between collections.
// A new name is put before the others in its bin, so the new ones are found without looking at the old.
//
// Three names can be defined when compiling, for tests on the host:
//     CHECK     checks every word a collection meets, and guards the free part of the heap
//     STRESS    makes every call of needRoom collect, and moves every block each time
//     YOUNG=n   collects after n words, so 1 collects the young blocks at nearly every call
#include <stdlib.h>
#include "snobol.h"

#ifdef __c1__
#include <pdp1/heap.h>
#pragma heap(all)
#else
#include <stdio.h>
#if defined(CHECK) && defined(__SANITIZE_ADDRESS__)
#include <sanitizer/asan_interface.h>
#endif
#endif

#ifndef YOUNG
#define YOUNG 2000              // the words made between collections
#endif
#define LAST 1u                 // ends a list linked by BLOCK_MARK

#define SPACE 65536             // the host's, in words
#define HALF (SPACE / 2)

struct machine machine;

static int heapStart;
static int heapEnd;
static int youngStart;          // where the blocks made since the last collection start
static int limit;               // where the next collection is due
static int tight;               // 1 when the next collection must be of the entire heap
static word changed;            // the list of blocks given a pointer since the last collection
static int redefined;           // 1 when a function has been given a definition since then

// The am1 of markWords and correctWords uses these, so all are in one bank.
// Any bank would do, and most of the collector is in this one.
#ifdef IN_AM1
#pragma bank(2)
static int markAt;              // what makes the address of a block's mark from its distance to collectStart
#endif
static int collectStart;        // where the ones being collected start
static word toLook;             // the list of marked blocks whose pointers are still to be marked
#ifdef IN_AM1
#pragma bank(auto)
#endif

#ifndef __c1__
word *space;
#endif

#ifdef CHECK
static unsigned char isBlock[SPACE];
static int roomEnd;             // the end of the room needRoom made

// Reports a fault in the heap and stops.
static void
badHeap(const char *whatP, word value)
{
    fprintf(stderr, "heap: %s %o\n", whatP, value);
    abort();
}

// Checks that a word has one of the forms of a value or an operation, and that an address is a block's.
static void
checkWord(word value)
{
    if( (value > WORD) || (value == WORD) )
    {
        badHeap("not a word", value);
    }
    if( IS_BLOCK(value) && !isBlock[value] )
    {
        badHeap("no block at", value);
    }
}

// Lets words of the heap be used, or not, where the compiler checks addresses.
static void
guard(int from, int to, int usable)
{
#ifdef __SANITIZE_ADDRESS__
    if( usable )
    {
        ASAN_UNPOISON_MEMORY_REGION(space + from, (size_t)(to - from) * sizeof(word));
    }
    else
    {
        ASAN_POISON_MEMORY_REGION(space + from, (size_t)(to - from) * sizeof(word));
    }
#else
    (void)from;
    (void)to;
    (void)usable;
#endif
}
#define CHECK_WORD(value) checkWord(value)
#else
#define CHECK_WORD(value)
#endif

// Returns the words of a block with the given first word.
static int
sizeOf(word head)
{
#ifdef IN_AM1
int size;

    // Taking STRING from a string's first word leaves its length.
    __asm("       lac %head\n"
          "       spa\n"
          "       jmp other\n"
          "       sub [0300000]           // ARRAY\n"
          "       sma\n"
          "       jmp other\n"
          "       add [0100000]           // ARRAY less STRING\n"
          "       spa\n"
          "       jmp name\n"
          "       add [1]\n"
          "       sar 1s\n"
          "       add [2]                 // STRING_TEXT\n"
          "       jmp done\n"
          "name,  lac %head\n"
          "       and [0077777]\n"
          "       add [1]\n"
          "       sar 1s\n"
          "       add [7]                 // NAME_TEXT\n"
          "       jmp done\n"
          "other, lac %head\n"
          "       and [0077777]\n"
          "       add [2]                 // BLOCK_DATA\n"
          "done,  dac %size");
    return( size );
#else
int length;

    length = (int)(head & LENGTH);
    if( head < STRING )
    {
        return( NAME_WORDS(length) );
    }
    if( head < ARRAY )
    {
        return( STRING_TEXT + TEXT_WORDS(length) );
    }
    return( BLOCK_DATA + length );
#endif
}

// Returns how many words of a block's data can point to blocks.
// A name's are its value and its label's code.
// The next name in its bin is left out, since the bins do not keep a name alive.
static int
pointerWords(const word *blockP)
{
word head;

    head = blockP[BLOCK_HEAD];
    if( head < STRING )
    {
        return( NAME_OFFSET - BLOCK_DATA );
    }
    if( (head < ARRAY) || ((head >= OTHER) && (blockP[OTHER_TYPE] < OTHER_POINTERS)
        && IS_INTEGER(blockP[OTHER_TYPE])) )
    {
        return( 0 );
    }
    return( (int)(head & LENGTH) );
}

#ifdef IN_AM1
#pragma bank(2)
#endif
// Marks the blocks that some words point to.
// One that can hold pointers goes on the list to look into.
static void
markWords(word *wordP, int count)
{
#ifdef IN_AM1
const word *endP;
word *markP;
word *headP;

    // An integer is below 0, and null and an old block are before collectStart.
    // An operation is past every address, and markAt makes it overflow to below 0.
    // markAt leaves bit 0200000 in an address, which an indirect reference does not use.
    __asm("       lac %wordP\n"
          "       add %count\n"
          "       dac %endP\n"
          "       sad %wordP\n"
          "       jmp done\n"
          "next,  lac i %wordP\n"
          "       spa\n"
          "       jmp step\n"
          "       sub %collectStart\n"
          "       spa\n"
          "       jmp step\n"
          "       add %markAt\n"
          "       spa\n"
          "       jmp step\n"
          "       dac %markP\n"
          "       lac i %markP\n"
          "       sza\n"
          "       jmp step\n"
          // The kinds from ARRAY on go on the list.
          "       law i 1\n"
          "       add %markP\n"
          "       dac %headP\n"
          "       lac i %headP\n"
          "       spa\n"
          "       jmp look\n"
          "       sub [0300000]\n"
          "       sma\n"
          "       jmp look\n"
          "       law 1                   // LAST\n"
          "       dac i %markP\n"
          "       jmp step\n"
          "look,  lac %toLook\n"
          "       dac i %markP\n"
          "       lac i %wordP\n"
          "       dac %toLook\n"
          "step,  idx %wordP\n"
          "       sas %endP\n"
          "       jmp next\n"
          "done,  szo i spa sma           // clears the overflow");
#else
const word *endP;
word value;
word *blockP;

    for( endP = wordP + count; wordP != endP; wordP++ )
    {
        value = *wordP;
        CHECK_WORD(value);
        if( ((value & FORM) == 0) && ((int)value >= collectStart) )
        {
            blockP = BLOCK(value);
            if( blockP[BLOCK_MARK] == 0 )
            {
                // A name that has anything to look into is marked through its bin.
                if( blockP[BLOCK_HEAD] < ARRAY )
                {
                    blockP[BLOCK_MARK] = LAST;
                }
                else
                {
                    blockP[BLOCK_MARK] = toLook;
                    toLook = value;
                }
            }
        }
    }
#endif
}

// Changes some words that point to moved blocks to the new addresses.
static void
correctWords(word *wordP, int count)
{
#ifdef IN_AM1
const word *endP;
word *markP;

    // The tests are those of markWords.
    __asm("       lac %wordP\n"
          "       add %count\n"
          "       dac %endP\n"
          "       sad %wordP\n"
          "       jmp done\n"
          "next,  lac i %wordP\n"
          "       spa\n"
          "       jmp step\n"
          "       sub %collectStart\n"
          "       spa\n"
          "       jmp step\n"
          "       add %markAt\n"
          "       spa\n"
          "       jmp step\n"
          "       dac %markP\n"
          "       lac i %markP\n"
          "       dac i %wordP\n"
          "step,  idx %wordP\n"
          "       sas %endP\n"
          "       jmp next\n"
          "done,  szo i spa sma           // clears the overflow");
#else
const word *endP;
word value;

    for( endP = wordP + count; wordP != endP; wordP++ )
    {
        value = *wordP;
        if( ((value & FORM) == 0) && ((int)value >= collectStart) )
        {
            *wordP = BLOCK(value)[BLOCK_MARK];
        }
    }
#endif
}
#ifdef IN_AM1
#pragma bank(auto)
#endif

// Does the same work on every root but the names.
// It is called once to mark and once to correct, so a root added here is in both.
// The definitions are many and seldom change, and those that have not cannot have the address of a new block.
static void
eachRoot(void (*workP)(word *, int))
{
word *blockP;
word block;

    workP(machine.stackP, (int)(machine.topP - machine.stackP));
    workP(machine.historyP, (int)(machine.stackEndP - machine.historyP));
    workP(machine.root, ROOTS);
    if( redefined || (collectStart == heapStart) )
    {
        workP(machine.definition, machine.functions);
    }
    workP(machine.code, machine.codeLength);
    workP(machine.constant, machine.constants);
    workP(machine.association, machine.associations * 2);
    workP(machine.fileName, UNITS);
    for( block = changed; block != LAST; block = blockP[BLOCK_MARK] )
    {
        blockP = BLOCK(block);
        workP(blockP + BLOCK_DATA, pointerWords(blockP));
    }
}

// Takes the blocks from an address on off the list of changed ones.
static void
dropChanged(int from)
{
word *blockP;
word block;
word next;

    block = changed;
    changed = LAST;
    while( block != LAST )
    {
        blockP = BLOCK(block);
        next = blockP[BLOCK_MARK];
        blockP[BLOCK_MARK] = 0;
        if( (int)block < from )
        {
            blockP[BLOCK_MARK] = changed;
            changed = block;
        }
        block = next;
    }
}

// Marks each name that must live though nothing points to it, and what it points to.
// Such a name has a value, a label, a function or a flag.
// The names that are not being collected come after the others in a bin, or are 0 at its end.
static void
markNames(void)
{
word *binP;
word *nameP;
word name;

    for( binP = machine.bin; binP < &machine.bin[BINS]; binP++ )
    {
        for( name = *binP; (int)name >= collectStart; name = nameP[NAME_NEXT] )
        {
            CHECK_WORD(name);
            nameP = BLOCK(name);
            if( (nameP[NAME_VALUE] | nameP[NAME_CODE] | nameP[NAME_FUNCTION]
                 | (nameP[BLOCK_HEAD] & KIND)) != 0 )
            {
                nameP[BLOCK_MARK] = LAST;
                markWords(nameP + BLOCK_DATA, NAME_OFFSET - BLOCK_DATA);
            }
        }
    }
}

// Takes the dead names out of the bins, and corrects the links of the others.
static void
keepNames(void)
{
word *binP;
word *linkP;
word *nameP;
word name;

    for( binP = machine.bin; binP < &machine.bin[BINS]; binP++ )
    {
        linkP = binP;
        for( name = *linkP; (int)name >= collectStart; name = nameP[NAME_NEXT] )
        {
            nameP = BLOCK(name);
            if( nameP[BLOCK_MARK] != 0 )
            {
                *linkP = nameP[BLOCK_MARK];
                linkP = &nameP[NAME_NEXT];
            }
        }
        *linkP = name;
    }
}

// Gives each marked block its new address.
// The dead blocks between two marked ones are made into one, whose first word has all their words.
static void
setPlaces(int to)
{
word *blockP;
word *deadP;
const word *toP;
const word *endP;
int size;

    deadP = NULL;
    toP = BLOCK(to);
    endP = BLOCK(machine.nextFree);
    for( blockP = BLOCK(collectStart); blockP != endP; blockP += size )
    {
        size = sizeOf(*blockP);
        if( blockP[BLOCK_MARK] != 0 )
        {
            blockP[BLOCK_MARK] = VALUE(toP);
            toP += size;
            if( deadP != NULL )
            {
                *deadP = (word)(blockP - deadP);
                deadP = NULL;
            }
        }
        else
        {
#ifdef CHECK
            isBlock[ADDRESS(blockP)] = 0;
#endif
            if( deadP == NULL )
            {
                deadP = blockP;
            }
        }
    }
    if( deadP != NULL )
    {
        *deadP = (word)(endP - deadP);
    }
}

// Corrects the pointers in the marked blocks.
static void
correctBlocks(void)
{
word *blockP;
const word *endP;
int size;

    endP = BLOCK(machine.nextFree);
    for( blockP = BLOCK(collectStart); blockP != endP; blockP += size )
    {
        size = (int)*blockP;
        if( blockP[BLOCK_MARK] != 0 )
        {
            size = sizeOf(*blockP);
            correctWords(blockP + BLOCK_DATA, pointerWords(blockP));
        }
    }
}

// Moves the marked blocks to their new addresses and clears their marks.
// The first goes to the address given.
// A dead block's first word has the distance to the next marked one, or to the end.
static void
moveBlocks(int to)
{
word *fromP;
const word *endP;
const word *lastP;
word *toP;
word *blockP;

    fromP = BLOCK(collectStart);
    toP = BLOCK(to);
    lastP = BLOCK(machine.nextFree);
    while( fromP != lastP )
    {
        if( fromP[BLOCK_MARK] == 0 )
        {
            fromP += (int)*fromP;
        }
        else
        {
            endP = fromP + sizeOf(*fromP);
            blockP = toP;
#ifdef CHECK
            isBlock[ADDRESS(fromP)] = 0;
            isBlock[ADDRESS(blockP)] = 1;
#endif
            if( toP == fromP )
            {
                fromP = BLOCK(ADDRESS(endP));
                toP = fromP;
            }
            else
            {
                do
                {
                    *toP = *fromP;
                    toP++;
                    fromP++;
                } while( fromP != endP );
            }
            blockP[BLOCK_MARK] = 0;
        }
    }
    machine.nextFree = ADDRESS(toP);
}

#ifdef CHECK
// Checks every pointer in the heap, including those of the old blocks.
// One that was stored and not noted leads to where a block was.
static void
checkHeap(void)
{
const word *blockP;
word name;
int block;
int bin;
int at;

    for( block = heapStart; block < machine.nextFree; block += sizeOf(*blockP) )
    {
        if( !isBlock[block] )
        {
            badHeap("lost at", (word)block);
        }
        blockP = BLOCK(block);
        for( at = pointerWords(blockP); --at >= 0; )
        {
            checkWord(blockP[BLOCK_DATA + at]);
        }
    }
    for( bin = 0; bin < BINS; bin++ )
    {
        for( name = machine.bin[bin]; name != 0; name = BLOCK(name)[NAME_NEXT] )
        {
            checkWord(name);
        }
    }
}
#endif

// Collects the blocks from an address on.
static void
collect(int start)
{
word *blockP;
int to;
#ifdef STRESS
int oldEnd;
#endif

    collectStart = start;
#ifdef IN_AM1
    markAt = start + (int)OPERATION + BLOCK_MARK;
#endif
    // Of the changed blocks only those that are not collected need to be known.
    dropChanged(start);
    if( start == heapStart )
    {
        machine.fullCollections++;
    }
    else
    {
        machine.youngCollections++;
    }
    to = start;
#ifdef STRESS
    // The blocks go to the half of the space not in use, so every address kept by mistake is wrong.
    oldEnd = machine.nextFree;
    to = (start < HALF)? (start + HALF): (start - HALF);
    guard(to, to + (heapEnd - heapStart), 1);
#endif

    toLook = LAST;
    eachRoot(markWords);
    markNames();
    while( toLook != LAST )
    {
        blockP = BLOCK(toLook);
        toLook = blockP[BLOCK_MARK];
        markWords(blockP + BLOCK_DATA, pointerWords(blockP));
    }

    setPlaces(to);
    eachRoot(correctWords);
    redefined = 0;
    keepNames();
    correctBlocks();
    moveBlocks(to);
    dropChanged(0);

#ifdef STRESS
    while( --oldEnd >= start )
    {
        space[oldEnd] = WORD;
    }
    guard(start, start + (heapEnd - heapStart), 0);
    heapEnd += to - start;
    heapStart = to;
#endif
    youngStart = machine.nextFree;
#ifdef CHECK
    checkHeap();
    guard(machine.nextFree, heapEnd, 0);
#endif
}

// Sets where the next collection is due, with room for some words before it.
static void
setLimit(int words)
{
int left;

    left = heapEnd - machine.nextFree;
    tight = (left < YOUNG);
    if( words < YOUNG )
    {
        words = YOUNG;
    }
    limit = (left > words)? (machine.nextFree + words): heapEnd;
}

// Takes the heap and the stack, and makes both empty.
// On the PDP-1 they are all the words the program leaves free.
// On the host the heap has the number of words given.
void
startHeap(int words)
{
#ifdef __c1__
char *runP;

    free(machine.stackP);
    // The free words can be in more than one run, and heap_free counts them all.
    words = (int)heap_free();
    runP = 0;
    while( (words > STACK) && ((runP = malloc((unsigned)words * 2)) == 0) )
    {
        words -= 32;
    }
    if( runP == 0 )
    {
        stopRun(NO_STORAGE);
    }
    machine.stackP = (word *)runP;
    heapStart = ADDRESS(machine.stackP) + STACK;
    heapEnd = (heapStart - STACK) + words;
#else
    free(space);
    free(machine.stackP);
    space = calloc(SPACE, sizeof(word));
    machine.stackP = calloc(STACK, sizeof(word));
    if( (space == NULL) || (machine.stackP == NULL) )
    {
        stopRun(NO_STORAGE);
    }
#ifdef STRESS
    if( words > (HALF - 2) )
    {
        words = HALF - 2;
    }
#endif
    // No block can have the address LAST.
    heapStart = (int)LAST + 1;
    heapEnd = heapStart + words;
#endif
    machine.topP = machine.stackP;
    machine.stackEndP = machine.stackP + STACK;
    machine.historyP = machine.stackEndP;
    machine.nextFree = heapStart;
    youngStart = heapStart;
    changed = LAST;
    setLimit(0);
#ifdef CHECK
    guard(0, SPACE, 0);
#endif
}

// Collects until there is room for some words, or stops the run.
static void
makeRoom(int words)
{
int whole;

    whole = tight;
    if( !whole )
    {
        collect(youngStart);
        whole = ((heapEnd - machine.nextFree) < words);
    }
    if( whole )
    {
        collect(heapStart);
        if( (heapEnd - machine.nextFree) < words )
        {
            stopRun(NO_STORAGE);
        }
    }
    setLimit(words);
}

// Makes sure that blocks of so many words in all can be taken with no collection.
// It allocates.
void
needRoom(int words)
{
#ifdef STRESS
    tight = 1;
    makeRoom(words);
#else
    if( (limit - machine.nextFree) < words )
    {
        makeRoom(words);
    }
#endif
#ifdef CHECK
    roomEnd = machine.nextFree + words;
    guard(machine.nextFree, roomEnd, 1);
#endif
}

// Takes the next free words as a block, and returns its address.
static word
startBlock(word head, int words)
{
word *wordP;
const word *endP;
int block;

    block = machine.nextFree;
    machine.nextFree += words;
#ifdef CHECK
    if( machine.nextFree > roomEnd )
    {
        badHeap("no room asked for", head);
    }
    isBlock[block] = 1;
#endif
    wordP = BLOCK(block);
    *wordP = head;
    wordP[BLOCK_MARK] = 0;
#ifdef CHECK
    if( ((head & KIND) == PATTERN) || ((head & KIND) == CODE) )
    {
        // A word that its maker leaves out is then found by the next collection.
        for( endP = wordP + words; --endP > (wordP + BLOCK_MARK); )
        {
            space[ADDRESS(endP)] = WORD;
        }
    }
#endif
    if( (head >= ARRAY) && ((head < PATTERN) || (head >= OTHER)) )
    {
        endP = wordP + words;
        wordP += BLOCK_DATA;
        while( wordP != endP )
        {
            *wordP = 0;
            wordP++;
        }
    }
    return( (word)block );
}

// Takes a block that needRoom has made room for, and returns its address.
// The data of an array, a table or an OTHER block is 0.
// That of the rest is not set, and its maker must put in all of it before anything else allocates.
word
takeBlock(word head)
{
    return( startBlock(head, sizeOf(head)) );
}

// Makes room for one block and takes it, as takeBlock does.
// It allocates.
word
allocate(word head)
{
int words;

    words = sizeOf(head);
    needRoom(words);
    return( startBlock(head, words) );
}

// Notes that a block has been given a pointer, for the next collection.
// Its BLOCK_MARK must be 0, or it has been noted already.
void
noteChange(word block)
{
    BLOCK(block)[BLOCK_MARK] = changed;
    changed = block;
}

// Puts a value in a field of a block that may be older than it.
// Any block needs this, or GIVE_NAME, once something has been allocated after it.
void
store(word block, int offset, word value)
{
word *blockP;

    blockP = BLOCK(block);
    blockP[offset] = value;
    if( ((int)block < youngStart) && (blockP[BLOCK_MARK] == 0) && ((value & FORM) == 0)
        && ((int)value >= youngStart) )
    {
        noteChange(block);
    }
}

// Collects the entire heap, and returns the words then free.
// It allocates.
int
collectAll(void)
{
    collect(heapStart);
    setLimit(0);
    return( heapEnd - machine.nextFree );
}

// Gives an entry of the table of functions its definition.
void
setDefinition(int entry, word value)
{
    machine.definition[entry] = value;
    redefined = 1;
}
