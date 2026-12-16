#ifndef COMPAT_BSD_TYPES_H
#define COMPAT_BSD_TYPES_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here are the sys/types.h replacements.
// The types c1 has already come from c1's headers or are repeated exactly
// as c1 has them (machine/ansi.h), so this header and c1's can be included
// in any order.
// 16-Dec-2026 claude - comments cleaned for the release.
#include <sys/cdefs.h>
#include <machine/ansi.h>
#include <stddef.h>

// bool as BSD's programs had it before C99, a char, for those that use it
// before defining it, as monop's deck.h does.
// It is a typedef, not a macro, so a program's "#define bool char" or
// <stdbool.h>'s "#define bool _Bool" coming later replaces it without a
// redefinition warning, and a program's identical typedef is accepted.
// After <stdbool.h> it is not defined here.
#ifndef bool
typedef char bool;
#endif

typedef _BSD_CLOCK_T_ clock_t;
typedef _BSD_SSIZE_T_ ssize_t;
typedef _BSD_TIME_T_ time_t;
typedef _BSD_OFF_T_ off_t;
typedef _BSD_UID_T_ uid_t;
typedef _BSD_GID_T_ gid_t;

// BSD fixed-width unsigned integer types.
// c1 has no exact widths, so each is the smallest type at least that wide.
// A char is 9 bits, an int 18 and a long 36.
typedef unsigned char u_int8_t;
typedef unsigned int u_int16_t;
typedef unsigned long u_int32_t;

// There is no 64-bit type.
// Each name is an incomplete struct, so a variable of one is an error at
// its declaration, "storage size ... isn't known", while a pointer to one,
// which some headers declare and never use, is allowed.
struct BSD_ILLEGAL_TYPE;
typedef struct BSD_ILLEGAL_TYPE u_int64_t;

// BSD traditional shorthand unsigned types
typedef unsigned char  u_char;
typedef unsigned short u_short;
typedef unsigned int   u_int;
typedef unsigned long  u_long;

// BSD unprefixed shorthand types
typedef unsigned char  unchar;
typedef unsigned short ushort;
typedef unsigned int   uint;
typedef unsigned long  ulong;

// BSD quad and pointer-sized types
typedef struct BSD_ILLEGAL_TYPE quad_t;
typedef struct BSD_ILLEGAL_TYPE u_quad_t;
typedef quad_t *qaddr_t;
typedef char *caddr_t;
typedef int register_t;
typedef unsigned int u_register_t;

// Types for stat and fstat, and the process calls
typedef int dev_t;
typedef int ino_t;
typedef int mode_t;
typedef unsigned short nlink_t;
typedef int pid_t;

// Misc
typedef long daddr_t;
typedef long key_t;

// A long, so a full second of microseconds, usleep's 1000000, fits.
// An unsigned int holds only 262143.
typedef unsigned long useconds_t;

#endif
