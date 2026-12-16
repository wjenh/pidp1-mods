// The BSD signal sets, sigprocmask() and kill() for the BSD compatibility
// package.
// c1's signals are synchronous and there is one process with no job
// control.
// So the mask is kept but blocks nothing, and kill() reaches only the
// program itself, where the job-control signals do nothing.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <signal.h>
#include <unistd.h>
#include <errno.h>

// The mask sigprocmask() keeps.
static sigset_t procMask;

// Returns sig's bit in a set, or 0 when sig is outside 1 to NSIG.
static sigset_t
sigBit(int sig)
{
    if( (sig < 1) || (sig > NSIG) )
    {
        return 0UL;
    }
    return (1UL << (sig - 1));
}

// Empties *setP.
// Returns 0.
int
sigemptyset(sigset_t *setP)
{
    *setP = 0UL;
    return 0;
}

// Puts every signal in *setP.
// Returns 0.
int
sigfillset(sigset_t *setP)
{
    *setP = (sigset_t)~0UL;
    return 0;
}

// Adds sig to *setP.
// Returns 0, or -1 with errno EINVAL for a bad number.
int
sigaddset(sigset_t *setP, int sig)
{
sigset_t bit;

    bit = sigBit(sig);
    if( bit == 0UL )
    {
        errno = EINVAL;
        return -1;
    }
    *setP = (*setP | bit);
    return 0;
}

// Takes sig out of *setP.
// Returns 0, or -1 with errno EINVAL for a bad number.
int
sigdelset(sigset_t *setP, int sig)
{
sigset_t bit;

    bit = sigBit(sig);
    if( bit == 0UL )
    {
        errno = EINVAL;
        return -1;
    }
    *setP = (*setP & ~bit);
    return 0;
}

// Returns 1 when sig is in *setP, 0 when not, or -1 with errno EINVAL for
// a bad number.
int
sigismember(const sigset_t *setP, int sig)
{
sigset_t bit;

    bit = sigBit(sig);
    if( bit == 0UL )
    {
        errno = EINVAL;
        return -1;
    }
    return ((*setP & bit) != 0UL);
}

// Gives the mask in *osetP, when it is not NULL, then changes it by how
// with *setP, when it is not NULL.
// The mask blocks nothing (<signal.h>).
// Returns 0, or -1 with errno EINVAL for an unknown how, the mask then
// unchanged.
int
sigprocmask(int how, const sigset_t *setP, sigset_t *osetP)
{
sigset_t newMask;

    if( setP )
    {
        if( how == SIG_BLOCK )
        {
            newMask = (procMask | *setP);
        }
        else if( how == SIG_UNBLOCK )
        {
            newMask = (procMask & ~*setP);
        }
        else if( how == SIG_SETMASK )
        {
            newMask = *setP;
        }
        else
        {
            errno = EINVAL;
            return -1;
        }
    }
    if( osetP )
    {
        *osetP = procMask;
    }
    if( setP )
    {
        procMask = newMask;
    }
    return 0;
}

// Does nothing for a job-control signal to the program's pid.
// Returns 0 for that, else -1 with errno EPERM.
int
kill(pid_t pid, int sig)
{
    if( pid == getpid() )
    {
        if( (sig == SIGTSTP) || (sig == SIGSTOP) || (sig == SIGTTIN) ||
            (sig == SIGTTOU) || (sig == SIGCONT) )
        {
            return 0;
        }
    }
    errno = EPERM;
    return -1;
}
