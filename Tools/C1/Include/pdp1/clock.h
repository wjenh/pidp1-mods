/* pdp1/clock.h - the BBN timesharing clock (IOT 32) beyond C's clock,
   its millisecond counter and its countdown:

       clk_ms()        Returns the counter, 0 to 59999 ms, which wraps
                       each minute.
       clk_delay(ms)   Waits ms milliseconds by the countdown with the
                       IOT's wait, 8191 ms at a time.
                       It does nothing for 0 or less.
       clk_start(ms)   Starts the countdown, 1 to 8191 ms, and clears its
                       flag.
                       A larger count is taken as 8191.
                       0 or less stops the countdown and clears its flag.
       clk_done()      Returns nonzero once a countdown clk_start began
                       has run out.

   The counter does not run until the clock is enabled, so the start-up
   code of a program that reaches clk_ms or clock enables it, with its
   breaks off.
   The countdown needs no enable.
   There is one countdown, which clk_delay also uses.
   clk_delay therefore ends a countdown clk_start began and leaves
   clk_done nonzero, since its countdown has run out.
   The machine is always a PDP-1D with the clock.
   01-Dec-2026 claude - comments cleaned for the release.
   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_CLOCK_H
#define _C1_PDP1_CLOCK_H

int clk_ms(void);
void clk_delay(long ms);
void clk_start(int ms);
int clk_done(void);

#endif
