// console.h - whether the program uses the console.

#ifndef _CONSOLE_H
#define _CONSOLE_H

#include <stdbool.h>

struct Compiler;

bool usesConsole(struct Compiler *compP, const char *const *filesPP, int count);

#endif
