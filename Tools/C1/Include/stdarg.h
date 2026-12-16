/* stdarg.h - c1's variable arguments.
   A caller stores a function's variable arguments, after the default
   promotions, in a block of its frame, one word each and two for a long,
   and passes the block's word address as a hidden last parameter, which
   the built-in __va_start() returns.
   A va_list is a word pointer into the block.
   va_arg reads the words it points to as a T and steps past them.
   A struct or union is never passed through "...", so T is a one-word
   type or a long.
   The test of T's size is a constant, so only one of its operands is
   generated, and a one-word T's is a plain step of one.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_STDARG_H
#define _C1_STDARG_H

typedef int *va_list;

int *__va_start(void);

#define va_start(ap, last) ((void)((ap) = __va_start()))
#define va_arg(ap, T) (sizeof(T) > 2 ? *(T *)(((ap) += sizeof(T) / 2) - sizeof(T) / 2) : *(T *)(ap)++)
#define va_end(ap) ((void)0)
/* A va_list is a pointer, so a copy is an assignment.
   The copy steps through the same block from where ap stands, and neither
   moves the other. */
#define va_copy(dst, src) ((void)((dst) = (src)))

#endif
