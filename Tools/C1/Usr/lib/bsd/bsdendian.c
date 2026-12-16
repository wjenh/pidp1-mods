// The byte-order swaps behind <sys/endian.h>'s little-endian forms, on
// the PDP-1's 9-bit chars, two in an int and four in a long.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <sys/endian.h>

// Returns x with its two 9-bit chars swapped.
unsigned int
__bsd_bswap16(unsigned int x)
{
    return ((x << 9) | (x >> 9));
}

// Returns x with its four 9-bit chars in reverse order.
unsigned long
__bsd_bswap32(unsigned long x)
{
    return (((x & 0777UL) << 27) | ((x & 0777000UL) << 9) | ((x >> 9) & 0777000UL) | ((x >> 27) & 0777UL));
}
