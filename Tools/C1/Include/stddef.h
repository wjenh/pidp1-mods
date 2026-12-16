/* stddef.h - c1's common definitions.
   Sizes count 9-bit chars, two to a word.
   size_t is the 18-bit unsigned int, which holds every byte address.
   offsetof goes through a char pointer, so it counts chars, as sizeof
   does, for an int member as for a char one.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_STDDEF_H
#define _C1_STDDEF_H

typedef unsigned size_t;
typedef int ptrdiff_t;

#ifndef NULL
#define NULL ((void *)0)
#endif

#define offsetof(T, member) ((size_t)(char *)&(((T *)0)->member))

#endif
