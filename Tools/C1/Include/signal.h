/* signal.h - c1's signals (C89 4.7, C99 7.14), Lib/signal.c.
   Every signal is synchronous.
   SIGFPE is raised by an integer or long division by zero and by a
   floating condition, an overflow, a division by zero or a conversion out
   of range.
   SIGABRT is raised by abort.
   SIGINT is raised by a ^C at a console read, a DCS2 caller's or sense
   switch 3.
   SIGHUP is raised by the console operation that finds its DCS2 caller
   lost.
   SIGALRM is raised by the alarm, alarm in <unistd.h>, at the first wait
   once it is due.
   raise raises any of the eleven.
   A wait is a console read waiting for a key, clk_delay, or one of the
   library's other waits, such as curses' napms or the BSD layer's sleep.
   An alarm that falls due while the program computes comes at its next
   wait.
   The read, or the delay, goes on when the handler returns, and a line
   being collected is kept.
   While a handler runs, an alarm due is held until it returns.
   Nothing but raise raises SIGILL, SIGSEGV or SIGTERM, since there is no
   memory protection.
   Nothing raises SIGQUIT, SIGSTOP or SIGTSTP but raise, since there is no
   job control.
   A caller's ^\ and ^Z are data.
   SIGSTOP cannot be caught or ignored, and signal refuses it.

   A handler is called with the signal's number, its disposition set back
   to SIG_DFL first.
   When it returns, the operation gives what it gives with no handler.
   That is the largest value, 0 for 0 / 0, or an integer division's
   quotient and remainder 0.
   abort still stops with fault 6, raise returns 0, and a console read
   starts again on an empty line.
   A handler can leave by longjmp instead.
   A signal raised while a handler runs takes its default action.

   By default SIGFPE gives the operation's value.
   Under -fpcheck it stops with fault 3, 4 or 5 instead, and an integer
   division stops with fault 1.
   SIGABRT stops with fault 6.
   SIGINT ends the program as exit(130) does, SIGHUP as exit(129) does and
   SIGALRM as exit(142) does.
   Any other signal stops with fault 8 at raise's call.
   A console operation whose handler returns, or under SIG_IGN, gives what
   it gives on a lost line.
   A read gives EOF, and a write drops the char.

   A handler can call what main can, devices included.
   A call through a function pointer reaches the functions of the const
   table the pointer is read from, or else every function whose address
   the program takes and whose type matches the call's.
   A handler cannot call raise or a function in an overlay, whether
   directly or through a pointer.
   c1 refuses each with its path.
   A handler can set itself again by signal.
   Its functions' words are saved around the call and restored after.
   A write it makes through a pointer into an active local of a function
   it can reach is therefore undone.
   A break handler cannot call signal or raise.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_SIGNAL_H
#define _C1_SIGNAL_H

typedef int sig_atomic_t;

#define SIG_DFL ((void (*)(int))0)
#define SIG_IGN ((void (*)(int))1)
#define SIG_ERR ((void (*)(int))-1)

/* glibc's numbers. */
#define SIGHUP 1
#define SIGINT 2
#define SIGQUIT 3
#define SIGILL 4
#define SIGABRT 6
#define SIGFPE 8
#define SIGSEGV 11
#define SIGALRM 14
#define SIGTERM 15
#define SIGSTOP 19
#define SIGTSTP 20

void (*signal(int sig, void (*func)(int)))(int);
int raise(int sig);

#endif
