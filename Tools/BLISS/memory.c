// memory.c - memory that lasts for the entire compilation.
// The tree, the names and the messages are never freed one at a time.
// They are taken from an arena, and the arena is freed as the compiler ends.

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "memory.h"

#define BLOCK_BYTES 65536
#define ALIGNMENT 16

struct ArenaBlock
{
    ArenaBlock *nextP;
    size_t used;
    size_t size;
    _Alignas(ALIGNMENT) char bytes[];
};

// Ends the compiler when the host has no memory left.
static void
outOfMemory(void)
{
    fprintf(stderr, "bliss: fatal: out of memory\n");
    exit(2);
}

// Returns size bytes, all zero, that last until arenaFree().
void *
arenaAlloc(Arena *arenaP, size_t size)
{
ArenaBlock *blockP;
size_t blockSize;
void *resultP;

    size = ((size + ALIGNMENT) - 1) & ~(size_t)(ALIGNMENT - 1);
    blockP = arenaP->blocksP;
    if( !blockP || ((blockP->size - blockP->used) < size) )
    {
        blockSize = (size > BLOCK_BYTES)?size:BLOCK_BYTES;
        if( !(blockP = calloc(1, sizeof(ArenaBlock) + blockSize)) )
        {
            outOfMemory();
        }
        blockP->size = blockSize;
        blockP->nextP = arenaP->blocksP;
        arenaP->blocksP = blockP;
    }
    resultP = blockP->bytes + blockP->used;
    blockP->used += size;
    return( resultP );
}

// Returns a copy of length bytes of text, with a zero byte after them.
char *
arenaText(Arena *arenaP, const char *textP, size_t length)
{
char *copyP;

    copyP = arenaAlloc(arenaP, length + 1);
    memcpy(copyP, textP, length);
    return( copyP );
}

// Returns text made as printf() makes it.
char *
arenaPrint(Arena *arenaP, const char *fmtP, ...)
{
va_list args;
int length;
char *textP;

    va_start(args, fmtP);
    length = vsnprintf(NULL, 0, fmtP, args);
    va_end(args);
    textP = arenaAlloc(arenaP, (size_t)length + 1);
    va_start(args, fmtP);
    vsnprintf(textP, (size_t)length + 1, fmtP, args);
    va_end(args);
    return( textP );
}

// Frees everything taken from the arena.
void
arenaFree(Arena *arenaP)
{
ArenaBlock *blockP;

    while( (blockP = arenaP->blocksP) )
    {
        arenaP->blocksP = blockP->nextP;
        free(blockP);
    }
}

// Returns the array, moved if necessary, with room for at least needed items.
// The caller frees it with free().
void *
growArray(void *arrayP, size_t *capacityP, size_t needed, size_t itemSize)
{
size_t capacity;

    if( needed <= *capacityP )
    {
        return( arrayP );
    }
    capacity = *capacityP?*capacityP:16;
    while( capacity < needed )
    {
        capacity *= 2;
    }
    if( !(arrayP = realloc(arrayP, capacity * itemSize)) )
    {
        outOfMemory();
    }
    *capacityP = capacity;
    return( arrayP );
}
