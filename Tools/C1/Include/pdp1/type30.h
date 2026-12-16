// pdp1/type30.h - the Type 30 display.
//
//     __dpy(x, y)          draw the point (x, y) and wait for it
//     __dpy(x, y, level)   the same at an intensity level 0 to 7
//     __dpyi(x, y)         draw it and return, no wait
//     __dpyi(x, y, level)  the same at an intensity level 0 to 7
//
// x and y run from T30_MIN to T30_MAX, (0, 0) at the center of the
// screen, y upward.
// A value outside that range wraps and only its low 10 bits are used.
// level ranges from 0 the dimmest, and 7 the brightest.
// With no level a point is drawn at T30_LEVEL.
// However, the t30 display controller collapses the range, only 0-4 are useful.
// 0-3 is dimmest to brightest, 4 is almost invisible, used with the light pen.
//
// Each function is inline code, no call.

// __dpy's value is the light pen hit check, 1 when the pen saw the point,
// 0 otherwise; the hit also sets program flag 3.
// __dpyi is void since a point drawn without the wait is never seen by the pen.
// A point drawn without waiting for the last to complete will not be drawn.
// A __dpy less than 35 microseconds after a __dpyi loses the __dpyi's point,
// so be sure there are enough intervening instructions, using __dpyi is the safest method.
// The pen's aperture is the pen_apertures from <pdp1/lightpen.h>.
// The Type 30 must be continuously refreshed, a program has to redraw its points continuously
// for them to remain visible.
//
// The Type 33 symbol generator draws a 5 by 7 dot character on the Type 30 using functions:
//
//     t33_format(format)   The size, T33_SIZE(0 to 3), or with
//                          T33_AUTOSPACE for a gap after each character
//     t33_at(x, y, level)  The next character's lower left corner, in the
//                          Type 30's coordinates, its low 10 bits as
//                          __dpy expects them at a level of 0 (normal) to 3
//                          (brightest), or 4, drawn but not seen.
//     t33_space()          One character's place to the right;
//     t33_glyph(left, right)  One character drawn from the left and right words as the
//                          Type 33 gpl and gpr IOTs expect them.
//                          (T33_SUBSCRIPT in the left word lowers it two dot pitches;
//     t33_putc(c)          Display an ASCII character, 040 to 0177.
//                          Any other, '\n' included, is skipped.
//     t33_puts(s)          Display each character of a string using t33_putc.
//
// Each character increments x one character right, plus the inter-character gap when
// T33_AUTOSPACE is on.
// Unless lines are being concatenated, position with t33_at first.
//
// This automatically #includes <LIGHTPEN/lightpen.h> and.
//
// If there was a pen hit on a glyph, a character, or in a string, 1 is returned by the respective
// functions, 0 otherwise.
// The lightpen position function defined in its file can be used to get the exact coordinates.
//
// The pen sees a character only at its bottom center or bottom right dot.
//
// t33_at uses the sdb IOT, which needs the emulator's sdb setting on, which is the default.
//
// The glyphs of t33_putc and t33_puts are Am1Includes SYMGEN/ascchars.ac's,
// linked only when one of the two character functions is called.
//
// 07-Dec-2026 wje - edited for release
// 16-Dec-2026 claude - comments cleaned for the release.


#ifndef _C1_PDP1_TYPE30_H
#define _C1_PDP1_TYPE30_H

#include <pdp1/lightpen.h>

#define T30_MIN (-511)
#define T30_MAX 511
#define T30_LEVEL 4         /* a point drawn with no level */

#define T33_SIZE(s) ((s) & 03)      /* t33_format's size, 0 to 3 */
#define T33_AUTOSPACE 04            /* t33_format: a gap after each character */
#define T33_DOT(s) (2 + (s))        /* the dot pitch at size s, screen units */
#define T33_GAP(s) (4 + (s))        /* the gap T33_AUTOSPACE adds */
#define T33_WIDTH(s) (5 * T33_DOT(s))   /* a character's step with no gap */
#define T33_HEIGHT(s) (7 * T33_DOT(s))
#define T33_SUBSCRIPT 01            /* in t33_glyph's left word */

void t33_format(int format);
void t33_at(int x, int y, int level);
void t33_space(void);
int t33_glyph(unsigned left, unsigned right);
int t33_putc(int c);
int t33_puts(const char *s);

#endif
