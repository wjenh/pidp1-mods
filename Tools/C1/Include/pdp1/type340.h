// pdp1/type340.h - the Type 340 display.
//
// A display list is an array of int, each element one 340 instruction,
// built from the macros below, the same as Am1Includes TYPE340/type340cmds.ah's,
// prefixed with T340_ and combined with |, run by t340_start.
// The 340 then runs the list until a halt, an edge violation, or, with T340_LPON a pen hit stops it.
// It will refresh the display until it stops.
// Start its list again for each frame unless it loops itself:
//
//     static int box[] =
//     {
//         T340_SCALE(0) | T340_INTENSITY(5) | T340_NEXT(T340_POINT),
//         T340_Y(400) | T340_NEXT(T340_POINT),
//         T340_X(400) | T340_NEXT(T340_VECTOR),
//         T340_DELTAX(100) | T340_RIGHT | T340_VISIBLE,
//         T340_DELTAY(100) | T340_UP | T340_VISIBLE,
//         T340_DELTAX(100) | T340_LEFT | T340_VISIBLE,
//         T340_DELTAY(100) | T340_DOWN | T340_VISIBLE | T340_END,
//         T340_HALT
//     };
//
//     for( ;; ) { t340_start(box); t340_wait(); }
//
// The screen coordinates range from 0 to 1023 in both X and Y, (0, 0) at the lower left.
// A point mode Y word must have T340_NEXT() to indicate the type of the following instruction.
// If subroutine instructions are used, the list must be in banks 0 and 1 only, those
// instructions have only 13 bits in the address field.
// Otherwise, a list can be in any bank.
// A program that uses the 340 will have it automatically stopped when it terminates by
// main returning, an exit, or a fault.
//
// 07-Dec-2026 wje - edited for release
// 15-Dec-2026 wje - add the character size definitions from the am1 include
// 18-Dec-2026 claude - a delta of -0 to T340_DX and T340_DY explained.

#ifndef _C1_PDP1_TYPE340_H
#define _C1_PDP1_TYPE340_H

#include <pdp1/lightpen.h>

// The mode the next word is read in, T340_NEXT(mode).
#define T340_NEXT(m) (((m) & 07) << 13)
#define T340_PARAMETER 0
#define T340_POINT 01
#define T340_SLAVE 02
#define T340_CHARACTER 03
#define T340_VECTOR 04
#define T340_VCONTINUE 05
#define T340_INCREMENT 06
#define T340_SUBROUTINE 07

// Parameter mode.
#define T340_SCALE(s) ((((s) & 03) << 4) | 0100)   // 0 to 3: 1, 2, 4, 8
#define T340_INTENSITY(i) (((i) & 07) | 010)       // 0 to 7
#define T340_LPON 014000                           // lightpen on, a hit stops the 340
#define T340_LPOFF 010000
#define T340_HALT 02000
#define T340_INTERRUPT 01000
#define T340_CHARSETS(n) ((((n) & 02) << 6) | 0400)     // 1 or 2 sets
#define T340_SPECIALINTERRUPT(i) ((((i) & 01) << 16) | (~0377777))

// Slave mode.
#define T340_GROUP(g) (((g) & 03) << 16)
#define T340_SLAVE1(s) ((s) << 9)
#define T340_SLAVE2(s) ((s) << 6)
#define T340_SLAVE3(s) ((s) << 3)
#define T340_SLAVE4(s) (s)
#define T340_ENABLED 01
#define T340_LPENABLED 06

// Point mode, an X word and a Y word; T340_SHOW on either draws the point.
#define T340_X(a) ((a) & 01777)
#define T340_Y(a) (((a) & 01777) | 0200000)
#define T340_SHOW 02000

// Vector, vcontinue and increment modes.
#define T340_VISIBLE 0200000
#define T340_END (~0377777)             // back to parameter mode

// Vector and vcontinue modes, magnitudes 0 to 127 and a direction each.
// T340_DX and T340_DY take a signed delta, -127 to 127.
// A delta of -0 is taken as positive with its bits kept, a vector of 127, so
// a delta that a negation or a right shift may leave -0 must be made +0 first.
#define T340_DELTAY(d) (((d) & 0177) << 8)
#define T340_DELTAX(d) ((d) & 0177)
#define T340_UP 0
#define T340_DOWN 0100000
#define T340_LEFT 0200
#define T340_RIGHT 0
#define T340_DX(d) (((d) < 0)?(T340_LEFT | T340_DELTAX(-(d))):T340_DELTAX(d))
#define T340_DY(d) (((d) < 0)?(T340_DOWN | T340_DELTAY(-(d))):T340_DELTAY(d))

// Increment mode, four steps a word.
#define T340_SET1(s) ((s) << 12)
#define T340_SET2(s) ((s) << 8)
#define T340_SET3(s) ((s) << 4)
#define T340_SET4(s) (s)
#define T340_INCUP 02
#define T340_INCDOWN 03
#define T340_INCLEFT 014
#define T340_INCRIGHT 010

