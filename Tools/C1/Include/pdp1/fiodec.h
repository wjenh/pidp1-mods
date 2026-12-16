/* pdp1/fiodec.h - FIODEC, the typewriter's character set, along with C's
   ASCII strings.
   A FIODEC block is three 6-bit codes a word, the first in the top bits,
   as __fiodec("...") makes one.
   The shift of its first cased character comes first, then a shift
   wherever the case changes.
   At least one stop code (013) follows the text, with more to the end of
   its word, then a word 013.
   Am1Includes' typetext types such a block as it stands.
   01-Dec-2026 claude - comments cleaned for the release.
   16-Dec-2026 claude - comments cleaned for the release.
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

/* Packs src as a block in dst, which has nwords words.
   A character with no FIODEC code is dropped, as putchar to the
   typewriter drops it.
   Returns the words written, or -1 when nwords is too few.
   Nothing is written past dst[nwords - 1]. */
int fiodec_pack(__word *dst, const char *src, int nwords);

/* Unpacks the block src as a C string in dst, at most size - 1
   characters and a '\0'.
   The shifts are read and dropped, 077 becomes '\n', and a code that is
   no character is skipped.
   Returns the characters the entire block holds. */
int fiodec_unpack(char *dst, const __word *src, int size);

/* Returns the characters the block src holds, shifts not counted. */
int fiodec_len(const __word *src);

/* Writes the block src on the current console.
   The typewriter and the punch get its codes as they are, the 6-bit code
   with no parity, and DCS2 gets ASCII. */
void fiodec_puts(const __word *src);

#endif
