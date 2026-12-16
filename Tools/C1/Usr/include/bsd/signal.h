#ifndef COMPAT_BSD_SIGNAL_H
#define COMPAT_BSD_SIGNAL_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here:
// sig_t, the job-control signals' numbers, the signal sets and
// sigprocmask(), and kill().
// c1's signals are all synchronous (c1's <signal.h>), and there is one
// process and no job control.
// 16-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)

#include <sys/types.h>
#include_next <signal.h>

// A handler's type, as BSD names it.
typedef void (*sig_t)(int);

// glibc's numbers, as c1's own are.
// Nothing raises them and c1's signal() refuses them with SIG_ERR, so a
// program setting a handler for one goes on as if it had none.
#define SIGCONT 18
#define SIGTTIN 21
#define SIGTTOU 22

// The highest signal number a set holds.
#define NSIG 32

// A set of signals, one bit each, signal n at bit n - 1.
typedef unsigned long sigset_t;

#define SIG_BLOCK 0
#define SIG_UNBLOCK 1
#define SIG_SETMASK 2

// The set calls return 0, or -1 with errno EINVAL for a number outside
// 1 to NSIG.
int sigemptyset(sigset_t *set);
int sigfillset(sigset_t *set);
int sigaddset(sigset_t *set, int sig);
int sigdelset(sigset_t *set, int sig);
// Returns 1 when sig is in the set, 0 when not, -1 for a bad number.
int sigismember(const sigset_t *set, int sig);

// The mask is kept and reported, but blocks nothing.
// No signal of c1's comes while a program is between its sigprocmask calls,
// except at a console read or a wait it makes there, and the BSD programs
// block a signal around work with neither.
// Returns 0, or -1 with errno EINVAL for an unknown how.
int sigprocmask(int how, const sigset_t *set, sigset_t *oset);

// Sent to the program's pid, getpid()'s, a job-control signal does nothing
// and returns 0, since there is no job control to stop or continue the
// program.
// The job-control signals are SIGTSTP, SIGSTOP, SIGTTIN, SIGTTOU and SIGCONT.
// Any other signal, or any other pid, fails with -1 and errno EPERM.
int kill(pid_t pid, int sig);

#endif
