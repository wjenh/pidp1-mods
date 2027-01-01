// Both displays at once, the Type 30 with its Type 33 symbol generator and
// the Type 340 with its Type 342 character generator.
// This is a C version of the am1 FunStuff/Type340Demos/dual.am1 demo.
//
// The program draws every character on the Type 30, constantly redrawing them.
// The 340 is started once and its list then draws its text autonomously
//

#include <pdp1/type30.h>
#include <pdp1/type340.h>
#ifdef __PDP1__
#define T340_LIST
#define T340_ADDR(p) ((int)(p))
#else
#include <pdp1/host.h>
#endif

// The Type 30's text, in its coordinates, with 0, 0 at the center of the screen.
#define LINES 4
#define XSTART -480
#define YSTART 300
#define YDELTA 40
#define SIZE33 2
#define BRIGHTNESS33 2

// The 340's text, in its coordinates, with 0, 0 at the lower left.
#define TXORIGIN 0
#define TYORIGIN 600
#define SIZE340 2
#define BRIGHTNESS340 7

#define TEXT340 \
    " And I'm the Type 340 display\n" \
    " and the Type 342 symbol generator\n" \
    " also drawing characters but\n" \
    " with only a few lines of C and\n" \
    " zero interaction with the program.\n" \
    " I'm also much faster!."

#define TEXTSTART 3             // the text's place in the list, after the words that set it up
#define TEXTWORDS T340_TEXT_WORDS(sizeof(TEXT340))

const char *lines[LINES] =
{
    "Hello,I am the Type 30 display",
    "and the Type 33 symbol generator",
    "drawing characters BUT...",
    "with lots of programming needed."
};

// The 340's entire program, less its text and the jump back to its start.
int prog[TEXTSTART + TEXTWORDS + 2] T340_LIST =
{
    T340_CHARSETS(2) | T340_SCALE(SIZE340) | T340_INTENSITY(BRIGHTNESS340) | T340_NEXT(T340_POINT),
    T340_Y(TYORIGIN) | T340_NEXT(T340_POINT),
    T340_X(TXORIGIN) | T340_NEXT(T340_CHARACTER)
};

int
main(void)
{
int end;
int i;

    end = (TEXTSTART + t340_text(&(prog[TEXTSTART]), TEXT340));
    prog[end] = T340_NEXT(T340_SUBROUTINE);
    prog[end + 1] = (T340_JUMP | T340_NEXT(T340_PARAMETER) | T340_ADDR(prog));
    t340_start(prog);

    t33_format(T33_SIZE(SIZE33) | T33_AUTOSPACE);
    for(;;)
    {
        for( i = 0; i < LINES; ++i )
        {
            t33_at(XSTART, (YSTART - (i * YDELTA)), BRIGHTNESS33);
            t33_puts(lines[i]);
        }
    }
}
