// signal.c - <signal.h>'s functions over __c1_sigdisp, each signal's
// disposition.
// Runtime/signal.am1's dispatch reads it by its full address, C1_SIGDISP,
// which gen.c defines when the program reaches signal.
// The dispositions are zeroed statics, so every one is SIG_DFL at every
// start, -restartable's included.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <signal.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

// Indexed by the signal's number, SIGTSTP's 20 the highest.
// Only the eleven of <signal.h> are set, and SIGSTOP's never is.
void (*__c1_sigdisp[(SIGTSTP + 1)])(int);

// In Runtime/signal.am1, calls sig's handler, its words saved around it.
// Returns 1 when a handler ran or under SIG_IGN.
// Returns 0 for the default, SIG_DFL or a handler already running.
int __c1_sigraise(int sig);

// In Runtime/fault.am1, stops with fault code at the call whose return
// address is at.
void __c1_sigdie(int code, unsigned at);

// c1's built-in giving the calling function's return word.
unsigned __c1_caller(void);

// In Runtime/signal.am1, the alarm's words and its setting.
// __c1_alget(which) reads word which, 0 the seconds left, 1 the
// milliseconds, and 2 and 3 the interval's.
int __c1_alget(int which);
void __c1_alset(int sec, int ms, int isec, int ims);

// Returns nonzero for one of the eleven signals, else 0.
static int
sigKnown(int sig)
{
    return ( (sig == SIGHUP) || (sig == SIGINT) || (sig == SIGQUIT) || (sig == SIGILL) || (sig == SIGABRT)
             || (sig == SIGFPE) || (sig == SIGSEGV) || (sig == SIGALRM) || (sig == SIGTERM) || (sig == SIGSTOP)
             || (sig == SIGTSTP) );
}

// Sets sig's disposition and returns the one it replaces.
// Returns SIG_ERR with EINVAL for a number not a signal's, for SIGSTOP,
// which POSIX lets no program catch or ignore, or for SIG_ERR as func.
void (*signal(int sig, void (*func)(int)))(int)
{
void (**slotP)(int);
void (*oldP)(int);

    if( !sigKnown(sig) || (sig == SIGSTOP) || (func == SIG_ERR) )
    {
        errno = EINVAL;
        return SIG_ERR;
    }
    slotP = &__c1_sigdisp[sig];
    oldP = *slotP;
    *slotP = func;
    return oldP;
}

// Handles a console ^C from stdio.c's readLine, which has ruled out SIG_IGN.
// Calls SIGINT's handler, its disposition set back to SIG_DFL first.
// Under SIG_DFL, or while a handler runs, ends the program as exit(130) does.
void
__c1_sigint(void)
{
    // This does not call raise, which a handler cannot reach, so a handler
    // can read the console.
    // A ^C there ends the program, and never returns into the dispatch it
    // interrupted, whose words the inner call overwrote.
    if( __c1_sigraise(SIGINT) == 0 )
    {
        exit(128 + SIGINT);
    }
}

// Raises sig, calling its handler or ignoring it.
// Returns 0, or nonzero for a number that is not a signal's.
int
raise(int sig)
{
unsigned at;

    at = __c1_caller();
    if( !sigKnown(sig) )
    {
        return 1;
    }
    if( __c1_sigraise(sig) == 0 )
    {
        // SIG_DFL stops the program at its call of raise, fault 6 for
        // SIGABRT as abort does and fault 8 for any other.
        // SIGINT, SIGHUP and SIGALRM instead end it as exit(130),
        // exit(129) and exit(142) do, files closed and atexit's functions
        // run.
        // A console ^C, a lost console caller and a due alarm end it the
        // same way.
        if( (sig == SIGINT) || (sig == SIGHUP) || (sig == SIGALRM) )
        {
            exit(128 + sig);
        }
        __c1_sigdie((sig == SIGABRT)?6:8, at);
    }
    return 0;
}

// Sets the alarm seconds from now, or clears it for 0.
// Returns the seconds left of the alarm it replaces, rounded up, or 0.
// Notes:
// - There is one alarm, also setitimer's ITIMER_REAL, so it replaces any
//   set before.
// - SIGALRM is raised at the first wait once it is due, as <signal.h>
//   describes.
unsigned
alarm(unsigned seconds)
{
unsigned left;

    left = (unsigned)__c1_alget(0);
    if( __c1_alget(1) != 0 )
    {
        left++;
    }
    // Seconds past INT_MAX are taken as INT_MAX.
    if( seconds > (unsigned)INT_MAX )
    {
        seconds = (unsigned)INT_MAX;
    }
    __c1_alset((int)seconds, 0, 0, 0);
    return left;
}
