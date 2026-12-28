// where.h - finding the source line of an address in a program.

#ifndef _WHERE_H
#define _WHERE_H

#include "memory.h"

int whereIs(Arena *arenaP, const char *addressP, const char *programP);

#endif
