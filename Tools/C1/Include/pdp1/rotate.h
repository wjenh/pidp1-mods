/* pdp1/rotate.h - the machine's rotates, through c1's built-ins:

       __ral(x, n)      Rotates x's 18 bits n places left, by ral.
       __rar(x, n)      The same, right, by rar.
       __rcl(x, n)      Rotates a long's 36 bits n places left, by rcl.
       __rcr(x, n)      The same, right, by rcr.
       __ral9(c, n)     Rotates a char's 9 bits n places left.
       __rar9(c, n)     The same, right.

   A direct call is inline code, not a call.
   It is one instruction for an 18-bit rotate by a constant, one or two
   for a long, and some five words for a char, whose rotate wraps within
   its 9 bits.
   n is taken modulo the width, and a negative n rotates the other way.
   An n that is not a constant calls a short routine of the library's,
   one for each width.
   The 18-bit pair takes a __word, so an int, an unsigned or a char passes
   its bits as they are.
   The 36-bit pair takes a long, and an unsigned long passes its bits the
   same way.
   A -0 keeps its bits.
   A pointer to one calls a real body.

   gcc's __builtin_stdc_rotate_left(x, n) and
   __builtin_stdc_rotate_right(x, n) are the same rotates, with no header
   needed.
   x's type chooses the width, as in gcc.
   An unsigned char is 9 bits, an unsigned short, an unsigned or a __word
   18, and an unsigned long 36.
   As in gcc, they take only an unsigned x, warn of a negative constant n,
   and have no address.
   01-Dec-2026 claude - comments cleaned for the release.
   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_ROTATE_H
#define _C1_PDP1_ROTATE_H

__word __ral(__word x, int n);
__word __rar(__word x, int n);
long __rcl(long x, int n);
long __rcr(long x, int n);
unsigned char __ral9(unsigned char x, int n);
unsigned char __rar9(unsigned char x, int n);

#endif
