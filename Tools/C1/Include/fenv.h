/* fenv.h - c1's floating-point environment (C99 7.6), lib/fenv.c.
   Three exceptions are sticky flags in one word, __c1_fexc, which the
   floating package sets where it gives an error condition's answer.
   FE_OVERFLOW is set where a result past its type's range becomes the
   largest value, FE_DIVBYZERO where a nonzero value over zero does, and
   FE_INVALID where a conversion to an integer type is out of range, and
   at 0 / 0, which gives 0.
   There is no underflow flag (a result below the range is 0, silently)
   and no inexact one.
   The flags are clear at every start; nothing but these functions clears
   them.

   Under -fpcheck each condition stops in __fault instead, so no flag is
   ever set by an operation, and feholdexcept, which cannot turn the stop
   off, returns nonzero.
   feraiseexcept only sets flags; it never stops.
   The library's functions report through errno (math_errhandling is
   MATH_ERRNO), not through these flags.

   Rounding is the package's, to nearest (ties away from zero), and cannot
   be changed.
   FE_TONEAREST is the one rounding macro, fegetround returns it, and
   fesetround accepts only it.

   c1 treats every floating operation that is not a constant expression
   as FENV_ACCESS ON would, so each one runs, where the source has it, and
   raises its flags.
   A constant expression is folded as the program is compiled, its error
   condition a warning there and no flag at run time.
   #pragma STDC FENV_ACCESS is accepted and changes nothing.

   A sequence break handler's floating operations raise the same flags.
   A flag the handler raises while the main program is itself changing
   the word (in the package, or in one of these functions) may be lost.
*/

#ifndef _C1_FENV_H
#define _C1_FENV_H

/* glibc's values. */
#define FE_INVALID 01
#define FE_DIVBYZERO 04
#define FE_OVERFLOW 010
#define FE_ALL_EXCEPT 015

#define FE_TONEAREST 0

typedef int fexcept_t;

typedef struct __c1_fenv
{
    int __flags;
} fenv_t;

extern const fenv_t __c1_fedfl;
#define FE_DFL_ENV (&__c1_fedfl)

int feclearexcept(int excepts);
int fegetexceptflag(fexcept_t *flagp, int excepts);
int feraiseexcept(int excepts);
int fesetexceptflag(const fexcept_t *flagp, int excepts);
int fetestexcept(int excepts);
int fegetround(void);
int fesetround(int round);
int fegetenv(fenv_t *envp);
int feholdexcept(fenv_t *envp);
int fesetenv(const fenv_t *envp);
int feupdateenv(const fenv_t *envp);

#endif
