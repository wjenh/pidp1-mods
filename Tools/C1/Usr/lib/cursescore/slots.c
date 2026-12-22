// slots.c - the slots holding a window's scrolling region and delay.
//
// The WINDOW has no room for them, and most windows set neither.
// A window takes a slot when it first sets one of them.
// Its _flags hold the slot's number, 1 to SLOTS, times _CURS_SLOT, and
// the slot points back to its window.
// A freed window keeps its slot until a new window at the same address takes
// the slot.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"
#include <stddef.h>

#define SLOTS 16
#define SLOT_MASK (077u * _CURS_SLOT)   // _flags' bits holding the number

// A slot and the window it belongs to, NULL when free.
typedef struct Slot
{
    WINDOW *win;
    WinSlot s;
} Slot;

static Slot gSlots[SLOTS];

// Returns win's slot, or NULL when it has none.
// A nonzero make gives win a free slot when it has none and one is left.
// A new slot has the entire window as its region and no delay.
WinSlot *
__curs_slot(WINDOW *win, int make)
{
Slot *sP;
Slot *freeP;
int n;

    n = (int)((win->_flags & SLOT_MASK) / _CURS_SLOT);
    if( (n > 0) && (gSlots[n - 1].win == win) )
    {
        return &gSlots[n - 1].s;
    }
    if( !make )
    {
        return NULL;
    }
    freeP = NULL;
    for( n = 0; n < SLOTS; n++ )
    {
        sP = &gSlots[n];
        if( sP->win == win )
        {
            freeP = sP;
            break;
        }
        if( (sP->win == NULL) && (freeP == NULL) )
        {
            freeP = sP;
        }
    }
    if( freeP == NULL )
    {
        return NULL;
    }
    freeP->win = win;
    freeP->s.top = 0;
    freeP->s.bot = (win->_lines - 1);
    freeP->s.delay = -1;
    n = ((int)(freeP - gSlots) + 1);
    win->_flags = ((win->_flags & ~SLOT_MASK) | ((unsigned)n * _CURS_SLOT));
    return &freeP->s;
}
