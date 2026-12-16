/* fcntl.h - c1's open and fcntl.
   open takes a device by one of these names:
       "tty", "ptr", "ptp", "dcs" or "dcs:PORT",
       "drum" or "drum:F-L", for tracks F to L in decimal,
       "microtape:U".
   Only the drivers a #pragma device names are linked.
   open of any other name fails with ENODEV.
   Without a #pragma device only the console's names open, "tty", and
   "dcs" when the console can be DCS2.
   open moves chars as they are.
   O_TEXT, which fopen gives unless its mode has a b, makes a text stream.
   In a text stream a paper tape's blank frames are skipped and a DCS2
   caller's return reads as '\n'.
   O_BINARY, which fopen gives with a b, matters only to a host file,
   described below.
   The raw drum and tape move whole words, two chars each, text or not.
   An odd count, position or buffer is refused with EINVAL.
   On a tape, anything but whole blocks of 512 chars from a block's start
   is also refused.

   With #pragma device(fs), "drum:F-L:NAME" and "microtape:U:NAME" are
   file NAME, 1 to 9 chars, on the volume of those tracks or that tape.
   "drum:F:NAME" is file NAME on the volume whose first track is F, at
   the size its directory records.
   In text mode '\n' is stored as CR, as the volume's text files are.
   A file O_CREAT makes gets the volume's largest gap, or N blocks when
   fopen's options hold "blocks=N".
   It is trimmed to its actual length at close.
   O_TRUNC on a file that exists writes a new file, which replaces the
   existing one at close.
   A file never grows past its allocation.
   A write past it fails with EFBIG.

   With #pragma device(ufs), "ufs:PATH" is the Linux host's file PATH,
   relative to the emulator's working directory.
   So is any name that is no device's, alone or before a ':'.
   Without O_BINARY its chars cross as 8 bits.
   The 9th bit is lost on a write and 0 on a read.
   Text mode changes nothing, since '\n' is the host's LF.
   With O_BINARY the file holds PDP-1 words, each 4 host bytes, a 32-bit
   value in the host's byte order with the word in its low 18 bits.
   A word holds two chars, the even one in the high half, and each char
   keeps its 9 bits.
   Offsets still count chars.
   A file written to an odd count reads back one 0 char longer, and
   O_APPEND writes from the word after its end.
   A read that meets a host word with a bit above the 18 set, or a final
   partial word, fails with EIO.
   A host file of bytes is opened without O_BINARY.
   Under O_CREAT, open's third argument gives a file it makes its
   permissions, and the host's umask applies.
   fopen gives 0666.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_FCNTL_H
#define _C1_FCNTL_H

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_ACCMODE 3
#define O_CREAT 0100
#define O_TRUNC 01000
#define O_APPEND 02000
#define O_NONBLOCK 04000
#define O_TEXT 020000
#define O_BINARY 040000

#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4

int open(const char *name, int flags, ...);
int fcntl(int fd, int cmd, ...);

#endif
