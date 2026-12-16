#ifndef COMPAT_BSD_ENDIAN_H
#define COMPAT_BSD_ENDIAN_H
#pragma library(bsd)
// These replace the BSD endian functions as appropriate for the PDP-1.
// The c1 compiler uses big endian, so the first char of an int or a long is
// its high 9 bits.
// A char here is 9 bits, so an int holds two and a long four, and the "16"
// and "32" forms reorder those 9-bit chars.
// The function htole16 swaps an int's two halves, and htole32 reverses a
// long's four chars.
// The be forms are identities.
// Data written by an 8-bit machine is a different matter that no macro
// here solves.
// Its bytes are not these chars, and must be unpacked from the file by the
// program.
// The le forms are package functions, so an argument with a side effect
// is evaluated once.
// 16-Dec-2026 claude - comments cleaned for the release.

#define LITTLE_ENDIAN   1234
#define BIG_ENDIAN      4321
#define PDP_ENDIAN      3412
#define BYTE_ORDER      BIG_ENDIAN
#define _LITTLE_ENDIAN  LITTLE_ENDIAN
#define _BIG_ENDIAN     BIG_ENDIAN
#define _PDP_ENDIAN     PDP_ENDIAN
#define _BYTE_ORDER     BYTE_ORDER

unsigned int __bsd_bswap16(unsigned int x);
unsigned long __bsd_bswap32(unsigned long x);

#define htobe16(x)  ((unsigned int)(x))
#define be16toh(x)  ((unsigned int)(x))
#define htole16(x)  __bsd_bswap16(x)
#define le16toh(x)  __bsd_bswap16(x)

#define htobe32(x)  ((unsigned long)(x))
#define be32toh(x)  ((unsigned long)(x))
#define htole32(x)  __bsd_bswap32(x)
#define le32toh(x)  __bsd_bswap32(x)

#define htobe64(host_64bits) UNSUPPORTED_64BIT_ENDIAN
#define htole64(host_64bits) UNSUPPORTED_64BIT_ENDIAN
#define be64toh(big_endian_64bits) UNSUPPORTED_64BIT_ENDIAN
#define le64toh(little_endian_64bits) UNSUPPORTED_64BIT_ENDIAN
#endif
