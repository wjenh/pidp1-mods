/* signal.h - c1's signals (C89 4.7, C99 7.14), lib/signal.c.
   Every signal is synchronous.
   SIGFPE is raised by an integer or long division by zero and by a
   floating condition (an overflow, a division by zero, a conversion out
   of range), SIGABRT by abort, SIGINT by a ^C at a console read (a DCS2
   caller's, or sense switch 3), and any of the six by raise.
   Nothing raises SIGILL, SIGSEGV or SIGTERM but raise, since there is no
   memory protection.

   A handler is called with the signal's number, its disposition set back
   to SIG_DFL first.
   When it returns, the operation gives what it gives with no handler (the
   largest value, 0 for 0 / 0, an integer division's quotient and
   remainder 0), abort still stops with fault 6, raise returns 0, and a
   console read starts again on an empty line.
   It may leave by longjmp instead.
   A signal raised while a handler runs takes its default action.

   By default SIGFPE gives the operation's value (or stops with -fpcheck's
   fault 3, 4 or 5, or an integer division's fault 1), SIGABRT stops with
   fault 6, SIGINT ends the program as exit(130) does, and any other stops
   with fault 8 at raise's call.

   A handler may call what main may, devices included, but not through a
   function pointer, nor call raise or a function in an overlay; c1
   refuses each with its path.
   It may set itself again by signal.
   Its functions' words are saved around the call and restored after, so
   a write it makes through a pointer into an active local of a function
   it can itself reach is undone.
   A break handler may not call signal or raise.
*/

#ifndef _C1_SIGNAL_H
#define _C1_SIGNAL_H

typedef int sig_atomic_t;

#define SIG_DFL ((void (*)(int))0)
#define SIG_IGN ((void (*)(int))1)
#define SIG_ERR ((void (*)(int))-1)

/* glibc's numbers. */
#define SIGINT 2
#define SIGILL 4
#define SIGABRT 6
#define SIGFPE 8
#define SIGSEGV 11
#define SIGTERM 15

void (*signal(int sig, void (*func)(int)))(int);
int raise(int sig);

#endif
