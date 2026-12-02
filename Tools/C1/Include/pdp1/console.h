/* pdp1/console.h - choosing the console that <stdio.h>'s putchar,
   getchar and the rest use.
   At start-up it is the typewriter while sense switch 6 is on, else DCS2
   line 0 (c1's -console names another).
   DCS2 line 0 is a telnet server on port 2030; its first operation waits
   for a caller, and a lost caller reads as EOF and drops output until
   console_dcs or console_auto is called again, which waits for the next
   caller.
   01-Dec-2026 claude - comments cleaned for the release.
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

#endif
