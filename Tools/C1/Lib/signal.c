// signal.c - <signal.h>'s functions over __c1_sigdisp, each signal's
// disposition, which runtime/signal.am1's dispatch reads by its full
// address (C1_SIGDISP, defined by gen.c when the program reaches signal).
// The dispositions are zeroed statics, so every one is SIG_DFL at every
// start, -restartable's included.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

#include <signal.h>
#include <errno.h>
#include <stdlib.h>

// Indexed by the signal's number; only the six of <signal.h> are set.
void (*__c1_sigdisp[16])(int);

// In runtime/signal.am1, call sig's handler, its words saved around it.
// Returns 1 when a handler ran or under SIG_IGN, 0 for the default
// (SIG_DFL, or a handler already running).
int __c1_sigraise(int sig);

// In runtime/fault.am1, stop with fault code at the call whose return
// address is at.
void __c1_sigdie(int code, unsigned at);

// c1's built-in giving the calling function's return word.
unsigned __c1_caller(void);

// Nonzero for one of the six signals.
static int
sigKnown(int sig)
{
    return ( (sig == SIGINT) || (sig == SIGILL) || (sig == SIGABRT) || (sig == SIGFPE) || (sig == SIGSEGV)
             || (sig == SIGTERM) );
}

// Set sig's disposition.
// Returns the one it replaces, or SIG_ERR with EINVAL for a number not a
// signal's, or for SIG_ERR as the disposition.
void (*signal(int sig, void (*func)(int)))(int)
{
void (**slotP)(int);
void (*oldP)(int);

    if( !sigKnown(sig) || (func == SIG_ERR) )
    {
        errno = EINVAL;
        return SIG_ERR;
    }
    slotP = &__c1_sigdisp[sig];
    oldP = *slotP;
    *slotP = func;
    return oldP;
}

// A console ^C, from stdio.c's readLine, which has already ruled out
// SIG_IGN.
// SIGINT's handler is called, its disposition set back to SIG_DFL first.
// Under SIG_DFL, or while a handler runs, the program ends as exit(130)
// does.
void
__c1_sigint(void)
{
    // Not raise, which a handler may not reach, so a handler may read the
    // console.
    // A ^C there ends the program, and never returns into the dispatch it
    // interrupted, whose words the inner call overwrote.
    if( __c1_sigraise(SIGINT) == 0 )
    {
        exit(128 + SIGINT);
    }
}

// Raise sig, calling its handler or ignoring it.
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
        // SIGINT instead ends it as exit(130) does, files closed and
        // atexit's functions run, as a console ^C does.
        if( sig == SIGINT )
        {
            exit(128 + SIGINT);
        }
        __c1_sigdie((sig == SIGABRT)?6:8, at);
    }
    return 0;
}
