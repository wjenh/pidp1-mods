/* pdp1/plotter.h - the CalComp incremental plotter on device 73
   (Docs/UsingThePlotter.md).
   It moves in single steps of 0.01 inch, the carriage across the paper
   and the drum along it, with the pen up or down.
   Its functions are linked when a program reaches them, as the displays'
   are; no #pragma device is needed.

   x counts carriage steps, + to the right; y counts drum steps, + drum up,
   which moves the pen toward the bottom of the sheet's PNG.
   The library keeps the position, starting at (0, 0) where the pen was
   when the program began.
   The carriage stops at the paper's edges, which the library does not
   see, so a step past an edge leaves its count wrong.

   Each command waits until the plotter is free (cks bit 7, the
   plottercks default) and starts it without waiting for it to finish, so
   the program runs on while the pen moves.
   The first command gives plnop, which loads the plotter.
   01-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_PLOTTER_H
#define _C1_PDP1_PLOTTER_H

/* Lower the pen when down is nonzero, else lift it, taking 100 ms either
   way, even when the pen is already there.
   Lowering it leaves a dot. */
void plot_pen(int down);

/* One step; dx and dy each move one step by their sign, 0 not at all.
   A diagonal is one step, but left with drum down, which the plotter does
   as two, left then drum down. */
void plot_step(int dx, int dy);

/* A straight line of dx, dy steps from the position, max(|dx|, |dy|)
   steps along the longer axis, each also a step along the shorter where
   the line needs one (Bresenham's staircase). */
void plot_move(int dx, int dy);

/* plot_move to the point (x, y). */
void plot_to(int x, int y);

/* The position the library keeps. */
int plot_x(void);
int plot_y(void);

/* Wait until the last command has finished. */
void plot_wait(void);

#endif