// Subroutine mode, with an address in banks 0 and 1.
#define T340_JUMP (~0377777)
#define T340_SAVE (~0177777)
#define T340_DEPOSIT 0200000

// A pen tracking target, as Am1Includes TYPE340/trackingTarget.ac draws it,
// T340_TARGET_WORDS are words for an initializer, entered in
// parameter mode with the location at the target's center.
// arm is 1 to 63, scale 0 to 3, level 0 to 7.
// It turns the pen on and leaves the 340 in parameter mode at that scale
// and level, the current location at the target's upper left corner.
#define T340_TARGET_WORDS 11
#define T340_TARGET(arm, scale, level) \
    T340_SCALE(scale) | T340_INTENSITY(level) | T340_LPON | T340_NEXT(T340_VECTOR), \
    T340_DELTAX(arm) | T340_RIGHT | T340_VISIBLE, \
    T340_DELTAX((arm) * 2) | T340_LEFT, \
    T340_DELTAX(arm) | T340_RIGHT | T340_VISIBLE, \
    T340_DELTAY(arm) | T340_UP | T340_VISIBLE, \
    T340_DELTAY((arm) * 2) | T340_DOWN, \
    T340_DELTAY(arm) | T340_UP | T340_VISIBLE, \
    T340_DELTAX(arm) | T340_DELTAY(arm) | T340_LEFT | T340_DOWN, \
    T340_DELTAX((arm) * 2) | T340_DELTAY((arm) * 2) | T340_RIGHT | T340_UP | T340_VISIBLE, \
    T340_DELTAY((arm) * 2) | T340_DOWN, \
    T340_DELTAX((arm) * 2) | T340_DELTAY((arm) * 2) | T340_LEFT | T340_UP | T340_VISIBLE | T340_END

// The flags t340_flags and t340_wait return.
#define T340_PENHIT 01
#define T340_STOPPED 02
#define T340_VEDGE 04
#define T340_HEDGE 010

// All of the sizes are in pixels for a scale of 0.
// For higher scales, val << scale gives the proper value.
#define T340_CHAR_HEIGHT 7
#define T340_CHAR_WIDTH 5

// Inter-character spacing.
// The vertical padding is on the top, but only for multiline characters that use newline or carriage return.
#define T340_CHAR_VPAD 2
#define T340_CHAR_VSIZE (T340_CHAR_HEIGHT + T340_CHAR_VPAD)

// The horizontal padding is on the right.
// Note that descenders and super/subscripting extends a character above/below its intrinsic CHAR_HEIGHT size.
// A descender lowers the baseline by 2, super/subscripts raise/lower by CHAR_VSIZE / 2.
// A linefeed lowers by one CHAR_HSIZE.
#define T340_CHAR_HPAD 2
#define T340_CHAR_HSIZE (T340_CHAR_WIDTH + T340_CHAR_HPAD)

void t340_start(int *list);     // run list, from its first word
void t340_stop(void);           // stop whatever list is running
void t340_resume(void);         // go on after a pen hit
void t340_clear(void);          // clear the flags; the 340 runs on
int t340_flags(void);           // the flags now
int t340_wait(void);            // wait for any flag; the flags 
int *t340_where(void);          // the word address the 340 PC points to, one past a halt

// The pen's last hit, 0 to 1022 each axis, the 340 only keeps 9 bits,
//  *x and *y are not written for a NULL pointer.
// Returns 1 while the pen flag is set, 0 otherwise.
int t340_pen(int *x, int *y);

// Character mode words for the ASCII string s stored at list,
// with an explicit shift first.
// The character set is what is currently selected.
// '\n' and '\r' act as a carriage return with a line feed,
// '\b' a backspace, an unknown character dropped, and the end code
// always added last, returning the 340 to parameter mode.
// The word before these sets T340_NEXT(T340_CHARACTER).
// Lower case also needs T340_CHARSETS(2).
// The list needs T340_TEXT_WORDS(strlen(s)) words at most.
// Returns the number of words written.
#define T340_TEXT_WORDS(n) ((2 * (n) + 3) / 3)
int t340_text(int *list, const char *s);

// Text known when the program is written needs no t340_text.
// c1's __type340("...") packs it at compile time, as am1's type340
// directive does, with an explicit shift first and the end code last.
// Its escapes are am1's, \U, \L, \A, \e, \b, \s, \u, \n, \l, \r and
// octal, not C's string escapes.
// In a list's initializer its words go in where it is used as the packed text words:
//
//     static int msg[] =
//     {
//         T340_SCALE(1) | T340_INTENSITY(5) | T340_CHARSETS(2) | T340_NEXT(T340_POINT),
//         T340_Y(500) | T340_NEXT(T340_POINT),
//         T340_X(200) | T340_NEXT(T340_CHARACTER),
//         __type340("Hello, World"),
//         T340_HALT
//     };
//
// sizeof(__type340("...")) / sizeof(int) is its number of words.
// Anywhere else it is a const int * pointing to its words.

#endif
