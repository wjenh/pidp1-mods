/* limits.h - c1's integer limits.
   char is 9 bits, and plain char is unsigned.
   int and short are 18-bit ones' complement.
   unsigned int and unsigned short are 18 bits.
   long is 36-bit ones' complement, with 36 value bits unsigned.
   Ones' complement is symmetric, so each minimum is the negated maximum.
   Every value is written in octal.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_LIMITS_H
#define _C1_LIMITS_H

#define CHAR_BIT 9

#define SCHAR_MIN (-0377)
#define SCHAR_MAX 0377
#define UCHAR_MAX 0777
#define CHAR_MIN 0
#define CHAR_MAX 0777

#define SHRT_MIN (-0377777)
#define SHRT_MAX 0377777
#define USHRT_MAX 0777777u

#define INT_MIN (-0377777)
#define INT_MAX 0377777
#define UINT_MAX 0777777u

#define LONG_MIN (-0377777777777L)
#define LONG_MAX 0377777777777L
#define ULONG_MAX 0777777777777uL

#endif
