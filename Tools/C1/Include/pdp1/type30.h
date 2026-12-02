/* pdp1/type30.h - the Type 30 display, through c1's built-ins:

       __dpy(x, y)          draw the point (x, y) and wait for it;
       __dpy(x, y, level)   the same at an intensity level, 0 to 7;
       __dpyi(x, y)         draw it and go on at once, no wait;
       __dpyi(x, y, level)

   x and y run from T30_MIN to T30_MAX, (0, 0) at the center of the
   screen, y upward; a value outside that range wraps, its low 10 bits
   taken.
   level is a constant, 0 the dimmest and 7 the brightest; with no level a
   point is drawn at T30_LEVEL.
   Each is inline code, no call.

   __dpy's value is the light pen's hit, 1 when the pen saw the point, 0
   otherwise; the hit also sets program flag 3.
   __dpyi's is void, since a point drawn without the wait is never seen by
   the pen.
   Nor is such a point drawn when the next point follows it at once.
   A __dpy straight after a __dpyi loses the __dpyi's point, and an empty
   loop of six passes between them is enough to keep it.
   The pen's aperture is pen_aperture's (<pdp1/lightpen.h>).
   The screen keeps no picture, so a program draws its points again and
   again.
   01-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_TYPE30_H
#define _C1_PDP1_TYPE30_H

#include <pdp1/lightpen.h>

#define T30_MIN (-511)
#define T30_MAX 511
#define T30_LEVEL 4         /* a point drawn with no level */

#endif
