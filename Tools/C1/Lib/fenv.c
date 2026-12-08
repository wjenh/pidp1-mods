// fenv.c - <fenv.h>'s functions (C99 7.6) over __c1_fexc, the word of
// sticky flags the floating package sets (runtime/float.am1, under
// C1_FENV, which gen.c defines when this word is reached).
// A zeroed static, it is clear at every start, -restartable's included.
// The environment is the flags alone.
// The rounding is fixed, and there is no trap to hold off but -fpcheck's
// stop, which a program cannot turn off.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

#include <fenv.h>

int __c1_fexc;

const fenv_t __c1_fedfl = { 0 };

// Clear the flags named.
int
feclearexcept(int excepts)
{
    __c1_fexc &= ~(excepts & FE_ALL_EXCEPT);
    return 0;
}

// Store the flags named, as they stand.
int
fegetexceptflag(fexcept_t *flagp, int excepts)
{
    *flagp = (__c1_fexc & excepts & FE_ALL_EXCEPT);
    return 0;
}

// Set the flags named; never stops, -fpcheck or not.
int
feraiseexcept(int excepts)
{
    __c1_fexc |= (excepts & FE_ALL_EXCEPT);
    return 0;
}

// Set the flags named to their states in *flagp, raising nothing else.
int
fesetexceptflag(const fexcept_t *flagp, int excepts)
{
    excepts &= FE_ALL_EXCEPT;
    __c1_fexc = ((__c1_fexc & ~excepts) | (*flagp & excepts));
    return 0;
}

// Which of the flags named are set.
int
fetestexcept(int excepts)
{
    return (__c1_fexc & excepts & FE_ALL_EXCEPT);
}

// The rounding, the package's only one, to nearest.
int
fegetround(void)
{
    return FE_TONEAREST;
}

// 0 for the one rounding there is, nonzero for any other.
int
fesetround(int round)
{
    return (round != FE_TONEAREST);
}

int
fegetenv(fenv_t *envp)
{
    envp->__flags = __c1_fexc;
    return 0;
}

// Save the environment and clear the flags.
// Returns 0, or 1 under -fpcheck, where an error condition still stops, so
// nonstop handling cannot be installed.
int
feholdexcept(fenv_t *envp)
{
    envp->__flags = __c1_fexc;
    __c1_fexc = 0;
#ifdef __C1_FPCHECK
    return 1;
#else
    return 0;
#endif
}

int
fesetenv(const fenv_t *envp)
{
    __c1_fexc = (envp->__flags & FE_ALL_EXCEPT);
    return 0;
}

// Install *envp, then raise again the flags that were set before.
int
feupdateenv(const fenv_t *envp)
{
int was;

    was = __c1_fexc;
    __c1_fexc = ((envp->__flags | was) & FE_ALL_EXCEPT);
    return 0;
}
