/* errno.h - c1's error numbers, set by the descriptor and stream functions
   when they fail, by the mathematical functions and strtod (EDOM,
   ERANGE), and by malloc, calloc and realloc (ENOMEM), with Linux's
   values.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_ERRNO_H
#define _C1_ERRNO_H

extern int errno;

#define ENOENT 2        /* no such file */
#define EIO 5           /* the device failed */
#define ENXIO 6         /* no such drive, tracks or medium */
#define EBADF 9         /* not an open descriptor, or not open that way */
#define EAGAIN 11       /* non-blocking, and nothing to read or no room yet */
#define ENOMEM 12       /* the heap has no free block large enough */
#define EACCES 13       /* the device or file does not allow it */
#define EBUSY 16        /* a file of the volume, or the printer, is open */
#define EEXIST 17       /* it exists already */
#define ENODEV 19       /* no driver for the name, see #pragma device */
#define EINVAL 22       /* a bad name, option, request or argument */
#define EMFILE 24       /* no free descriptor */
#define ENOTTY 25       /* not the console, for <termios.h>'s functions */
#define EFBIG 27        /* past the file's allocation */
#define ENOSPC 28       /* the volume is full */
#define ESPIPE 29       /* a device that cannot seek */
#define EROFS 30        /* the medium is write-locked */
#define EPIPE 32        /* the DCS2 caller is gone */
#define EDOM 33         /* a mathematical function's argument is outside its domain */
#define ERANGE 34       /* a result is outside the floating range */
#define EOVERFLOW 75    /* unused, since off_t is a long */
#define EILSEQ 84       /* C99's, unused since every char is a character */

#endif
