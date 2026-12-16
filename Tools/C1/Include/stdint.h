/* stdint.h - c1's integer types of chosen widths (C99 7.18), over a 9-bit
   char, an 18-bit ones' complement int, an 18-bit unsigned, a 36-bit
   ones' complement long and a 36-bit unsigned long.
   Every value is written in octal.

   There are no exact-width types.
   C99 requires intN_t to be two's complement, which rules out every
   signed one here, and requires uintN_t to come with its intN_t, so none
   is given, though unsigned char, unsigned and unsigned long have no
   padding bits.

   This header falls short of C99 in one place.
   With no long long no type holds 64 bits, so int_least64_t,
   int_fast64_t, their unsigned forms and their macros are left out, and
   intmax_t is long, whose limits are below the 2^63 - 1 C99 asks of
   INTMAX_MAX.

   The least types are the narrowest that hold N bits, 8 a char, 16 an
   int and 32 a long.
   The fast ones are the word for 8 and 16, since a char is half a word,
   reached by its byte address, and a long for 32.
   intptr_t is int, since a byte address is at most 0377777, INT_MAX.
   That is 16 banks of 4096 words, two chars a word.
   <signal.h>'s sig_atomic_t is an int, so its limits here are an int's.
   wchar_t and wint_t are left out with the wide headers, so WCHAR_* and
   WINT_* are not defined.

   INTN_C and UINTN_C give a constant of int_leastN_t's or
   uint_leastN_t's type after the integer promotions.
   A char's type promotes to int, so INT8_C and UINT8_C add no suffix.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_STDINT_H
#define _C1_STDINT_H

typedef signed char int_least8_t;
typedef int int_least16_t;
typedef long int_least32_t;
typedef unsigned char uint_least8_t;
typedef unsigned uint_least16_t;
typedef unsigned long uint_least32_t;

typedef int int_fast8_t;
typedef int int_fast16_t;
typedef long int_fast32_t;
typedef unsigned uint_fast8_t;
typedef unsigned uint_fast16_t;
typedef unsigned long uint_fast32_t;

typedef int intptr_t;
typedef unsigned uintptr_t;

typedef long intmax_t;
typedef unsigned long uintmax_t;

#define INT_LEAST8_MIN (-0377)
#define INT_LEAST8_MAX 0377
#define UINT_LEAST8_MAX 0777
#define INT_LEAST16_MIN (-0377777)
#define INT_LEAST16_MAX 0377777
#define UINT_LEAST16_MAX 0777777u
#define INT_LEAST32_MIN (-0377777777777L)
#define INT_LEAST32_MAX 0377777777777L
#define UINT_LEAST32_MAX 0777777777777uL

#define INT_FAST8_MIN (-0377777)
#define INT_FAST8_MAX 0377777
#define UINT_FAST8_MAX 0777777u
#define INT_FAST16_MIN (-0377777)
#define INT_FAST16_MAX 0377777
#define UINT_FAST16_MAX 0777777u
#define INT_FAST32_MIN (-0377777777777L)
#define INT_FAST32_MAX 0377777777777L
#define UINT_FAST32_MAX 0777777777777uL

#define INTPTR_MIN (-0377777)
#define INTPTR_MAX 0377777
#define UINTPTR_MAX 0777777u

#define INTMAX_MIN (-0377777777777L)
#define INTMAX_MAX 0377777777777L
#define UINTMAX_MAX 0777777777777uL

#define PTRDIFF_MIN (-0377777)
#define PTRDIFF_MAX 0377777
#define SIG_ATOMIC_MIN (-0377777)
#define SIG_ATOMIC_MAX 0377777
#define SIZE_MAX 0777777u

#define INT8_C(c) c
#define INT16_C(c) c
#define INT32_C(c) c ## L
#define UINT8_C(c) c
#define UINT16_C(c) c ## u
#define UINT32_C(c) c ## uL
#define INTMAX_C(c) c ## L
#define UINTMAX_C(c) c ## uL

#endif
