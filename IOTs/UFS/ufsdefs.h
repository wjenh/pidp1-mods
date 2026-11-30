#ifndef UFSDEFS_H
#define UFSDEFS_H
// These are for use with the UFS host filesystem access IOT 40.
// It is completely nonstandard.
// The closest historical equivalent would have been the MIT TX-0 link
// or the Stanford IBM 7090 link, but it is still not something
// that would have existed.
//
// It is here because the reality of emulation is that there is no
// actual PDP-1 running, it is just a program hosted on a native
// operating system.
// This is to allow the Unix V1 and the c1 C compiler access to
// the actual host file system.
//
// In text mode, transfers are in PDP-1 9 bit bytes mapped onto the host 8 bit bytes.
// Even bytes are in the high 9 bits, odd in the low.
// Transfers from the host to the PDP-1 side always fill full words,
// padding the low 9 bits with 0 if an odd number of bytes are transferred.
// The high 9th bit is discarded.
// Transfers from the PDP-1 side to the host always transfer the
// exact number of bytes requested.
//
// In binary mode, no translation is done.
// Each PDP-1 word is 4 host bytes, the 18 bits in the low bits of a 32-bit word
// in the host's byte order, as core memory is held, the high 14 bits 0.
// Lengths and positions still count PDP-1 bytes, 2 a word, so a transfer may
// start or end at a low half; the other half of that host word is kept.
// A file written to an odd byte count reads back one 0 byte longer.
// A read that meets a host word with any of its high 14 bits set, or the final
// partial word of a file whose size is not a multiple of 4, fails with UFS_ERR_WORD.
//
// The semantics match those of Unix open, close, remove, read, write, and lseek.
// On success IO holds the fd for open, the bytes moved for read and write,
// 0 from read at EOF, and 0 for the rest except seek.
// A seek returns the resulting position in IO and AC, IO holding the high 17 bits,
// AC the low 18 bits.
// A successful seek will always leave IO positive, a negative value is an error.

#define ufsopen iot 0040
#define ufsclose iot 0140
#define ufsdelete iot 0240
#define ufsread iot 0340
#define ufswrite iot 0440
#define ufsseek iot 0540

// Definitions for the error codes IOT_40 returns
// An error is signified by the high bit in a PDP-1 word set to 1
#define UFS_ERR_NONE 0
#define UFS_ERR_SET 0400000
#define UFS_ERR_NAME (UFS_ERR_SET | 01)
#define UFS_ERR_ADDR (UFS_ERR_SET | 02)
#define UFS_ERR_MODE (UFS_ERR_SET | 03)
#define UFS_ERR_EXIST (UFS_ERR_SET | 04)
#define UFS_ERR_ACCESS (UFS_ERR_SET | 05)
#define UFS_ERR_NOFILE (UFS_ERR_SET | 06)
#define UFS_ERR_ILLEGAL (UFS_ERR_SET | 07)
#define UFS_ERR_TOOMANY (UFS_ERR_SET | 010)
#define UFS_ERR_OPEN (UFS_ERR_SET | 011)
#define UFS_ERR_TOOBIG (UFS_ERR_SET | 012)
#define UFS_ERR_SEEK (UFS_ERR_SET | 013)
#define UFS_ERR_WORD (UFS_ERR_SET | 014)

#define hasUFSError(x) ((x) & UFS_ERR_SET)

// The mode flags
#define UFS_MODE_RDONLY 00
#define UFS_MODE_WRONLY 01
#define UFS_MODE_RDWR 02
#define UFS_MODE_APPEND 04
#define UFS_MODE_CREAT 010
#define UFS_MODE_TRUNC 020
#define UFS_MODE_BINARY 040

// Same for seek
#define UFS_SEEK_SET 00
#define UFS_SEEK_CUR 01
#define UFS_SEEK_END 02

#endif
