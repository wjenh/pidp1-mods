#ifndef COMPAT_BSD_CDEFS_H
#define COMPAT_BSD_CDEFS_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// The BSD sources' compiler markers.
// c1 has none of the attributes they stand for, so each marker is defined
// away.
// The identification strings, __RCSID and the rest, become an empty struct
// declaration rather than nothing, so the ';' a source puts after one still
// ends a declaration.
// A string kept in the program would cost words for text no one reads.
// 16-Dec-2026 claude - comments cleaned for the release.

#define __BEGIN_DECLS
#define __END_DECLS
#define __P(protos)     protos
#define __CONCAT(x, y)  x ## y
#define __STRING(x)     #x

#define __const         const
#define __signed        signed
#define __volatile      volatile
#define __inline        inline
#define __restrict      restrict

#ifndef __attribute__
#define __attribute__(x)
#endif

#define __dead
#define __dead2
#define __pure
#define __pure2
#define __unused
#define __used
#define __aligned(x)
#define __printflike(fmtarg, firstvararg)
#define __scanflike(fmtarg, firstvararg)
#define __format_arg(fmtarg)
#define __predict_true(exp)     (exp)
#define __predict_false(exp)    (exp)

// A const or volatile qualifier cast away, which c1 allows by a plain
// cast.
#define __DECONST(type, var)    ((type)(var))
#define __DEVOLATILE(type, var) ((type)(var))
#define __UNCONST(a)            ((void *)(a))

#define __IDSTRING(name, string)    struct __bsd_idstring
#define __RCSID(s)                  struct __bsd_idstring
#define __SCCSID(s)                 struct __bsd_idstring
#define __COPYRIGHT(s)              struct __bsd_idstring
#define __FBSDID(s)                 struct __bsd_idstring

#endif
