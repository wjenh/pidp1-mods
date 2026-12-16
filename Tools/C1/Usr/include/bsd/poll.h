#ifndef COMPAT_BSD_POLL_H
#define COMPAT_BSD_POLL_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here are poll() and ppoll().
// 16-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)

#include <sys/types.h>
#include <time.h>
#include <signal.h>

struct pollfd {
    int fd;         /* the descriptor */
    short events;   /* what is asked for */
    short revents;  /* what is found */
};

typedef unsigned int nfds_t;

#define POLLIN 0001
#define POLLPRI 0002
#define POLLOUT 0004
#define POLLERR 0010
#define POLLHUP 0020
#define POLLNVAL 0040
#define POLLRDNORM 0100
#define POLLWRNORM POLLOUT

#define INFTIM (-1)

// The console, descriptors 0, 1 and 2, is ready to read when console_ready()
// of <pdp1/console.h> says a key, or the caller's loss, is waiting.
// That is DCS2 only, so on the typewriter a read is never ready.
// The console is always ready to write.
// Any other open descriptor is always ready both ways, as a file is.
// One not open gives POLLNVAL, and a negative fd is skipped.
// Each call waits until one is ready or the time is up.
// The timeout of poll() is in milliseconds, INFTIM for no limit.
// The *timeout of ppoll() is NULL for no limit, rounded up to the
// millisecond, and its sigmask is ignored, since the layer's masks block
// nothing (<signal.h>).
// The alarm's SIGALRM can come in the wait, which then goes on.
// Returns how many have revents set, 0 when the time ran out first.
int poll(struct pollfd *fds, nfds_t nfds, int timeout);
int ppoll(struct pollfd *fds, nfds_t nfds, const struct timespec *timeout, const sigset_t *sigmask);

#endif
