/* stdlib.h - c1's general utilities, abs, labs, div and ldiv, the
   conversions atoi, atol, atof, strtol, strtoul, strtod, strtof and
   strtold, a pseudo-random generator, qsort and bsearch, and the ends of
   a program.
   exit(status) runs the functions atexit registered, last first, then
   leaves status in the start-up code's word __status, as a return from
   main does, and halts.
   Continue halts again.
   _Exit halts the same way without running them.
   abort is fault 6, as __fault reports it, and runs none.
   strtod reads C's decimal floating form, rounded once, half away from
   zero, as a constant in source is.
   A value past the range sets errno to ERANGE and gives HUGE_VAL, signed,
   and a value below the range sets ERANGE and gives 0.
   strtof and strtold are strtod, since float converts from double and
   long double is double.
   strtol and strtoul past their range set errno to ERANGE and give
   LONG_MIN, LONG_MAX or ULONG_MAX.
   qsort is a heap sort, using no recursion stack.
   There is no environment and no command processor.
   getenv returns the value given for a name, compared exactly, and NULL
   for any other name.
   A value is given by $NAME=value at the prompt of a program with
   #pragma args, else by c1's -env NAME=value, else by the program's
   #pragma env("NAME", "value").
   system(NULL) returns 0 and system of a command -1.
   A char is an entire character, so MB_CUR_MAX is 1 and the multibyte
   functions are not provided.

   malloc, calloc, realloc and free share the heap c1 sets aside when a
   program reaches them.
   It is 1024 words unless #pragma heap names its size, its bank, or all,
   which takes every word left free.
   A request of n chars is (n + 1) / 2 words and a header word.
   The pointer returned serves any type.
   Failure returns NULL with errno ENOMEM.
   malloc(0) returns a distinct block.
   realloc(p, 0) frees p and returns NULL.
   <pdp1/heap.h>'s heap_free returns the words free.

   16-Dec-2026 claude - comments cleaned for the release.
   19-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_STDLIB_H
#define _C1_STDLIB_H

#include <stddef.h>

#define RAND_MAX 0377777
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define MB_CUR_MAX 1

typedef struct __c1_div
{
    int quot;
    int rem;
} div_t;

typedef struct __c1_ldiv
{
    long quot;
    long rem;
} ldiv_t;

int abs(int n);
long labs(long n);
div_t div(int num, int denom);
ldiv_t ldiv(long num, long denom);
int atoi(const char *s);
long atol(const char *s);
double atof(const char *s);
double strtod(const char *s, char **endp);
float strtof(const char *s, char **endp);
long double strtold(const char *s, char **endp);
long strtol(const char *s, char **endp, int base);
unsigned long strtoul(const char *s, char **endp, int base);
int rand(void);
void srand(unsigned seed);
void qsort(void *base, size_t n, size_t size, int (*compar)(const void *, const void *));
void *bsearch(const void *key, const void *base, size_t n, size_t size, int (*compar)(const void *, const void *));
void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);
int atexit(void (*func)(void));
void exit(int status);
void _Exit(int status);
void abort(void);
char *getenv(const char *name);
int system(const char *command);

#endif
