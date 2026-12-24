// termios.c - the <termios.h> functions over the console's settings.
// The console's settings are in __c1_tio, held as their difference from
// the settings at every start, the __C1_TIO_ names of <termios.h>.
// The start-up code zeroes the uninitialized statics, so the settings are
// the default at every start, a -restartable restart included.
// stdio.c's line editor and fd.c's read act on the settings.
// The settings exist only in a program that names tcsetattr or tcflush,
// for which c1 defines __C1_TERMIOS.
// Without those calls the settings never change, and tcgetattr gives the
// default.
// The console's descriptors are 0, 1 and 2, which fd.c keeps open on the
// console at all times.
// Any other open descriptor is not a terminal.
//
// 14-Dec-2026 claude - initial version
// 16-Dec-2026 claude - comments cleaned for the release.
// 23-Dec-2026 claude - #pragma console(none), under __C1_NO_CONSOLE.

#include <termios.h>
#include <errno.h>

int __c1_fdopen(int fd);            // in fd.c, nonzero for an open descriptor
void __c1_conflush(void);           // in stdio.c, drops the console's input

#ifdef __C1_TERMIOS
struct termios __c1_tio;

// Nonzero while a ^C typed during a console write is data, because ISIG
// is cleared or VINTR is another key.
// The run-time's write check, __iwtst in console.am1, reads this word by
// its full address, C1_TIOINTR, and looks for nothing while it is set.
// The next read then takes the char and acts on it as the settings say.
int __c1_tiointr;
#endif

// The settings at every start.
static const struct termios gDef =
{
    __C1_TIO_IFLAG, __C1_TIO_OFLAG, __C1_TIO_CFLAG, __C1_TIO_LFLAG,
    { __C1_TIO_INTR, 0, __C1_TIO_ERASE, 0, 0, 0, __C1_TIO_MIN },
    __C1_TIO_SPEED, __C1_TIO_SPEED
};

// The words of a struct termios.
// The c_cc chars pack two to a word, and the low half of its last word is
// unused.
#define TIO_WORDS   ( sizeof(struct termios) / sizeof(unsigned) )

#ifdef __C1_TERMIOS
// Stores each word of fromP XOR the same word of gDef into toP, turning
// settings into their difference from the default, or back.
// It works by words, not a statement per field, to keep the code small.
static void
tioXor(unsigned *toP, const unsigned *fromP)
{
const unsigned *defP;
unsigned n;

    defP = (const unsigned *)&gDef;
    for( n = TIO_WORDS; n > 0; n-- )
    {
        *toP = (*fromP ^ *defP);
        toP++;
        fromP++;
        defP++;
    }
}
#endif

// Returns nonzero when fd is open on the console.
// Returns 0 with errno ENOTTY for another open descriptor, or EBADF for
// one not open.
// Notes:
// - fd.c is asked only under __C1_STREAMS, the stream layer, which is the
//   one way to open another descriptor.
// - Without the stream layer every other descriptor is not open, and
//   fd.c's table and drivers stay out of a curses program that opens
//   nothing.
static int
conFd(int fd)
{
    if( (fd >= 0) && (fd < 3) )
    {
        return 1;
    }
#ifdef __C1_STREAMS
    if( __c1_fdopen(fd) )
    {
        errno = ENOTTY;
    }
#else
    errno = EBADF;
#endif
    return 0;
}

// Copies the console's settings into tP.
// Returns 0, or -1 with errno set when fd is not the console's.
int
tcgetattr(int fd, struct termios *tP)
{
    if( !conFd(fd) )
    {
        return -1;
    }
#ifdef __C1_TERMIOS
    tioXor((unsigned *)tP, (const unsigned *)&__c1_tio);
#else
    // The settings are never set, so they are the default.
    *tP = gDef;
#endif
    return 0;
}

