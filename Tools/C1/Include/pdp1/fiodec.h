/* pdp1/fiodec.h - FIODEC, the typewriter's character set, beside C's
   ASCII strings.
   A FIODEC block is three 6-bit codes a word, the first in the top bits,
   as __fiodec("...") makes one.
   The shift of its first cased character comes first, a shift wherever
   the case changes, at least one stop code (013) after the text and more
   to the end of its word, then a word 013.
   Am1Includes' typetext types such a block as it stands.
   01-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_FIODEC_H
#define _C1_PDP1_FIODEC_H

#define FIODEC_STOP 013     /* the stop code, which ends a block */
#define FIODEC_LOWER 072    /* the lower-case shift */
#define FIODEC_UPPER 074    /* the upper-case shift */
#define FIODEC_CR 077       /* the carriage return, C's '\n' */

/* The words a block of a string of n characters can need, at most, with
   a shift before every character, the stop codes and the end word. */
#define FIODEC_WORDS(n) (((2 * (n)) + 3) / 3 + 1)

/* src as a block in dst, which has nwords words; a character with no
   FIODEC code is dropped, as putchar to the typewriter drops it.
   Returns the words written, or -1 when nwords is too few (nothing
   written past dst[nwords - 1]). */
int fiodec_pack(__word *dst, const char *src, int nwords);

/* The block src as a C string in dst, at most size - 1 characters and a
   '\0', the shifts read and dropped, 077 as '\n', a code that is no
   character skipped.
   Returns the characters the whole block holds. */
int fiodec_unpack(char *dst, const __word *src, int size);

/* The characters the block src holds, shifts not counted. */
int fiodec_len(const __word *src);

/* The block src on the current console, its codes as they are on the
   typewriter and the punch (the 6-bit code with no parity), and as ASCII
   on DCS2. */
void fiodec_puts(const __word *src);

#endif
