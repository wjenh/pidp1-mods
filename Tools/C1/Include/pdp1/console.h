/* pdp1/console.h - choosing the console that <stdio.h>'s putchar,
   getchar and the rest use.
   At start-up it is the typewriter while sense switch 6 is on, else DCS2
   line 0.
   c1's -console option names another.
   DCS2 line 0 is a telnet server on port 2030.
   Its first operation waits for a caller.
   A lost caller reads as EOF and drops output until console_dcs or
   console_auto is called again, which waits for the next caller.
   01-Dec-2026 claude - comments cleaned for the release.
   06-Dec-2026 claude - comments cleaned for the release.
   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_CONSOLE_H
#define _C1_PDP1_CONSOLE_H

#define CONSOLE_PUNCH 0
#define CONSOLE_TTY 1
#define CONSOLE_DCS 2

void console_punch(void);   /* the paper-tape punch, output only */
void console_tty(void);     /* the typewriter */
void console_dcs(void);     /* DCS2 line 0 */
void console_auto(void);    /* sense switch 6's choice, read now */
int console_which(void);    /* CONSOLE_PUNCH, CONSOLE_TTY or CONSOLE_DCS */

/* Writes s[0] to s[n-1] on the console, a NUL included.
   The characters are those putchar would write one at a time, and the
   write is faster on DCS2.
   Returns n, or 0 when n is 0 or less.
   Returns fewer when a DCS2 caller hung up during the call, counting the
   characters taken up to and including the one whose send found the line
   lost.
   SIGHUP is raised first, as putchar raises it.
   The rest are not written.
   If its SIGHUP handler reconnected with console_dcs, a program writes
   them again, as after a short Unix write.
   On a line already lost all n are taken and dropped, as by putchar. */
int console_write(const char *s, int n);

/* These read a DCS2 console's characters one at a time, below getchar's
   line editing, for full-screen programs such as the curses.
   The typewriter and the punch are not supported, so on them console_ready
   is 0 and console_getc EOF.
   console_ready is nonzero when console_getc would not wait, because a
   character is waiting, the caller is lost (EOF), or sense switch 3 is on
   (003).
   It never waits for a character, but its first call, as the first
   operation of any kind on the line, waits for a caller.
   console_getc waits for the next character the caller sends and returns
   it as sent, 0 to 0377, unedited and not echoed.
   It returns 003 when sense switch 3 is turned on while it waits, and EOF
   when the caller is lost. */
int console_ready(void);
int console_getc(void);

/* Acts on a ^C that console_getc returned as getchar acts on one, raising
   SIGINT, or under SIG_DFL ending the program as exit(130) does.
   It returns when SIGINT is ignored or its handler returns. */
void console_intr(void);

#endif
