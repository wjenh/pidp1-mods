// memory.h - memory that lasts for the entire compilation.

#ifndef _MEMORY_H
#define _MEMORY_H

#include <stddef.h>

typedef struct ArenaBlock ArenaBlock;

typedef struct Arena
{
    ArenaBlock *blocksP;
} Arena;

void *arenaAlloc(Arena *arenaP, size_t size);
char *arenaText(Arena *arenaP, const char *textP, size_t length);
char *arenaPrint(Arena *arenaP, const char *fmtP, ...) __attribute__((format(printf, 2, 3)));
void arenaFree(Arena *arenaP);
void *growArray(void *arrayP, size_t *capacityP, size_t needed, size_t itemSize);

#endif
