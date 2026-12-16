// fenv.c - <fenv.h>'s functions (C99 7.6) over __c1_fexc, the word of
// sticky flags the floating package sets.
// The package, Runtime/float.am1, sets them under C1_FENV, which gen.c
// defines when this word is reached.
// A zeroed static, it is clear at every start, -restartable's included.
// The environment is the flags alone.
// The rounding is fixed, and there is no trap to hold off but -fpcheck's
// stop, which a program cannot turn off.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <fenv.h>

int __c1_fexc;

const fenv_t __c1_fedfl = { 0 };

// Clears the flags named and returns 0.
int
feclearexcept(int excepts)
{
    __c1_fexc &= ~(excepts & FE_ALL_EXCEPT);
    return 0;
}

// Stores the flags named, as they stand, and returns 0.
int
fegetexceptflag(fexcept_t *flagp, int excepts)
{
    *flagp = (__c1_fexc & excepts & FE_ALL_EXCEPT);
    return 0;
}

// Sets the flags named and returns 0.
// It never stops, under -fpcheck or not.
int
feraiseexcept(int excepts)
{
    __c1_fexc |= (excepts & FE_ALL_EXCEPT);
    return 0;
}

// Sets the flags named to their states in *flagp, raising nothing else,
// and returns 0.
int
fesetexceptflag(const fexcept_t *flagp, int excepts)
{
    excepts &= FE_ALL_EXCEPT;
    __c1_fexc = ((__c1_fexc & ~excepts) | (*flagp & excepts));
    return 0;
}

// Returns which of the flags named are set.
int
fetestexcept(int excepts)
{
    return (__c1_fexc & excepts & FE_ALL_EXCEPT);
}

// Returns the rounding, the package's only one, to nearest.
int
fegetround(void)
{
    return FE_TONEAREST;
}

// Returns 0 for the one rounding there is, nonzero for any other.
int
fesetround(int round)
{
    return (round != FE_TONEAREST);
}

// Stores the environment, the flags alone, in *envp and returns 0.
int
fegetenv(fenv_t *envp)
{
    envp->__flags = __c1_fexc;
    return 0;
}

// Saves the environment and clears the flags.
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

// Installs the flags of *envp and returns 0.
int
fesetenv(const fenv_t *envp)
{
    __c1_fexc = (envp->__flags & FE_ALL_EXCEPT);
    return 0;
}

// Installs *envp, then raises again the flags that were set before.
// Returns 0.
int
feupdateenv(const fenv_t *envp)
{
int was;

    was = __c1_fexc;
    __c1_fexc = ((envp->__flags | was) & FE_ALL_EXCEPT);
    return 0;
}