// Sets the console's settings from tP immediately for any when, since
// console output is never held.
// Returns 0, or -1 with errno set when fd is not the console's or when is
// none of the three.
// Notes:
// - TCSAFLUSH also drops the input collected and waiting.
// - Every field is kept, so tcgetattr gives back what was set.
//   <termios.h> lists the settings that act.
int
tcsetattr(int fd, int when, const struct termios *tP)
{
    if( !conFd(fd) )
    {
        return -1;
    }
    if( (when != TCSANOW) && (when != TCSADRAIN) && (when != TCSAFLUSH) )
    {
        errno = EINVAL;
        return -1;
    }
#ifndef __C1_NO_CONSOLE
    if( when == TCSAFLUSH )
    {
        __c1_conflush();
    }
#endif
#if defined(__C1_TERMIOS) && !defined(_C1_CONTROL_TCSETATTR_NOTHING)
    tioXor((unsigned *)&__c1_tio, (const unsigned *)tP);
    __c1_tiointr = ( !(tP->c_lflag & ISIG) || (tP->c_cc[VINTR] != __C1_TIO_INTR) );
#endif
    return 0;
}

// Waits for the console's output to be sent, which it always is.
// Returns 0, or -1 with errno set when fd is not the console's.
int
tcdrain(int fd)
{
    return ( conFd(fd)?0:-1 );
}

// Drops the console's input, collected and waiting, for TCIFLUSH and
// TCIOFLUSH.
// Output is never held, so TCOFLUSH has none to drop.
// Returns 0, or -1 with errno set when fd is not the console's or queue is
// none of the three.
int
tcflush(int fd, int queue)
{
    if( !conFd(fd) )
    {
        return -1;
    }
    if( (queue != TCIFLUSH) && (queue != TCOFLUSH) && (queue != TCIOFLUSH) )
    {
        errno = EINVAL;
        return -1;
    }
#ifndef __C1_NO_CONSOLE
    if( queue != TCOFLUSH )
    {
        __c1_conflush();
    }
#endif
    return 0;
}

// Does nothing, since no console line here can suspend or restart its
// output or input.
// Returns 0, or -1 with errno set when fd is not the console's or action
// is none of the four.
int
tcflow(int fd, int action)
{
    if( !conFd(fd) )
    {
        return -1;
    }
    if( (action < TCOOFF) || (action > TCION) )
    {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

// Sends nothing, since no console line here has a break.
// Returns 0, or -1 with errno set when fd is not the console's.
int
tcsendbreak(int fd, int duration)
{
    (void)duration;
    return ( conFd(fd)?0:-1 );
}

// Returns the input speed held in tP, which no line acts on.
speed_t
cfgetispeed(const struct termios *tP)
{
    return tP->c_ispeed;
}

// Returns the output speed held in tP, which no line acts on.
speed_t
cfgetospeed(const struct termios *tP)
{
    return tP->c_ospeed;
}

// Returns nonzero for the value of one of the B names in <termios.h>.
static int
speedKnown(speed_t speed)
{
    return ( (speed <= B38400) || ((speed >= B57600) && (speed <= B230400)) );
}

// Sets the input speed in tP, which is kept and not acted on.
// Returns 0, or -1 with errno EINVAL for a value that is not a B name's.
int
cfsetispeed(struct termios *tP, speed_t speed)
{
    if( !speedKnown(speed) )
    {
        errno = EINVAL;
        return -1;
    }
    tP->c_ispeed = speed;
    return 0;
}

// Sets the output speed in tP, which is kept and not acted on.
// Returns 0, or -1 with errno EINVAL for a value that is not a B name's.
int
cfsetospeed(struct termios *tP, speed_t speed)
{
    if( !speedKnown(speed) )
    {
        errno = EINVAL;
        return -1;
    }
    tP->c_ospeed = speed;
    return 0;
}

// Makes tP raw as glibc's cfmakeraw does.
// Input is a char at a time, unechoed, with no signal keys, no input
// mapping, and eight bits.
void
cfmakeraw(struct termios *tP)
{
    tP->c_iflag = (tP->c_iflag & ~(unsigned)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON));
    tP->c_oflag = (tP->c_oflag & ~(unsigned)OPOST);
    tP->c_lflag = (tP->c_lflag & ~(unsigned)(ECHO | ECHONL | ICANON | ISIG | IEXTEN));
    tP->c_cflag = ((tP->c_cflag & ~(unsigned)(CSIZE | PARENB)) | CS8);
    tP->c_cc[VMIN] = 1;
    tP->c_cc[VTIME] = 0;
}
