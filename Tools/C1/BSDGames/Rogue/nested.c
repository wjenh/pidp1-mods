/* nested.c - c1's nested overlay calls for rogue, kept apart from rogue's
   sources, which are not changed for them.
   Each function named here is called from inside the overlays c1 makes,
   so without the pragma it stays resident.
   A named function goes in a separate overlay, read from the drum when
   it is called.
   These are the functions play calls rarely, at the end of a game, at a
   new level, at the start, or for a rare command or event.
   Together they free about a bank of memory for the heap, which
   #pragma heap(all) in machdep.c takes. */

// the end of a game
#pragma nested(put_scores)
#pragma nested(killed_by)
#pragma nested(score_reason)

// a new level
#pragma nested(gr_weapon)
#pragma nested(gr_potion)
#pragma nested(gr_scroll)
#pragma nested(gr_armor)
#pragma nested(draw_simple_passage)
#pragma nested(put_door)
#pragma nested(hide_boxed_passage)

// the start
#pragma nested(seed)
#pragma nested(daysFrom)

// rare commands and events
#pragma nested(inventory)
#pragma nested(draw_magic_map)
#pragma nested(put_player)
#pragma nested(cough_up)
#pragma nested(try_to_cough)
#pragma nested(check_duplicate)
#pragma nested(strerror)
#pragma nested(ufsLseek)
