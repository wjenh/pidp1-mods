/* unistd.h - c1's descriptors.
   0, 1 and 2 are the console, whichever <pdp1/console.h> has chosen.
   open gives the rest, up to FOPEN_MAX in all.
   A read of the console, the typewriter or a DCS2 line returns at the end
   of a line, or once nothing more is waiting.
   A read of 0 chars is the end of the input.
   off_t is a long, so lseek reaches every char of the raw drum and a
   tape.
   alarm sets the one alarm, SIGALRM's, seconds from now, or clears it
   for 0.
   It returns the seconds left of the alarm it replaces, rounded up.
   The signal comes at a wait, as <signal.h> describes.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_UNISTD_H
#define _C1_UNISTD_H

#include <stddef.h>

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2

typedef long off_t;
typedef int ssize_t;

int read(int fd, void *buf, int n);
int write(int fd, const void *buf, int n);
int close(int fd);
off_t lseek(int fd, off_t offset, int whence);
unsigned alarm(unsigned seconds);

#endif
