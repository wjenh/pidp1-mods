/* termios.h - the console's terminal settings, POSIX's interface.
   tcgetattr and tcsetattr act on a descriptor open on the console, 0, 1
   and 2 at the start, all of them sharing the one console's settings.
   Any other descriptor gives -1 with errno ENOTTY.
   The settings start as c1's line editor has them at every start, a
   restart included, so a program that sets nothing reads lines as the
   line editor does.
   At the start these settings hold:
       ICANON, ECHO, ECHOE, ECHOK, ISIG, IEXTEN, ICRNL, OPOST, ONLCR, CS8
       and CREAD are set.
       VINTR is ^C, VERASE is DEL, VMIN is 1 and VTIME is 0.
       BS also erases while VERASE is DEL.
       Every other key is off, _POSIX_VDISABLE.
       The speed is B9600.

   These settings act:
     ICANON cleared selects character mode.
       A read returns after VMIN chars, VTIME, in tenths of a second,
       timing it as POSIX gives its four cases.
       The erase and kill keys are data.
     ECHO cleared echoes nothing.
       ECHONL echoes a line's end even then.
       ECHOE cleared echoes the erase key itself, not BS, space, BS.
       ECHOK echoes a line's end after the kill key.
     ISIG makes VINTR raise SIGINT, VQUIT SIGQUIT and VSUSP SIGTSTP.
       With ISIG cleared these keys are data.
       NOFLSH keeps the line collected at such a signal.
     VERASE, VKILL, VWERASE under IEXTEN, VEOF and VEOL act in canonical
       mode.
       VEOF at a line's start is the end of input.
     ICRNL, IGNCR and ISTRIP act on each char read.
       A Return reaches the program as a CR, so it reads as '\n' under
       ICRNL and as '\r' without it.
       DCS2 turns a caller's CR LF and CR NUL into one char, and the
       typewriter's carriage return is one char.
   Every other setting is kept, tcgetattr giving back what tcsetattr was
   given, and changes nothing.
   These are c_oflag, c_cflag and the speeds, flow control (IXON, IXOFF,
   VSTART, VSTOP) and INLCR.
   DCS2's telnet framing sends every LF as CR LF, no line has a speed, and
   no char arrives as a LF.
   On the typewriter the echo is the hardware's, which no setting hides.
   The punch has no input.
   tcdrain, tcflow and tcsendbreak do nothing, since console output is
   never held.
   tcflush and TCSAFLUSH drop the input collected and waiting.
   The four flag fields' constants are unsigned, as tcflag_t is, so the
   usual t.c_lflag &= ~(ICANON | ECHO) clears just those bits.
   The complement of an int, a negative number, would be converted to
   unsigned by its value, which on a ones' complement machine is its bits
   plus 1.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_TERMIOS_H
#define _C1_TERMIOS_H

typedef unsigned tcflag_t;
typedef unsigned char cc_t;
typedef unsigned speed_t;

#define NCCS 17
#define _POSIX_VDISABLE 0

struct termios
{
    tcflag_t c_iflag;
    tcflag_t c_oflag;
    tcflag_t c_cflag;
    tcflag_t c_lflag;
    cc_t c_cc[NCCS];
    speed_t c_ispeed;
    speed_t c_ospeed;
};

/* c_cc's entries */
#define VINTR 0
#define VQUIT 1
#define VERASE 2
#define VKILL 3
#define VEOF 4
#define VTIME 5
#define VMIN 6
#define VSWTC 7
#define VSTART 8
#define VSTOP 9
#define VSUSP 10
#define VEOL 11
#define VREPRINT 12
#define VDISCARD 13
#define VWERASE 14
#define VLNEXT 15
#define VEOL2 16

/* c_iflag */
#define IGNBRK 01u
#define BRKINT 02u
#define IGNPAR 04u
#define PARMRK 010u
#define INPCK 020u
#define ISTRIP 040u
#define INLCR 0100u
#define IGNCR 0200u
#define ICRNL 0400u
#define IUCLC 01000u
#define IXON 02000u
#define IXANY 04000u
#define IXOFF 010000u
#define IMAXBEL 020000u
#define IUTF8 040000u

/* c_oflag */
#define OPOST 01u
#define OLCUC 02u
#define ONLCR 04u
#define OCRNL 010u
#define ONOCR 020u
#define ONLRET 040u
#define OFILL 0100u
#define OFDEL 0200u
#define NLDLY 0400u
#define NL0 0u
#define NL1 0400u
#define CRDLY 03000u
#define CR0 0u
#define CR1 01000u
#define CR2 02000u
#define CR3 03000u
#define TABDLY 014000u
#define TAB0 0u
#define TAB1 04000u
#define TAB2 010000u
#define TAB3 014000u
#define XTABS 014000u
#define BSDLY 020000u
#define BS0 0u
#define BS1 020000u
#define VTDLY 040000u
#define VT0 0u
#define VT1 040000u
#define FFDLY 0100000u
#define FF0 0u
#define FF1 0100000u

/* c_cflag */
#define CSIZE 060u
#define CS5 0u
#define CS6 020u
#define CS7 040u
#define CS8 060u
#define CSTOPB 0100u
#define CREAD 0200u
#define PARENB 0400u
#define PARODD 01000u
#define HUPCL 02000u
#define CLOCAL 04000u

/* c_lflag */
#define ISIG 01u
#define ICANON 02u
#define XCASE 04u
#define ECHO 010u
#define ECHOE 020u
#define ECHOK 040u
#define ECHONL 0100u
#define NOFLSH 0200u
#define TOSTOP 0400u
#define ECHOCTL 01000u
#define ECHOPRT 02000u
#define ECHOKE 04000u
#define FLUSHO 010000u
#define PENDIN 040000u
#define IEXTEN 0100000u

/* the speeds */
#define B0 0
#define B50 01
#define B75 02
#define B110 03
#define B134 04
#define B150 05
#define B200 06
#define B300 07
#define B600 010
#define B1200 011
#define B1800 012
#define B2400 013
#define B4800 014
#define B9600 015
#define B19200 016
#define B38400 017
#define B57600 010001
#define B115200 010002
#define B230400 010003

/* tcsetattr's when */
#define TCSANOW 0
#define TCSADRAIN 1
#define TCSAFLUSH 2

/* tcflush's queue */
#define TCIFLUSH 0
#define TCOFLUSH 1
#define TCIOFLUSH 2

/* tcflow's action */
#define TCOOFF 0
#define TCOON 1
#define TCIOFF 2
#define TCION 3

/* the settings at every start, for the library, which keeps the
   console's as their difference from these */
#define __C1_TIO_IFLAG ICRNL
#define __C1_TIO_OFLAG (OPOST | ONLCR)
#define __C1_TIO_CFLAG (CS8 | CREAD)
#define __C1_TIO_LFLAG (ISIG | ICANON | ECHO | ECHOE | ECHOK | IEXTEN)
#define __C1_TIO_INTR 003
#define __C1_TIO_ERASE 0177
#define __C1_TIO_MIN 1
#define __C1_TIO_SPEED B9600

int tcgetattr(int fd, struct termios *t);
int tcsetattr(int fd, int when, const struct termios *t);
int tcdrain(int fd);
int tcflush(int fd, int queue);
int tcflow(int fd, int action);
int tcsendbreak(int fd, int duration);
speed_t cfgetispeed(const struct termios *t);
speed_t cfgetospeed(const struct termios *t);
int cfsetispeed(struct termios *t, speed_t speed);
int cfsetospeed(struct termios *t, speed_t speed);
void cfmakeraw(struct termios *t);

#endif
