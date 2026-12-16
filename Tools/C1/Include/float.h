/* float.h - c1's floating types' characteristics.
   A value is M 2^(e-35), 2^34 <= M < 2^35, rounded half away from zero.
   double is three words, M's 35 bits and -2048 <= e <= 2047.
   float is two words, 27 significant bits and -255 <= e <= 255.
   long double is double.
   Each limit's literal is the shortest that reads back to its exact
   value.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_FLOAT_H
#define _C1_FLOAT_H

#define FLT_RADIX 2
#define FLT_ROUNDS 1                /* to the nearest, a tie away from zero */

/* float arithmetic is done at double's precision and range.
   A float constant is rounded to float as its literal is read. */
#define FLT_EVAL_METHOD 1

/* Digits that carry any double, long double's being the same, to text
   and back unchanged, ceil(1 + 35 log10 2). */
#define DECIMAL_DIG 12

#define FLT_MANT_DIG 27
#define DBL_MANT_DIG 35
#define LDBL_MANT_DIG 35

#define FLT_DIG 7
#define DBL_DIG 10
#define LDBL_DIG 10

#define FLT_MIN_EXP (-255)
#define DBL_MIN_EXP (-2048)
#define LDBL_MIN_EXP (-2048)

#define FLT_MIN_10_EXP (-77)
#define DBL_MIN_10_EXP (-616)
#define LDBL_MIN_10_EXP (-616)

#define FLT_MAX_EXP 255
#define DBL_MAX_EXP 2047
#define LDBL_MAX_EXP 2047

#define FLT_MAX_10_EXP 76
#define DBL_MAX_10_EXP 616
#define LDBL_MAX_10_EXP 616

#define FLT_MAX 5.7896044e76F               /* (2^27 - 1) 2^228 */
#define DBL_MAX 1.6158503035e616            /* (2^35 - 1) 2^2012 */
#define LDBL_MAX 1.6158503035e616L

#define FLT_EPSILON 1.49011612e-8F          /* 2^-26 */
#define DBL_EPSILON 5.8207660913e-11        /* 2^-34 */
#define LDBL_EPSILON 5.8207660913e-11L

#define FLT_MIN 8.6361686e-78F              /* 2^-256 */
#define DBL_MIN 1.5471730237e-617           /* 2^-2049 */
#define LDBL_MIN 1.5471730237e-617L

#endif
