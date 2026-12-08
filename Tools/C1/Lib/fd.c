// fd.c - c1's descriptors, FOPEN_MAX of them.
// 0, 1 and 2 are the console of the moment, the rest opened by name on the
// drivers the program's #pragma device names.
// Each driver is compiled only when named (devices.c gives the library
// __C1_DEV_<NAME>), so one not named is never reached, and open of its
// name fails with ENODEV.
// The drivers' IOTs are run-time functions in am1 (devio.am1, dcs.am1).
//
// The console's descriptors keep the console's behavior; a read is
// getchar's edited line, a write is putchar, and closing them does nothing.
// The typewriter ("tty") reads each key unedited and prints through the
// console's FIODEC table, sharing its case shift.
// The punch ("ptp") takes every char as a frame; the reader ("ptr") gives
// every frame as a char, skipping blank frames in text mode, and reads the
// end of the tape once no frame has come for DC_TIMEOUT milliseconds after
// the first.
// A DCS2 stream ("dcs:PORT") is a server channel, the lowest free from 1
// up, opened after one reset of DCS2 a program; "dcs" and "dcs:2030" are
// the console's line 0, sharing its state with putchar and getchar.
// A channel keeps the console line's states, closed, listening, connected
// and lost; a lost caller reads as the end of the input and writes fail
// with EPIPE until devctl(fd, DC_WAIT, 0).
// Reading a channel takes it by roc, so the scanner's choice never matters.
// A DCS2 stream in text mode (fopen without "b") reads a line's end,
// however the caller sends it, as '\n'; '\n' is written as it is, which
// DCS2's telnet mode sends as CR LF (a CR written alone goes as CR NUL).
//
// The raw drum ("drum", "drum:F-L") and the raw microtape ("microtape:U")
// bypass the file system, with no directory, no blocks on the drum and no
// buffer, the words moved straight between the device and the program's
// array, two chars a word.
// A count or a position in chars that is odd, or a buffer at an odd byte
// address, is refused (EINVAL); on a tape, which moves only whole blocks
// of 0400 words, so is a count that is not whole blocks or a position not
// at a block's start.
// A position is kept as a block of 0400 words and a word within it, since
// a drum of 131072 words or a tape of 147456 has more words than an int
// counts; devctl's DC_SEEKBLOCK reaches any block, and lseek, its off_t a
// long, any char.
// The range's word w of its track k is drum track F + k's word w; the drum
// driver refuses tracks holding the program's overlays (EACCES), read from
// am1's table at run time.
//
// Files on a volume ("drum:F-L:NAME", "drum:F:NAME", "microtape:U:NAME")
// go through the file system's library (Am1Includes' FILESYSTEM, #pragma
// device(fs)), which c1 places outside bank 0; their section below says
// how.
//
// The line printer ("lpt", "lpt:PATH") is written only, one descriptor at
// a time, a line of up to 120 chars gathered in the printer's buffer and
// printed at '\n'; its section below says how.
//
// A file of the Linux host ("ufs:PATH", or with #pragma device(ufs) any
// name that is no device's) goes through IOT 40, its reads buffered, its
// writes too under #pragma device(ufs(buffered)), PDP-1 words under
// O_BINARY; its section below says how.
//
// fgetc and fgets take a host or volume file's chars straight from its
// buffer through a read window, and fputc and fputs put them there through
// a write window; their section below says how.
//
// Every descriptor the program opened is closed at each of its ends, since
// the start-up code and __fault call __c1_closeall.
//
// 06-Dec-2026 claude - comments cleaned for the release.
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <pdp1/devctl.h>

#if defined(__C1_DEV_DCS) || defined(__C1_DEV_DCS0)
#define C1_ANY_DCS 1
#endif
#if defined(__C1_DEV_DRUM) || defined(__C1_DEV_MICROTAPE)
#define C1_ANY_RAW 1
#endif
#if defined(__C1_DEV_UFS) || defined(__C1_DEV_FS)
#define C1_FAST 1           // the read window, for a buffered file
#endif
#if defined(__C1_DEV_FS) || defined(__C1_UFS_WBUF)
#define C1_WFAST 1          // the write window, for a file whose writes
                            // are buffered
#endif

// The drivers.
#define DRV_CONSOLE 1
#define DRV_TTY 2
#define DRV_PTR 3
#define DRV_PTP 4
#define DRV_DCS 5
#define DRV_DRUM 6
#define DRV_MT 7
#define DRV_FILE 8
#define DRV_LPT 9
#define DRV_UFS 10

// A descriptor's DF_ flags, beside the O_ flags it was opened with.
#define DF_DIRTY 04         // a file: its block buffer holds unwritten chars;
                            // a host file: its buffer holds chars written,
                            // state of them, not yet sent
#define DF_NEW 010          // a file: made by this open, trimmed at close
#define DF_SCRATCH 020      // a file: written under a scratch name, renamed
                            // over the file it replaces at close
#define DF_ODDKNOWN 040     // a text file: whether its last word holds one
                            // char is known
#define DF_TEMP 0400        // a file: tmpfile's, deleted at close
#define DF_SEEN 010000      // the reader has given a frame
#define DF_CR 040000        // DCS2 text mode: the last char read was a CR;
                            // O_BINARY's bit, which the open reads from
                            // its flags and does not keep
#define DF_EOF 0100000      // a read found the end of the input
#define DF_ERR 0200000      // a read or write failed

// getOne's results besides a char.
#define G_EOF (-1)
#define G_WAIT (-2)
#define G_ERR (-3)

// DCS2's channel status bits (DCS/dcs2defs.ah) and requests.
#define DSF_CON 04
#define DSF_FUL 010
#define DSF_RDY 020
#define DSF_SER 040
#define DSF_CLS 0100
#define SCB_BND 020000

// A DCS2 channel's states, as dcs.am1's __dcsst has them for line 0.
#define DS_CLOSED 0
#define DS_LISTEN 1
#define DS_CONN 2
#define DS_LOST 3

// A DCS2 channel's mode, as devio.am1's __c1_dcsset takes it.
#define DM_TELNET 1
#define DM_ECHO 2
#define DM_FIODEC 4

#define CONSOLE_PORT 2030
#define PTR_WAIT 1000       // the reader's end-of-tape wait at open, in ms

// The raw devices' geometry, and the block layer's status codes
// (Am1Includes' FILESYSTEM/fs.ah) that a raw transfer may give.
#define BLOCK_WORDS 0400
#define TRACK_WORDS 010000
#define TRACK_BLOCKS 16
#define DRUM_TRACKS 32
#define TAPE_BLOCKS 576
#define TAPE_DRIVES 8
#define FS_ENOUNIT 1
#define FS_ENOMEDIUM 2
#define FS_ELOCKED 3
#define FS_EXFER 023
#define MT_NAME_MAX 80      // a tape image's name, in chars

#ifdef __C1_DEV_FS
// The file system's other status codes (Am1Includes' FILESYSTEM/fs.ah),
// the words of a handle and of a file descriptor, and the calls
// devio.am1's __c1_fscall makes.
#define FS_ENOFS 7
#define FS_EFOREIGN 010
#define FS_ENAME 011
#define FS_EEXISTS 012
#define FS_ENOTFOUND 013
#define FS_EDIRFULL 014
#define FS_ENOSPACE 015
#define FS_ERANGE 016
#define FS_EREADONLY 017
#define FS_EBADFD 020
#define FS_HANDLEW 01047
#define FS_HBLKS 7          // a handle's word: the volume's blocks
#define FS_FILEW 012
#define FS_FALLOC 3         // the blocks allocated
#define FS_FLEN 4           // the length in words
#define FS_FINFO 6          // the information word, bit 0 read-only
#define FS_MAXBLKS 0777
#define FS_NAME_MAX 9
#define NAME_WORDS 5        // a name and its zero, from a word's start

#define FC_OPEN 1
#define FC_CREATE 2
#define FC_CLOSE 3
#define FC_READ 4
#define FC_WRITE 5
#define FC_SEEK 6
#define FC_TRIM 7
#define FC_RENAME 8
#define FC_DELETE 9
#define FC_FREE 10
#define FC_DRMOUNT 11
#define FC_DRFORMAT 12
#define FC_MTMOUNT 13
#define FC_MTFORMAT 14

#define FS_VOLS __C1_DEV_FS     // the volumes mounted at once
#define FS_SLOTS __C1_FS_FILES  // the volume files open at once
#define BLOCK_CHARS 01000
#endif

#ifdef __C1_DEV_LPT
// The printer's type, 62 or 64, which #pragma device's lpt or lpt(64)
// gives.
#define LPT_TYPE __C1_DEV_LPT

// The printers' IOTs (Docs/UsingTheType62LinePrinter.md and
// UsingTheType64LinePrinter.md), the device and pulse bits __c1_iot
// takes; LPT_WAIT is the IOT's wait, a spacing format goes in 0700.
// The two printers give the same codes different meanings, and only lpf
// and lpm are common to both.
#define LPT_WAIT 010000
#define LPT_PRL 0045        // Type 62: print, the position back to 0
#define LPT_FLB 01045       // Type 62: load the chars in IO
#define LPT_SLP 02045       // Type 62: write the line, space by a format
#define LPT_LPB 0045        // Type 64: load the chars in IO
#define LPT_PAS 01045       // Type 64: print and space by a format
#define LPT_LPC 02045       // Type 64: clear the buffer
#define LPT_LPF 03045       // both: the host file, IO a name's word or 0
#define LPT_LPM 03145       // both: the mode, IO's LM_ bits
#define LM_ASCII 1          // ASCII chars, two a word; else FIODEC, three
#define LM_CLOSE 2          // close the host file, reset the line count
                            // and the FIODEC shift
// The spacing formats, as each printer's default spacing tape has them.
// A line on the Type 62 is format 0, on the Type 64 format 1 (its 0 is
// overstrike); a form feed is format 7 on both.
#if LPT_TYPE == 64
#define LPT_LINE 1
#else
#define LPT_LINE 0
#endif
#define LPT_FF 7
#define LPT_WIDTH 120       // the chars in a line
#define LPT_NAME_MAX 80     // a host file's name, in chars
#define LPT_TAB 8           // '\t' moves to the next multiple of this column

// A printer descriptor's mode bits, in its mode.
#define LP_FIODEC 1         // the chars written are FIODEC codes
#define LP_NAMED 2          // opened with a host file's name
#define LP_PART 4           // chars loaded since the last line printed
#define LP_UPPER 010        // FIODEC: the last shift was upper case

#define FIO_STOP 013
#define FIO_LOWER 072
#define FIO_UPPER 074
#define FIO_CR 077
#endif

typedef struct Desc
{
    int drv;                // DRV_, 0 when free
    unsigned flags;         // the O_ flags, and the DF_ flags
    int unit;               // DCS2: its channel; the printer: the FIODEC
                            // codes not yet loaded; a host file: the
                            // host's descriptor
    int state;              // DCS2: its state, for a channel past 0; the
                            // printer: how many codes unit holds; a host
                            // file: the chars its buffer holds, read
                            // ahead, or written under DF_DIRTY
    int arg;                // DCS2: its port; the reader: its wait in ms;
                            // the printer: the column; a host file: its
                            // buffer's next char
    int mode;               // DCS2: its DM_ mode; the printer: its LP_
                            // mode; a host file: its buffer's number; a
                            // volume file: its slot
#ifdef C1_ANY_RAW
    int blk;                // raw: the position's block
    int wd;                 // raw: the position's word in that block
    int blocks;             // raw: the blocks of the drum's tracks or the tape
    int status;             // raw: the last transfer's status, FS_ codes
#endif
#ifdef __C1_DEV_FS
    int vol;                // a file: its volume, gVol's index
    int lenW;               // a file: its length in words
    int odd;                // a text file: its last word holds one char
    int bufBlk;             // a file: the block its buffer holds, or -1
#endif
} Desc;

#ifdef __C1_DEV_FS
// A mounted volume, one per handle, with the device, its unit (a drum
// volume's first track, a tape's drive) and blocks, and the files open on
// it; the handle is free when none is.
typedef struct Vol
{
    int drv;
    int unit;
    int blocks;
    int files;
} Vol;
#endif

// The run-time's halves (devio.am1, dcs.am1, console.am1).
int __c1_ttyput(int c);
int __c1_ttyget(void);
int __c1_ttyrdy(void);
int __c1_ttyopen(void);
int __c1_ptpput(int c);
int __c1_ptrget(int ms);
int __c1_dcsrst(void);
int __c1_dcsset(int chan, int port, int mode);
int __c1_dcsmod(int chan, int mode);
int __c1_dcsscb(int word);
int __c1_dcsstat(int chan);
int __c1_dcsrd(int chan);
int __c1_dcswr(int chan, int c);
int __c1_dcs0open(void);
int __c1_dcs0st(void);
void __c1_dcs0set(int state);
int __c1_drio(int write, int track, int addr, int count, int core);
int __c1_ovcount(void);
int __c1_ovtrack(int k);
int __c1_mtio(int write, int drive, int block, int count, int core);
int __c1_mtmount(int drive, int name);
int __c1_fscall(int fn, int *pbP);
int __c1_iot(int bits, int io);     // iot.c
#ifdef __C1_DEV_UFS
int __c1_iotac(int bits, int io, unsigned *acP);
#endif
#ifdef __C1_FREOPEN
int __c1_congetc(void);             // stdio.c's line editor
#endif

static Desc gDesc[FOPEN_MAX];
static int gEnding;         // __c1_closeall has begun

#ifdef C1_FAST
static void winBack(void);
#endif

// The open descriptor fd; NULL with errno EBADF when it is not one.
// The console's three are always open.
static Desc *
descOf(int fd)
{
Desc *dP;

    if( (fd < 0) || (fd >= FOPEN_MAX) )
    {
        errno = EBADF;
        return NULL;
    }
    dP = &gDesc[fd];
    if( fd < 3 )
    {
        dP->drv = DRV_CONSOLE;
    }
    if( !dP->drv )
    {
        errno = EBADF;
        return NULL;
    }
    return dP;
}

#ifdef C1_ANY_DCS
// DCS2.

// The channel's state; line 0's is the console's.
static int
dcsState(Desc *dP)
{
    if( dP->unit == 0 )
    {
        return __c1_dcs0st();
    }
    return dP->state;
}

// Set the channel's state.
static void
dcsSetState(Desc *dP, int state)
{
    if( dP->unit == 0 )
    {
        __c1_dcs0set(state);
    }
    else
    {
        dP->state = state;
    }
}

// The caller is lost, so drop it, listen again and mark the channel lost.
static void
dcsDrop(Desc *dP)
{
    __c1_dcsscb((SCB_BND | dP->unit));
    dcsSetState(dP, DS_LOST);
}

// Make the channel ready for an operation, waiting for a caller when wait
// is set and none has come.
// Returns 0 with a caller connected, 1 when none has come (wait not set),
// -1 when the caller is lost.
static int
dcsReady(Desc *dP, int wait)
{
int state;
int status;

    for( ;; )
    {
        state = dcsState(dP);
        if( state == DS_LOST )
        {
            return -1;
        }
        if( state == DS_CLOSED )
        {
            // only line 0, closed by the console's end
            __c1_dcs0open();
            continue;
        }
        status = __c1_dcsstat(dP->unit);
        if( state == DS_LISTEN )
        {
            if( status & DSF_CON )
            {
                dcsSetState(dP, DS_CONN);
                continue;
            }
            if( !wait )
            {
                return 1;
            }
        }
        else if( (status & (DSF_SER | DSF_CLS)) || !(status & DSF_CON) )
        {
            dcsDrop(dP);
            return -1;
        }
        else
        {
            return 0;
        }
    }
}

// One char from the channel, waiting for it when wait is set.
// Returns the char, G_EOF when the caller is lost, G_WAIT when nothing
// has come (wait not set).
static int
dcsGet(Desc *dP, int wait)
{
int ready;
int c;

    for( ;; )
    {
        // A char already waiting on a connected channel is taken before
        // dcsReady acts on the closed or error bit, so what the caller sent
        // just before hanging up is read; the channel is dropped only when
        // nothing is waiting.
        if( (dcsState(dP) != DS_CONN) || !(__c1_dcsstat(dP->unit) & DSF_RDY) )
        {
            ready = dcsReady(dP, wait);
            if( ready < 0 )
            {
                return G_EOF;
            }
            if( ready > 0 )
            {
                return G_WAIT;
            }
            if( !(__c1_dcsstat(dP->unit) & DSF_RDY) )
            {
                if( !wait )
                {
                    return G_WAIT;
                }
                continue;
            }
        }
        c = __c1_dcsrd(dP->unit);
        if( c >= 0 )
        {
            return c;
        }
        if( c != -1 )
        {
            dcsDrop(dP);
            return G_EOF;
        }
    }
}

// Send c on the channel, waiting for a caller and for room unless the
// descriptor is non-blocking.
// Returns 0, or -1 with errno EPIPE (the caller lost) or EAGAIN.
static int
dcsPut(Desc *dP, int c)
{
int wait;
int ready;
int sent;

    wait = !(dP->flags & O_NONBLOCK);
    for( ;; )
    {
        ready = dcsReady(dP, wait);
        if( ready < 0 )
        {
            errno = EPIPE;
            return -1;
        }
        if( ready > 0 )
        {
            errno = EAGAIN;
            return -1;
        }
        sent = __c1_dcswr(dP->unit, c);
        if( sent == 0 )
        {
            return 0;
        }
        if( sent < 0 )
        {
            dcsDrop(dP);
            errno = EPIPE;
            return -1;
        }
        if( !wait )
        {
            errno = EAGAIN;
            return -1;
        }
    }
}

// Read the mode options of "dcs:PORT"'s fopen ("telnet", "notelnet",
// "echo", "noecho", "fiodec", "ascii", separated by commas) over mode.
// Returns the mode, or -1 for an unknown option.
static int
dcsOptions(const char *optP, int mode)
{
char word[12];
int len;

    while( optP && *optP )
    {
        len = 0;
        while( *optP && (*optP != ',') )
        {
            if( len < 11 )
            {
                word[len] = *optP;
            }
            len++;
            optP++;
        }
        if( *optP == ',' )
        {
            optP++;
        }
        if( len > 11 )
        {
            return -1;
        }
        word[len] = '\0';
        if( strcmp(word, "telnet") == 0 )
        {
            mode = (mode | DM_TELNET);
        }
        else if( strcmp(word, "notelnet") == 0 )
        {
            mode = (mode & ~DM_TELNET);
        }
        else if( strcmp(word, "echo") == 0 )
        {
            mode = (mode | DM_ECHO);
        }
        else if( strcmp(word, "noecho") == 0 )
        {
            mode = (mode & ~DM_ECHO);
        }
        else if( strcmp(word, "fiodec") == 0 )
        {
            mode = (mode | DM_FIODEC);
        }
        else if( strcmp(word, "ascii") == 0 )
        {
            mode = (mode & ~DM_FIODEC);
        }
        else if( len > 0 )
        {
            return -1;
        }
    }
    return mode;
}

// Open "dcs" or "dcs:PORT", restP the text after "dcs", on dP.
// Returns 0, or -1 with errno set.
static int
dcsOpen(Desc *dP, const char *restP, const char *optP)
{
int port;
int mode;
int chan;
int i;

    port = CONSOLE_PORT;
    if( *restP == ':' )
    {
        restP++;
        if( (*restP < '0') || (*restP > '9') )
        {
            errno = EINVAL;
            return -1;
        }
        port = 0;
        while( (*restP >= '0') && (*restP <= '9') )
        {
            port = ((port * 10) + (*restP - '0'));
            if( port > 65535 )
            {
                errno = EINVAL;
                return -1;
            }
            restP++;
        }
        if( *restP || (port == 0) )
        {
            errno = EINVAL;
            return -1;
        }
    }
    mode = dcsOptions(optP, DM_TELNET);
    if( mode < 0 )
    {
        errno = EINVAL;
        return -1;
    }
    if( port == CONSOLE_PORT )
    {
        // the console's line 0, whose settings are the console's
        if( mode != DM_TELNET )
        {
            errno = EINVAL;
            return -1;
        }
        __c1_dcs0open();
        dP->unit = 0;
        return 0;
    }
#ifdef __C1_DEV_DCS
    // The lowest channel from 1 that no other descriptor holds; there are
    // more channels than descriptors, so one is free.
    for( chan = 1; chan < FOPEN_MAX; chan++ )
    {
        for( i = 3; i < FOPEN_MAX; i++ )
        {
            if( (gDesc[i].drv == DRV_DCS) && (gDesc[i].unit == chan) )
            {
                break;
            }
        }
        if( i >= FOPEN_MAX )
        {
            break;
        }
    }
    __c1_dcsrst();
    if( __c1_dcsset(chan, port, mode) != 0 )
    {
        errno = EIO;
        return -1;
    }
    dP->unit = chan;
    dP->arg = port;
    dP->mode = mode;
    dP->state = DS_LISTEN;
    return 0;
#else
    // Without #pragma device(dcs) only the console's line 0 opens.
    errno = ENODEV;
    return -1;
#endif
}

// Close the channel, a caller's output drained first, then the channel
// cleared, which hangs the caller up and stops the listening.
// Line 0 is the console's, closed at the program's end by dcs.am1's __dcsend.
static void
dcsClose(Desc *dP)
{
int status;

    if( dP->unit == 0 )
    {
        return;
    }
    // Wait while the send buffer is full and the caller is still there.
    while( dP->state == DS_CONN )
    {
        status = __c1_dcsstat(dP->unit);
        if( (status & (DSF_SER | DSF_CLS)) || !(status & DSF_CON) || !(status & DSF_FUL) )
        {
            break;
        }
    }
    __c1_dcsscb(dP->unit);
    dP->state = DS_CLOSED;
}

// Reopen the channel with a new mode or port, dropping any caller.
// Returns 0, or -1 with errno EIO.
static int
dcsReopen(Desc *dP, int mode, int port)
{
    __c1_dcsscb(dP->unit);
    if( __c1_dcsset(dP->unit, port, mode) != 0 )
    {
        dP->state = DS_LOST;
        errno = EIO;
        return -1;
    }
    dP->mode = mode;
    dP->arg = port;
    dP->state = DS_LISTEN;
    return 0;
}

// devctl on a DCS2 channel (<pdp1/devctl.h>).
static int
dcsCtl(Desc *dP, int request, int arg)
{
int mode;

    switch( request )
    {
    case DC_CONNECTED:
        return ( dcsReady(dP, 0) == 0 );
    case DC_HANGUP:
        if( dcsState(dP) == DS_CONN )
        {
            __c1_dcsscb((SCB_BND | dP->unit));
        }
        dcsSetState(dP, DS_LISTEN);
        return 0;
    case DC_WAIT:
        if( dcsState(dP) == DS_LOST )
        {
            dcsSetState(dP, DS_LISTEN);
        }
        if( !(dP->flags & O_NONBLOCK) && (dcsReady(dP, 1) < 0) )
        {
            errno = EPIPE;
            return -1;
        }
        return 0;
    }
    if( dP->unit == 0 )
    {
        errno = EINVAL;
        return -1;
    }
    mode = dP->mode;
    switch( request )
    {
    case DC_ECHO:
        mode = ( arg?(mode | DM_ECHO):(mode & ~DM_ECHO) );
        if( __c1_dcsmod(dP->unit, mode) != 0 )
        {
            errno = EIO;
            return -1;
        }
        dP->mode = mode;
        return 0;
    case DC_TELNET:
        return dcsReopen(dP, ( arg?(mode | DM_TELNET):(mode & ~DM_TELNET) ), dP->arg);
    case DC_FIODEC:
        return dcsReopen(dP, ( arg?(mode | DM_FIODEC):(mode & ~DM_FIODEC) ), dP->arg);
    case DC_PORT:
        if( (arg < 1) || (arg > 65535) || (arg == CONSOLE_PORT) )
        {
            break;
        }
        return dcsReopen(dP, mode, arg);
    }
    errno = EINVAL;
    return -1;
}
#endif

#ifdef C1_ANY_RAW
// The raw drum and microtape.

#ifdef __C1_DEV_MICROTAPE
static char gMtName[MT_NAME_MAX + 1];   // a name copied to a word's start
#endif

// A decimal number at *pP, no more than max, *pP moved past it.
// Returns the number, or -1 for none or one past max.
static int
decimal(const char **pP, int max)
{
const char *sP;
int n;

    sP = *pP;
    if( (*sP < '0') || (*sP > '9') )
    {
        return -1;
    }
    n = 0;
    while( (*sP >= '0') && (*sP <= '9') )
    {
        n = ((n * 10) + (*sP - '0'));
        if( n > max )
        {
            return -1;
        }
        sP++;
    }
    *pP = sP;
    return n;
}

#ifdef __C1_DEV_DRUM
// Nonzero when tracks first to last hold a track of one of the program's
// overlays, read from am1's table at run time.
static int
drumOverlay(int first, int last)
{
int track;
int k;

    for( k = 0; k < __c1_ovcount(); k++ )
    {
        track = __c1_ovtrack(k);
        if( (track >= first) && (track <= last) )
        {
            return 1;
        }
    }
    return 0;
}

// Open "drum" or "drum:F-L", restP the text after "drum", on dP, for
// tracks F to L, all of them for "drum" alone; *filePP is set to NAME for
// "drum:F-L:NAME" or "drum:F:NAME", a file, which needs the file system's
// driver.
// "drum:F:NAME" names a volume by its first track alone, its size the one
// its directory records, unknown until volGet mounts it.
// So dP->blocks is 0, and only track F is checked against the overlays
// here, the rest after the mount.
// A raw range needs its last track; "drum:F" is refused, having no
// directory to give its size.
// Returns 0, or -1 with errno set.
static int
drumOpen(Desc *dP, const char *restP, const char **filePP)
{
int first;
int last;
int own;

    first = 0;
    last = (DRUM_TRACKS - 1);
    own = 0;
    if( *restP == ':' )
    {
        restP++;
        first = decimal(&restP, 999);
        if( first < 0 )
        {
            errno = EINVAL;
            return -1;
        }
        if( *restP == '-' )
        {
            restP++;
            last = decimal(&restP, 999);
            if( last < 0 )
            {
                errno = EINVAL;
                return -1;
            }
        }
        else if( *restP == ':' )
        {
            // the volume's tracks, F alone until it is mounted
            own = 1;
            last = first;
        }
        else
        {
            errno = EINVAL;
            return -1;
        }
        if( *restP == ':' )
        {
#ifdef __C1_DEV_FS
            *filePP = (restP + 1);
#else
            errno = ENODEV;
            return -1;
#endif
        }
        else if( *restP )
        {
            errno = EINVAL;
            return -1;
        }
        if( (first > last) || (last >= DRUM_TRACKS) )
        {
            errno = ENXIO;
            return -1;
        }
    }
    // A range holding a track of one of the program's overlays is refused.
    if( drumOverlay(first, last) )
    {
        errno = EACCES;
        return -1;
    }
    dP->unit = first;
    dP->blocks = ( own?0:(((last - first) + 1) * TRACK_BLOCKS) );
    return 0;
}
#endif

#ifdef __C1_DEV_MICROTAPE
// Open "microtape:U", restP the text after "microtape", on dP, for drive
// U, 1 to 8; *filePP is set to NAME for "microtape:U:NAME", a file, which
// needs the file system's driver.
// Returns 0, or -1 with errno set.
static int
tapeOpen(Desc *dP, const char *restP, const char **filePP)
{
int drive;

    if( *restP != ':' )
    {
        errno = EINVAL;
        return -1;
    }
    restP++;
    drive = decimal(&restP, 999);
    if( drive < 0 )
    {
        errno = EINVAL;
        return -1;
    }
    if( *restP == ':' )
    {
#ifdef __C1_DEV_FS
        *filePP = (restP + 1);
#else
        errno = ENODEV;
        return -1;
#endif
    }
    else if( *restP )
    {
        errno = EINVAL;
        return -1;
    }
    if( (drive < 1) || (drive > TAPE_DRIVES) )
    {
        errno = ENXIO;
        return -1;
    }
    // The drive is not looked at until the first transfer.
    dP->unit = drive;
    dP->blocks = TAPE_BLOCKS;
    return 0;
}

// errno for a tape transfer's status.
static int
tapeErrno(int status)
{
    if( (status == FS_ENOUNIT) || (status == FS_ENOMEDIUM) )
    {
        return ENXIO;
    }
    if( status == FS_ELOCKED )
    {
        return EROFS;
    }
    return EIO;
}
#endif

// Move n chars between bufP and the raw device at the descriptor's
// position, reading when write is 0, and move the position past them.
// Returns the chars moved, fewer than n only at the device's end or after
// a failed drum transfer, 0 for a read at the end; -1 with errno set when
// none moved (ENOSPC for a write at the end).
static int
rawMove(Desc *dP, char *bufP, int n, int write)
{
int at;
int words;
int left;
#ifdef __C1_DEV_MICROTAPE
int status;
#endif
#ifdef __C1_DEV_DRUM
int done;
int addr;
int m;
#endif

    if( (n < 0) || (n & 1) || ((int)bufP & 1) )
    {
        errno = EINVAL;
        return -1;
    }
    at = ((int)bufP >> 1);
    words = (n >> 1);
    if( (dP->blocks - dP->blk) <= 0400 )
    {
        // the words left fit an int only near the end
        left = (((dP->blocks - dP->blk) * BLOCK_WORDS) - dP->wd);
        if( words > left )
        {
            words = left;
        }
    }
    if( words == 0 )
    {
        if( (n > 0) && write )
        {
            errno = ENOSPC;
            return -1;
        }
        return 0;
    }
#ifdef __C1_DEV_MICROTAPE
    if( dP->drv == DRV_MT )
    {
        if( dP->wd || (words & (BLOCK_WORDS - 1)) )
        {
            errno = EINVAL;
            return -1;
        }
        status = __c1_mtio(write, dP->unit, dP->blk, (words >> 8), at);
        dP->status = status;
        if( status )
        {
            errno = tapeErrno(status);
            return -1;
        }
        dP->blk += (words >> 8);
        return (words * 2);
    }
#endif
#ifdef __C1_DEV_DRUM
    // The drum, a transfer for each track the run touches and each bank
    // its buffer crosses, since a transfer wraps within both.
    done = 0;
    while( done < words )
    {
        addr = (((dP->blk % TRACK_BLOCKS) * BLOCK_WORDS) + dP->wd);
        m = (words - done);
        if( m > (TRACK_WORDS - addr) )
        {
            m = (TRACK_WORDS - addr);
        }
        if( m > (TRACK_WORDS - (at & (TRACK_WORDS - 1))) )
        {
            m = (TRACK_WORDS - (at & (TRACK_WORDS - 1)));
        }
        if( __c1_drio(write, (dP->unit + (dP->blk / TRACK_BLOCKS)), addr, m, at) != 0 )
        {
            dP->status = FS_EXFER;
            if( done == 0 )
            {
                errno = EIO;
                return -1;
            }
            break;
        }
        dP->status = 0;
        done += m;
        at += m;
        dP->wd += m;
        dP->blk += (dP->wd >> 8);
        dP->wd = (dP->wd & (BLOCK_WORDS - 1));
    }
    return (done * 2);
#else
    errno = EBADF;
    return -1;
#endif
}

// Seek the raw device to offset chars from whence (lseek's).
// Returns the new position in chars; -1 with errno EINVAL for an odd
// offset or a position outside the device, the position then unchanged.
static off_t
rawSeek(Desc *dP, off_t offset, int whence)
{
long pos;
long end;

    // Not offset & 1, since in ones' complement a negative even number's
    // low bit is set (-2 is all ones but the last).
    if( (offset % 2) != 0 )
    {
        errno = EINVAL;
        return -1;
    }
    // In words, a block being 0400 of them.
    end = ((long)dP->blocks << 8);
    switch( whence )
    {
    case SEEK_SET:
        pos = 0;
        break;
    case SEEK_CUR:
        pos = (((long)dP->blk << 8) + dP->wd);
        break;
    case SEEK_END:
        pos = end;
        break;
    default:
        errno = EINVAL;
        return -1;
    }
    pos += (offset / 2);
    if( (pos < 0) || (pos > end) )
    {
        errno = EINVAL;
        return -1;
    }
    dP->blk = (int)(pos >> 8);
    dP->wd = ((int)pos & (BLOCK_WORDS - 1));
    return (pos * 2);
}

#ifdef __C1_DEV_FS
static int fsFormat(Desc *dP, int force);
#endif

// devctl on a raw drum or tape (<pdp1/devctl.h>).
static int
rawCtl(Desc *dP, int request, int arg)
{
const char *nameP;
int i;

    switch( request )
    {
    case DC_FORMAT:
#ifdef __C1_DEV_FS
        return fsFormat(dP, arg);
#else
        // formatting is the file system's, #pragma device(fs)
        errno = ENODEV;
        return -1;
#endif
    case DC_SEEKBLOCK:
        if( (arg < 0) || (arg > dP->blocks) )
        {
            break;
        }
        dP->blk = arg;
        dP->wd = 0;
        return 0;
    case DC_FSSTATUS:
        return dP->status;
#ifdef __C1_DEV_MICROTAPE
    case DC_MOUNT:
        if( dP->drv != DRV_MT )
        {
            break;
        }
        if( arg == 0 )
        {
            __c1_mtmount(dP->unit, 0);
            return 0;
        }
        // mmt takes a packed name from a word's start, so it is copied
        // there.
        nameP = (const char *)arg;
        for( i = 0; nameP[i]; i++ )
        {
            if( i >= MT_NAME_MAX )
            {
                errno = EINVAL;
                return -1;
            }
            gMtName[i] = nameP[i];
        }
        if( i == 0 )
        {
            break;
        }
        gMtName[i] = '\0';
        i = __c1_mtmount(dP->unit, ((int)gMtName >> 1));
        if( i < 0 )
        {
            errno = ENXIO;
            return -1;
        }
        return i;
#endif
    }
    errno = EINVAL;
    return -1;
}
#endif

#ifdef C1_FAST
// Copy n chars from sP to dP a word at a time, a word load and store where
// a char is two calls.
static void
moveChars(char *dP, const char *sP, int n)
{
unsigned *wP;
unsigned *wEndP;
const unsigned *vP;
unsigned prev;
unsigned next;
char *endP;
int k;

    // The word path needs a char to copy; from an odd start with none, it
    // would copy the char before it.
    if( n <= 0 )
    {
        return;
    }
    // An odd first char of dP alone, then each whole word of dP, copied
    // when sP is in the same half, else made of one word's low half and the
    // next one's high half; then an odd last char alone.
    endP = (dP + n);
    if( ((unsigned)dP & 1u) != 0 )
    {
        *dP = *sP;
        dP++;
        sP++;
    }
    wP = (unsigned *)dP;
    wEndP = (unsigned *)endP;
    vP = (const unsigned *)sP;
    if( ((unsigned)sP & 1u) == 0 )
    {
        while( wP != wEndP )
        {
            *wP = *vP;
            wP++;
            vP++;
        }
    }
    else if( wP != wEndP )
    {
        // sP is a word's low half, so each word of dP takes it and the
        // next word's high half, which is as far as the chars to copy reach
        prev = *vP;
        while( wP != wEndP )
        {
            vP++;
            next = *vP;
            *wP = ((prev << 9) | (next >> 9));
            prev = next;
            wP++;
        }
    }
    k = (int)((char *)wP - dP);
    dP = (dP + k);
    sP = (sP + k);
    if( dP != endP )
    {
        *dP = *sP;
    }
}
#endif

#ifdef __C1_DEV_FS
// Files on a volume.
//
// A file is opened as "drum:F-L:NAME", "drum:F:NAME" (the volume whose
// first track is F, at the size its directory records) or
// "microtape:U:NAME".
// Its volume is mounted at the first open of a file on it, into a free
// handle of the pool, and the handle is free again when the volume's last
// file closes.
// Each file open has a slot of a pool of FS_SLOTS, the number #pragma
// device's fs(N, F) gives, taken at the open, so an open with all of them
// in use fails with EMFILE.
// A slot is a file descriptor of the library's, a block buffer and a
// scratch name, outside bank 0 wherever c1 puts them.
// The file moves chars between the program and the buffer, which holds one
// block of the file; a block is read from the volume when the position
// first reaches it, and written back when the position leaves it or the
// file is closed.
// A file's chars are two a word, as the library's text files are; in text
// mode '\n' is written as CR and CR read as '\n', and a zero in the last
// word's low half is not a char (it ends a text file of an odd length).
// A position is a block and a char within it, since a file may hold more
// chars than an int counts.
//
// A file a write opens new ("w", "a" or O_CREAT on a name not on the
// volume) gets the volume's largest gap, or "blocks=N" from fopen's
// options, and is trimmed to its length at close.
// "w" (O_TRUNC) on a file that exists writes a new one under a scratch
// name and renames it over the old at close, so a halt leaves the old file
// whole.
// A write past a file's allocation fails with EFBIG.

static Vol gVol[FS_VOLS];
static int gFsHand[FS_VOLS * FS_HANDLEW];
static int gFsFile[FS_SLOTS * FS_FILEW];
static int gFsBuf[FS_SLOTS * BLOCK_WORDS];
static int gFsReal[FS_SLOTS * NAME_WORDS];  // the name a scratch file replaces
static int gFsName[2 * NAME_WORDS];         // names for a call, from a word's start
static int gPb[8];                          // __c1_fscall's parameter block

// errno for a file system's status; writing is set for a write, where
// FS_ERANGE is a write past the allocation.
static int
fsErrno(int status, int writing)
{
    switch( status )
    {
    case FS_ENOUNIT:
    case FS_ENOMEDIUM:
    case FS_ENOFS:
        return ENXIO;
    case FS_ELOCKED:
        return EROFS;
    case FS_EFOREIGN:
    case FS_EEXISTS:
        return EEXIST;
    case FS_ENAME:
        return EINVAL;
    case FS_ENOTFOUND:
        return ENOENT;
    case FS_EDIRFULL:
    case FS_ENOSPACE:
        return ENOSPC;
    case FS_ERANGE:
        return ( writing?EFBIG:EINVAL );
    case FS_EREADONLY:
        return EACCES;
    case FS_EBADFD:
        return EBADF;
    }
    return EIO;
}

// Call the library with gPb as filled, keeping the status in dP when it
// is not NULL.
// Returns the status.
static int
fsCall(Desc *dP, int fn)
{
int status;

    status = __c1_fscall(fn, gPb);
    if( dP )
    {
        dP->status = status;
    }
    return status;
}

// A handle's word address.
static int
handleOf(int vol)
{
    return (int)&gFsHand[(vol * FS_HANDLEW)];
}

// The library's file descriptor of descriptor fd, a word address.
static int
fileOf(int fd)
{
    return (int)&gFsFile[(gDesc[fd].mode * FS_FILEW)];
}

// The block buffer of descriptor fd, as chars.
static char *
bufOf(int fd)
{
    return (char *)&gFsBuf[(gDesc[fd].mode * BLOCK_WORDS)];
}

// A slot no open volume file holds.
// Returns its number, or -1 when all FS_SLOTS are held.
static int
fsSlotFree(void)
{
Desc *dP;
int s;

    // walked by pointer, since an index costs a multiply for each field
    for( s = 0; s < FS_SLOTS; s++ )
    {
        for( dP = &gDesc[3]; dP < &gDesc[FOPEN_MAX]; dP++ )
        {
            if( (dP->drv == DRV_FILE) && (dP->mode == s) )
            {
                break;
            }
        }
        if( dP >= &gDesc[FOPEN_MAX] )
        {
            return s;
        }
    }
    return -1;
}

// Copy the name nameP to the words at wordsP, from the first word's
// start, as the library's names are.
// Returns the words' address, or -1 with errno EINVAL for a name empty or
// longer than 9 chars.
static int
fsName(int *wordsP, const char *nameP)
{
char *cP;
int i;

    cP = (char *)wordsP;
    for( i = 0; nameP[i]; i++ )
    {
        if( i >= FS_NAME_MAX )
        {
            errno = EINVAL;
            return -1;
        }
        cP[i] = nameP[i];
    }
    if( i == 0 )
    {
        errno = EINVAL;
        return -1;
    }
    cP[i] = '\0';
    return (int)wordsP;
}

// The scratch name of slot s, "#C1TMPs", in gFsName.
// Returns its word address.
static int
fsScratch(int s)
{
int name;

    name = fsName(&gFsName[0], "#C1TMP0");
    ((char *)gFsName)[6] = ('0' + s);
    return name;
}

// The volume of drv's unit and blocks, the one mounted when a file of it
// is open, else a free handle, mounted here; its count of open files is
// raised.
// A drum volume of blocks 0 ("drum:F:NAME") is the one at that first
// track whatever its size.
// One already mounted there is taken, else it is mounted at the size its
// directory records, read back from the handle, and only then are all its
// tracks known to check against the overlays.
// Returns the volume, or -1 with errno set (EMFILE for no free handle,
// EACCES for a volume holding an overlay's track).
static int
volGet(int drv, int unit, int blocks)
{
int status;
int free;
int v;

    free = -1;
    for( v = 0; v < FS_VOLS; v++ )
    {
        if( gVol[v].files > 0 )
        {
            if( (gVol[v].drv == drv) && (gVol[v].unit == unit)
                && ((gVol[v].blocks == blocks) || (blocks == 0)) )
            {
                gVol[v].files++;
                return v;
            }
        }
        else if( free < 0 )
        {
            free = v;
        }
    }
    if( free < 0 )
    {
        errno = EMFILE;
        return -1;
    }
    gPb[0] = handleOf(free);
    gPb[1] = unit;
    if( drv == DRV_DRUM )
    {
        gPb[2] = (blocks / TRACK_BLOCKS);
        status = fsCall(NULL, FC_DRMOUNT);
    }
    else
    {
        status = fsCall(NULL, FC_MTMOUNT);
    }
    if( status )
    {
        errno = fsErrno(status, 0);
        return -1;
    }
#ifdef __C1_DEV_DRUM
    if( blocks == 0 )
    {
        // The size the mount took from the directory; a volume over an
        // overlay's track is refused, its handle left free as after a
        // failed mount.
        blocks = gFsHand[((free * FS_HANDLEW) + FS_HBLKS)];
        if( drumOverlay(unit, ((unit + (blocks / TRACK_BLOCKS)) - 1)) )
        {
            errno = EACCES;
            return -1;
        }
    }
#endif
    gVol[free].drv = drv;
    gVol[free].unit = unit;
    gVol[free].blocks = blocks;
    gVol[free].files = 1;
    return free;
}

// Format the raw descriptor's drum tracks or tape as a volume, by force
// when force is set (DC_FORMAT); it is refused while a file of it is open
// (EBUSY), and with EMFILE when no handle is free for it.
// Returns 0, or -1 with errno set.
static int
fsFormat(Desc *dP, int force)
{
int status;
int free;
int v;

    free = -1;
    for( v = 0; v < FS_VOLS; v++ )
    {
        if( gVol[v].files > 0 )
        {
            if( (gVol[v].drv == dP->drv) && (dP->drv == DRV_MT) && (gVol[v].unit == dP->unit) )
            {
                errno = EBUSY;
                return -1;
            }
            if( (gVol[v].drv == dP->drv) && (dP->drv == DRV_DRUM)
                && (gVol[v].unit < (dP->unit + (dP->blocks / TRACK_BLOCKS)))
                && (dP->unit < (gVol[v].unit + (gVol[v].blocks / TRACK_BLOCKS))) )
            {
                errno = EBUSY;
                return -1;
            }
        }
        else if( free < 0 )
        {
            free = v;
        }
    }
    if( free < 0 )
    {
        errno = EMFILE;
        return -1;
    }
    gPb[0] = handleOf(free);
    gPb[1] = dP->unit;
    if( dP->drv == DRV_DRUM )
    {
        gPb[2] = (dP->blocks / TRACK_BLOCKS);
        gPb[3] = (force != 0);
        status = fsCall(dP, FC_DRFORMAT);
    }
    else
    {
        gPb[2] = (force != 0);
        status = fsCall(dP, FC_MTFORMAT);
    }
    if( status )
    {
        errno = fsErrno(status, 0);
        return -1;
    }
    return 0;
}

// Make a file of the name at the word address name on volume v, for
// descriptor fd, blocks long, or the largest gap when blocks is 0.
// Returns 0, or -1 with errno set.
static int
fsMake(Desc *dP, int fd, int v, int name, int blocks)
{
int status;

    if( blocks == 0 )
    {
        gPb[0] = handleOf(v);
        gPb[1] = 0;
        status = fsCall(dP, FC_FREE);
        if( status )
        {
            errno = fsErrno(status, 0);
            return -1;
        }
        blocks = gPb[3];
        if( blocks == 0 )
        {
            errno = ENOSPC;
            return -1;
        }
        if( blocks > FS_MAXBLKS )
        {
            blocks = FS_MAXBLKS;
        }
    }
    gPb[0] = handleOf(v);
    gPb[1] = name;
    gPb[2] = blocks;
    gPb[3] = 0;
    gPb[4] = fileOf(fd);
    status = fsCall(dP, FC_CREATE);
    if( status )
    {
        errno = fsErrno(status, 0);
        return -1;
    }
    return 0;
}

// Read the options of fopen's mode after its comma, "blocks=N", N 1 to
// 0777 (decimal), the blocks a new file gets.
// Returns N, 0 for none, or -1 with errno EINVAL.
static int
fileOptions(const char *optP)
{
const char *pP;
int n;

    if( !optP || !*optP )
    {
        return 0;
    }
    if( strncmp(optP, "blocks=", 7) != 0 )
    {
        errno = EINVAL;
        return -1;
    }
    pP = (optP + 7);
    n = decimal(&pP, FS_MAXBLKS);
    if( (n < 1) || *pP )
    {
        errno = EINVAL;
        return -1;
    }
    return n;
}

// Open the file nameP on dP's volume (dP->drv and dP->unit as the raw
// open set them) as descriptor fd, with the O_ flags and the options optP,
// in a free slot, which dP->mode holds.
// Returns 0, or -1 with errno set (EMFILE when every slot is held).
static int
fileOpen(Desc *dP, int fd, const char *nameP, int flags, const char *optP)
{
int blocks;
int status;
int name;
int info;
int v;
int *fP;

    blocks = fileOptions(optP);
    if( blocks < 0 )
    {
        return -1;
    }
    name = fsName(&gFsName[0], nameP);
    if( name < 0 )
    {
        return -1;
    }
    dP->mode = fsSlotFree();
    if( dP->mode < 0 )
    {
        errno = EMFILE;
        return -1;
    }
    v = volGet(dP->drv, dP->unit, dP->blocks);
    if( v < 0 )
    {
        return -1;
    }
    fP = (int *)fileOf(fd);
    gPb[0] = handleOf(v);
    gPb[1] = name;
    gPb[2] = (int)fP;
    status = fsCall(dP, FC_OPEN);
    if( status == 0 )
    {
        info = fP[FS_FINFO];
        if( ((flags & O_ACCMODE) != O_RDONLY) && (info < 0) )
        {
            // the read-only bit, bit 0, is the sign
            gPb[0] = (int)fP;
            fsCall(NULL, FC_CLOSE);
            gVol[v].files--;
            errno = EACCES;
            return -1;
        }
        if( (flags & O_TRUNC) && ((flags & O_ACCMODE) != O_RDONLY) )
        {
            // A new file under a scratch name, renamed over this one at
            // close; a scratch file a halt left is deleted first.
            gPb[0] = (int)fP;
            fsCall(NULL, FC_CLOSE);
            fsName(&gFsReal[(dP->mode * NAME_WORDS)], nameP);
            name = fsScratch(dP->mode);
            gPb[0] = handleOf(v);
            gPb[1] = name;
            gPb[2] = (int)fP;
            if( fsCall(dP, FC_OPEN) == 0 )
            {
                gPb[0] = (int)fP;
                fsCall(dP, FC_DELETE);
            }
            if( fsMake(dP, fd, v, name, blocks) < 0 )
            {
                gVol[v].files--;
                return -1;
            }
            dP->flags = (dP->flags | DF_NEW | DF_SCRATCH);
        }
    }
    else if( (status == FS_ENOTFOUND) && (flags & O_CREAT) )
    {
        if( fsMake(dP, fd, v, name, blocks) < 0 )
        {
            gVol[v].files--;
            return -1;
        }
        dP->flags = (dP->flags | DF_NEW);
    }
    else
    {
        gVol[v].files--;
        errno = fsErrno(status, 0);
        return -1;
    }
    dP->vol = v;
    dP->blocks = fP[FS_FALLOC];
    dP->lenW = fP[FS_FLEN];
    dP->odd = 0;
    dP->bufBlk = -1;
    if( !(dP->flags & O_TEXT) || (dP->lenW == 0) )
    {
        dP->flags = (dP->flags | DF_ODDKNOWN);
    }
    return 0;
}

// Write the buffer's block back to the volume if it holds unwritten chars,
// its words within the file's length.
// Returns 0, or -1 with errno set.
static int
bufFlush(Desc *dP, int fd)
{
int status;
int words;

    if( !(dP->flags & DF_DIRTY) )
    {
        return 0;
    }
    words = (dP->lenW - (dP->bufBlk * BLOCK_WORDS));
    if( words > BLOCK_WORDS )
    {
        words = BLOCK_WORDS;
    }
    gPb[0] = fileOf(fd);
    gPb[1] = (dP->bufBlk * BLOCK_WORDS);
    status = fsCall(dP, FC_SEEK);
    if( status == 0 )
    {
        gPb[0] = fileOf(fd);
        gPb[1] = (int)&gFsBuf[(dP->mode * BLOCK_WORDS)];
        gPb[2] = words;
        status = fsCall(dP, FC_WRITE);
    }
    if( status )
    {
        errno = fsErrno(status, 1);
        return -1;
    }
    dP->flags = (dP->flags & ~(unsigned)DF_DIRTY);
    return 0;
}

// Make the buffer hold the file's block blk, the one it held written back
// first, then blk's words within the length read, the rest zeros.
// Returns 0, or -1 with errno set.
static int
bufLoad(Desc *dP, int fd, int blk)
{
int status;
int words;
int *wP;
int i;

    if( dP->bufBlk == blk )
    {
        return 0;
    }
    if( bufFlush(dP, fd) < 0 )
    {
        return -1;
    }
    wP = &gFsBuf[(dP->mode * BLOCK_WORDS)];
    words = (dP->lenW - (blk * BLOCK_WORDS));
    if( words > BLOCK_WORDS )
    {
        words = BLOCK_WORDS;
    }
    if( words < 0 )
    {
        words = 0;
    }
    if( words > 0 )
    {
        gPb[0] = fileOf(fd);
        gPb[1] = (blk * BLOCK_WORDS);
        status = fsCall(dP, FC_SEEK);
        if( status == 0 )
        {
            gPb[0] = fileOf(fd);
            gPb[1] = (int)wP;
            gPb[2] = words;
            status = fsCall(dP, FC_READ);
        }
        if( status )
        {
            dP->bufBlk = -1;
            errno = fsErrno(status, 0);
            return -1;
        }
    }
    for( i = words; i < BLOCK_WORDS; i++ )
    {
        wP[i] = 0;
    }
    dP->bufBlk = blk;
    return 0;
}

// The file's end as a block and a char in it; in text mode the last word
// is read, if it is not known already, to learn whether it holds one char.
// Returns 0, or -1 with errno set.
static int
fileEnd(Desc *dP, int fd, int *blkP, int *chP)
{
int last;

    if( !(dP->flags & DF_ODDKNOWN) )
    {
        last = (dP->lenW - 1);
        if( bufLoad(dP, fd, (last >> 8)) < 0 )
        {
            return -1;
        }
        dP->odd = ( bufOf(fd)[(((last & (BLOCK_WORDS - 1)) * 2) + 1)] == 0 );
        dP->flags = (dP->flags | DF_ODDKNOWN);
    }
    *blkP = (dP->lenW >> 8);
    *chP = (((dP->lenW & (BLOCK_WORDS - 1)) * 2) - dP->odd);
    if( *chP < 0 )
    {
        *blkP = (*blkP - 1);
        *chP = (*chP + BLOCK_CHARS);
    }
    return 0;
}

// Read up to n chars of the file into bufP, a block at a time, the chars
// the block holds from the position, to the file's end, moved together,
// in text mode a char at a time with '\r' read as '\n'.
// Returns the count, 0 at the end, or -1 with errno set.
static int
fileRead(Desc *dP, int fd, char *bufP, int n)
{
char *blockP;
char *cP;
int count;
int words;
int ended;
int k;
int c;
int i;

    blockP = bufOf(fd);
    count = 0;
    ended = 0;
    while( (count < n) && !ended )
    {
        // the file's words from this block's start, more than a block's
        // when it goes on past it
        words = (dP->lenW - (dP->blk * BLOCK_WORDS));
        if( (dP->wd >> 1) >= words )
        {
            break;
        }
        if( bufLoad(dP, fd, dP->blk) < 0 )
        {
            if( count == 0 )
            {
                dP->flags = (dP->flags | DF_ERR);
                return -1;
            }
            break;
        }
        k = (BLOCK_CHARS - dP->wd);
        if( words < BLOCK_WORDS )
        {
            k = ((words * 2) - dP->wd);
        }
        if( k > (n - count) )
        {
            k = (n - count);
        }
        cP = (blockP + dP->wd);
        if( dP->flags & O_TEXT )
        {
            // The zero half that ends a text file of an odd length, the
            // last word's low half, ends the read when the piece reaches
            // it.
            // words * 2 is tested only within a block, since past one it
            // would pass an int.
            if( (words <= BLOCK_WORDS) && ((dP->wd + k) == (words * 2)) && (cP[(k - 1)] == 0) )
            {
                k--;
                dP->odd = 1;
                dP->flags = (dP->flags | DF_ODDKNOWN);
                ended = 1;
            }
            for( i = 0; i < k; i++ )
            {
                c = cP[i];
                if( c == '\r' )
                {
                    c = '\n';
                }
                bufP[(count + i)] = c;
            }
        }
        else
        {
            moveChars(&bufP[count], cP, k);
        }
        count += k;
        dP->wd += k;
        if( dP->wd >= BLOCK_CHARS )
        {
            dP->wd = 0;
            dP->blk++;
        }
    }
    if( count == 0 )
    {
        dP->flags = (dP->flags | DF_EOF);
    }
    return count;
}

// Mark the buffer written and set the file's length for a run of chars in
// the block dP->blk ending at the char last, as it would be were the chars
// written one at a time; the run is fileWrite's piece or the write window's.
static void
fileGrow(Desc *dP, int last)
{
int word;

    dP->flags = (dP->flags | DF_DIRTY);
    word = ((dP->blk * BLOCK_WORDS) + (last >> 1));
    if( word >= dP->lenW )
    {
        // the file grows; in text mode a char in a word's high half
        // leaves its low half the zero that ends the file
        dP->lenW = (word + 1);
        dP->odd = ( (dP->flags & O_TEXT) && !(last & 1) );
        dP->flags = (dP->flags | DF_ODDKNOWN);
    }
    else if( (word == (dP->lenW - 1)) && (last & 1) )
    {
        dP->odd = 0;
        dP->flags = (dP->flags | DF_ODDKNOWN);
    }
}

// Write n chars from bufP to the file, at its end under O_APPEND, a block
// at a time, the chars that fit the block from the position moved
// together, in text mode a char at a time with '\n' written as '\r'.
// Returns the count written, or -1 with errno set when none was (EFBIG
// past the file's allocation).
static int
fileWrite(Desc *dP, int fd, const char *bufP, int n)
{
char *blockP;
char *cP;
int count;
int k;
int c;
int i;
int blk;
int ch;

    if( dP->flags & O_APPEND )
    {
        if( fileEnd(dP, fd, &blk, &ch) < 0 )
        {
            dP->flags = (dP->flags | DF_ERR);
            return -1;
        }
        dP->blk = blk;
        dP->wd = ch;
    }
    blockP = bufOf(fd);
    count = 0;
    while( count < n )
    {
        if( dP->blk >= dP->blocks )
        {
            errno = EFBIG;
            break;
        }
        if( bufLoad(dP, fd, dP->blk) < 0 )
        {
            break;
        }
        k = (BLOCK_CHARS - dP->wd);
        if( k > (n - count) )
        {
            k = (n - count);
        }
        cP = (blockP + dP->wd);
        if( dP->flags & O_TEXT )
        {
            for( i = 0; i < k; i++ )
            {
                c = bufP[(count + i)];
                if( c == '\n' )
                {
                    c = '\r';
                }
                cP[i] = c;
            }
        }
        else
        {
            moveChars(cP, &bufP[count], k);
        }
        fileGrow(dP, ((dP->wd + k) - 1));
        count += k;
        dP->wd += k;
        if( dP->wd >= BLOCK_CHARS )
        {
            dP->wd = 0;
            dP->blk++;
        }
    }
    if( count == 0 )
    {
        dP->flags = (dP->flags | DF_ERR);
        return -1;
    }
    return count;
}

// Seek the file to offset chars from whence (lseek's), within its length.
// Returns the new position in chars; -1 with errno EINVAL for a position
// outside the file, the position then unchanged.
static off_t
fileSeek(Desc *dP, int fd, off_t offset, int whence)
{
int endBlk;
int endCh;
long pos;
long end;

    if( fileEnd(dP, fd, &endBlk, &endCh) < 0 )
    {
        return -1;
    }
    // In chars, a block being 01000 of them.
    end = (((long)endBlk << 9) + endCh);
    switch( whence )
    {
    case SEEK_SET:
        pos = 0;
        break;
    case SEEK_CUR:
        pos = (((long)dP->blk << 9) + dP->wd);
        break;
    case SEEK_END:
        pos = end;
        break;
    default:
        errno = EINVAL;
        return -1;
    }
    pos += offset;
    if( (pos < 0) || (pos > end) )
    {
        errno = EINVAL;
        return -1;
    }
    dP->blk = (int)(pos >> 9);
    dP->wd = ((int)pos & (BLOCK_CHARS - 1));
    return pos;
}

// devctl on a file (<pdp1/devctl.h>).
static int
fileCtl(Desc *dP, int fd, int request, int arg)
{
int endBlk;
int endCh;

    switch( request )
    {
    case DC_SEEKBLOCK:
        if( fileEnd(dP, fd, &endBlk, &endCh) < 0 )
        {
            return -1;
        }
        if( (arg < 0) || (arg > endBlk) )
        {
            break;
        }
        dP->blk = arg;
        dP->wd = 0;
        return 0;
    case DC_FSSTATUS:
        return dP->status;
    }
    errno = EINVAL;
    return -1;
}

// Close the file, its buffer written back, a file made by this open
// trimmed to its length, and a scratch file renamed over the file it
// replaces; the descriptor is closed even when one of these fails.
// Returns 0, or -1 with errno set by the first that failed.
static int
fileClose(Desc *dP, int fd)
{
int failed;
int status;

#ifdef __C1_TMPFILE
    // tmpfile's file goes with its descriptor, its chars unwritten
    if( dP->flags & DF_TEMP )
    {
        gPb[0] = fileOf(fd);
        status = fsCall(dP, FC_DELETE);
        gVol[dP->vol].files--;
        if( status )
        {
            errno = fsErrno(status, 1);
            return -1;
        }
        return 0;
    }
#endif
    failed = 0;
    if( bufFlush(dP, fd) < 0 )
    {
        failed = errno;
    }
    if( dP->flags & DF_NEW )
    {
        gPb[0] = fileOf(fd);
        status = fsCall(dP, FC_TRIM);
        if( status && !failed )
        {
            failed = fsErrno(status, 0);
        }
    }
    // The library's close writes the length to the volume.
    gPb[0] = fileOf(fd);
    status = fsCall(dP, FC_CLOSE);
    if( status && !failed )
    {
        failed = fsErrno(status, 0);
    }
    if( (dP->flags & DF_SCRATCH) && !failed )
    {
        gPb[0] = handleOf(dP->vol);
        gPb[1] = fsScratch(dP->mode);
        gPb[2] = (int)&gFsReal[(dP->mode * NAME_WORDS)];
        gPb[3] = 1;
        status = fsCall(dP, FC_RENAME);
        if( status )
        {
            failed = fsErrno(status, 0);
        }
    }
    // The volume's handle is free once its last file is closed.
    gVol[dP->vol].files--;
    if( failed )
    {
        errno = failed;
        return -1;
    }
    return 0;
}
#endif

#ifdef __C1_DEV_LPT
// The line printer.
//
// One name serves both printers, the type the program's pragma gives.
// The Type 62 and the Type 64 share no IOT for loading or printing a line,
// and no program can tell which the emulator has, since every IOT 45
// leaves IO 0 on both, whatever their documents say of IO; so lpf's
// failure cannot be seen either.
// On a 64 an open first clears the buffer.
// Each char is loaded as it is written; '\n' prints the line and spaces
// one, '\f' prints it with a form feed, '\r' returns to the line's start
// so the next chars overstrike (the printer keeps the rest of its buffer),
// '\t' spaces to the next multiple of 8, and a char past column 120 prints
// the line first, so nothing is lost.
// With "fiodec" each char written is a FIODEC code, loaded three a word.
// 077 prints the line, 013 is dropped, and a word not filled when a line
// prints is padded with the case shift in force, which prints nothing and
// changes nothing.
// The printer's file and modes are kept across programs, so open sets the
// mode it needs, and close prints any part line, closes the host file, and
// puts back FIODEC mode, the printer's default, and, when the open named a
// file, the default file.

static char gLptName[LPT_NAME_MAX + 1];     // a name copied to a word's start

// Load the word of chars (two ASCII, three FIODEC) into the printer's
// buffer.
static void
lptLoad(Desc *dP, int word)
{
#if LPT_TYPE == 64
    __c1_iot(LPT_LPB, word);
#else
    __c1_iot(LPT_FLB, word);
#endif
    dP->mode = (dP->mode | LP_PART);
}

// Add a FIODEC code to the word being made, loading it once it holds
// three.
// The word is made in a __word, whose << is logical, since a first code of
// 040 or more reaches the sign bit.
static void
lptCode(Desc *dP, int code)
{
__word w;

    if( dP->state < 2 )
    {
        dP->unit = ((dP->unit << 6) | code);
        dP->state++;
        return;
    }
    w = dP->unit;
    w = ((w << 6) | code);
    dP->unit = 0;
    dP->state = 0;
    lptLoad(dP, w);
}

// Print the line the buffer holds and space by the format, 0 to 7, as the
// printer's spacing tape defines them.
// A FIODEC word part made is padded with the shift in force first.
static void
lptPrint(Desc *dP, int format)
{
    while( dP->state )
    {
        lptCode(dP, ((dP->mode & LP_UPPER)?FIO_UPPER:FIO_LOWER));
    }
#if LPT_TYPE == 64
    __c1_iot((LPT_PAS | LPT_WAIT | (format << 6)), 0);
#else
    // prl back to the line's start, then slp writes it, as Am1Includes'
    // printAscii does
    __c1_iot(LPT_PRL, 0);
    __c1_iot((LPT_SLP | LPT_WAIT | (format << 6)), 0);
#endif
    dP->arg = 0;
    dP->mode = (dP->mode & ~LP_PART);
}

// Back to the line's start, the buffer kept, so the next chars overstrike.
static void
lptReturn(Desc *dP)
{
    while( dP->state )
    {
        lptCode(dP, ((dP->mode & LP_UPPER)?FIO_UPPER:FIO_LOWER));
    }
#if LPT_TYPE == 64
    __c1_iot((LPT_PAS | LPT_WAIT), 0);
#else
    __c1_iot(LPT_PRL, 0);
#endif
    dP->arg = 0;
}

// One printing char or code in the next column, the line printed first
// when it is full.
static void
lptColumn(Desc *dP, int c)
{
    if( dP->arg >= LPT_WIDTH )
    {
        lptPrint(dP, LPT_LINE);
    }
    if( dP->mode & LP_FIODEC )
    {
        lptCode(dP, c);
    }
    else
    {
        lptLoad(dP, c);
    }
    dP->arg++;
}

// Write c to the printer.
// Returns 0.
static int
lptPut(Desc *dP, int c)
{
    if( dP->mode & LP_FIODEC )
    {
        c = (c & 077);
        if( c == FIO_CR )
        {
            lptPrint(dP, LPT_LINE);
        }
        else if( c == FIO_STOP )
        {
            // a block's end, with nothing to print
        }
        else if( (c == FIO_LOWER) || (c == FIO_UPPER) )
        {
            dP->mode = ( (c == FIO_UPPER)?(dP->mode | LP_UPPER):(dP->mode & ~LP_UPPER) );
            lptCode(dP, c);
        }
        else
        {
            lptColumn(dP, c);
        }
        return 0;
    }
    switch( c )
    {
    case '\n':
        lptPrint(dP, LPT_LINE);
        break;
    case '\f':
        lptPrint(dP, LPT_FF);
        break;
    case '\r':
        lptReturn(dP);
        break;
    case '\t':
        do
        {
            lptColumn(dP, ' ');
        } while( (dP->arg % LPT_TAB) != 0 );
        break;
    case '\0':
        // the printer drops a NUL, so nothing reaches the line
        break;
    default:
        lptColumn(dP, c);
        break;
    }
    return 0;
}

// Read the printer's fopen options ("fiodec", "ascii", separated by
// commas) into dP's mode.
// Returns 0, or -1 for an unknown option.
static int
lptOptions(Desc *dP, const char *optP)
{
char word[8];
int len;

    while( optP && *optP )
    {
        len = 0;
        while( *optP && (*optP != ',') )
        {
            if( len < 7 )
            {
                word[len] = *optP;
            }
            len++;
            optP++;
        }
        if( *optP == ',' )
        {
            optP++;
        }
        if( len > 7 )
        {
            return -1;
        }
        word[len] = '\0';
        if( strcmp(word, "fiodec") == 0 )
        {
            dP->mode = (dP->mode | LP_FIODEC);
        }
        else if( strcmp(word, "ascii") == 0 )
        {
            dP->mode = (dP->mode & ~LP_FIODEC);
        }
        else if( len > 0 )
        {
            return -1;
        }
    }
    return 0;
}

// Open "lpt" or "lpt:PATH", restP the text after "lpt", on dP, for writing
// only, one descriptor at a time, PATH the printer's host file (relative
// to the emulator's working directory unless it starts with /).
// Returns 0, or -1 with errno set (EIO when lpf cannot open PATH).
static int
lptOpen(Desc *dP, int flags, const char *restP, const char *optP)
{
int fd;
int i;

    if( (flags & O_ACCMODE) != O_WRONLY )
    {
        errno = EACCES;
        return -1;
    }
    for( fd = 3; fd < FOPEN_MAX; fd++ )
    {
        if( gDesc[fd].drv == DRV_LPT )
        {
            errno = EBUSY;
            return -1;
        }
    }
    if( lptOptions(dP, optP) < 0 )
    {
        errno = EINVAL;
        return -1;
    }
    if( *restP == ':' )
    {
        // lpf takes a packed name from a word's start, so it is copied
        // there.
        restP++;
        for( i = 0; restP[i]; i++ )
        {
            if( i >= LPT_NAME_MAX )
            {
                errno = EINVAL;
                return -1;
            }
            gLptName[i] = restP[i];
        }
        if( i == 0 )
        {
            errno = EINVAL;
            return -1;
        }
        gLptName[i] = '\0';
        dP->mode = (dP->mode | LP_NAMED);
    }
#if LPT_TYPE == 64
    // nothing another program left in the buffer is printed with ours
    __c1_iot((LPT_LPC | LPT_WAIT), 0);
#endif
    __c1_iot(LPT_LPM, ( ((dP->mode & LP_FIODEC)?0:LM_ASCII) | LM_CLOSE ));
    if( dP->mode & LP_NAMED )
    {
        // lpf opens the file at once and gives -1 when it cannot; the
        // printer then keeps the file it had, so only the mode set above
        // is put back, FIODEC, as a close leaves it.
        if( __c1_iot(LPT_LPF, ((int)gLptName >> 1)) < 0 )
        {
            __c1_iot(LPT_LPM, LM_CLOSE);
            errno = EIO;
            return -1;
        }
    }
    return 0;
}

// Close the printer, the part line printed, the host file closed, and
// FIODEC mode and, if the open named one, the default file put back.
static void
lptClose(Desc *dP)
{
    if( (dP->mode & LP_PART) || dP->state )
    {
        lptPrint(dP, LPT_LINE);
    }
    __c1_iot(LPT_LPM, LM_CLOSE);
    if( dP->mode & LP_NAMED )
    {
        __c1_iot(LPT_LPF, 0);
    }
}

// The printer's devctl requests.
// Returns as each asks, or -1 with errno set.
static int
lptCtl(Desc *dP, int request, int arg)
{
    switch( request )
    {
    case DC_LPTTYPE:
        return LPT_TYPE;
    case DC_LPTSPACE:
        if( (arg >= 0) && (arg <= 7) )
        {
            lptPrint(dP, arg);
            return 0;
        }
        break;
    }
    errno = EINVAL;
    return -1;
}
#endif

#ifdef __C1_DEV_UFS
// The host's files.
//
// A file of the Linux host goes through IOT 40 (IOTs/UFS/IOT_40.c), named
// "ufs:PATH", or by any name that is no device's, PATH as the host takes
// it, relative to the emulator's working directory, "~" its home.
// The IOT moves chars two a word, the even one in the high half, as a byte
// address has them, so a buffer at an even byte address is handed over as
// it is, a piece of at most UFS_XFER chars an IOT.
// An odd first char, and an odd last char of a read, go through a word of
// scratch, so the zero the IOT gives a read's last low half never lands on
// the caller's next char.
// Opened without O_BINARY, each char crosses as 8 bits, the 9th lost on a
// write and 0 on a read; text mode changes nothing, the host's line ending
// being '\n' too.
// With O_BINARY, fopen's "b", the open asks for the IOT's binary mode, the
// file being PDP-1 words, 4 host bytes each, every char's 9 bits kept,
// while counts and offsets stay in chars, so nothing below changes; a host
// word that is not a PDP-1 word fails the read with EIO.
// Under O_APPEND, given at the open or by fcntl, each write first seeks the
// end, as a volume's file's does, so the host is never asked to append.
// The IOT closes every host file when the emulator stops.
//
// Reads are buffered.
// Each host file has a buffer of BUFSIZ chars, one of a pool of
// __C1_UFS_FILES, the number #pragma device's ufs(N) gives, taken at the
// open, so an open with all of them in use fails with EMFILE.
// A read takes what the buffer holds, then fills it by one IOT read from
// its even start, or moves a piece of a buffer's length or more straight
// to the caller.
// The program's position is the host's less the chars read ahead and not
// taken; a seek counts them and drops them, as a write does first, seeking
// the host back over them.
// read and write share the buffer with the streams.
//
// Writes are not buffered without #pragma device(ufs(buffered)); each is
// an IOT, which completes at once.
// With it (__C1_UFS_WBUF) the same buffer gathers a descriptor's writes,
// its read-ahead dropped first, and goes to the host by one IOT when a
// write does not fit, at fflush, a seek, a read of the descriptor, and its
// close, which every end of the program makes (__c1_closeall); a write of
// a buffer's length or more goes straight to the host after it.
// Until then the chars are in core only, so a halt and a start, or the
// emulator's end, loses them.
// ftell counts them.

// IOT 40's subcommands, the codes after an error's sign bit, and the open
// modes, copied from Am1Includes' FILESYSTEM/ufsdefs.ah, since the library
// is compiled with c1's headers only.
#define UFS_OPEN 0040
#define UFS_CLOSE 0140
#define UFS_DELETE 0240
#define UFS_READ 0340
#define UFS_WRITE 0440
#define UFS_SEEK 0540
#define UFS_ENAME 01
#define UFS_EMODE 03
#define UFS_EEXIST 04
#define UFS_EACCESS 05
#define UFS_ENOFILE 06
#define UFS_ETOOMANY 010
#define UFS_ESEEK 013
#define UFS_EWORD 014       // a binary file's host word is not a PDP-1 word
#define UFS_MODE_CREAT 010
#define UFS_MODE_TRUNC 020
#define UFS_MODE_BINARY 040
#define UFS_XFER 16384      // the most chars a read or write moves
#define UFS_PERM 0666       // a file an open makes, the host's umask applied
#define UFS_FILES __C1_UFS_FILES    // the host files open at once
#define UFS_BUFC BUFSIZ             // a host file's buffer, in chars
#define UFS_BUFW (BUFSIZ / 2)       // and in words

// The buffers and gUfsWord hold words of chars, so they are unsigned.
// An int viewed as chars, or a char's 9 bits in an int's high half, might
// be -0, and would cost every signed word read through a pointer an
// add [0].
static unsigned gUfsBuf[UFS_FILES * UFS_BUFW];  // the host files' buffers
static unsigned gUfsBlk[4]; // the IOT's open, access or seek block
static unsigned gUfsWord;   // one char moved alone, in its high half
static char gUfsName[FILENAME_MAX + 1]; // a name copied to a word's start
static int gUfsPerm = UFS_PERM;         // open's third argument, for the
                                        // open under way

static const char *devName(const char *nameP, const char *devP);

// The host's path for nameP, the text after "ufs:", or nameP itself when
// it is no device's name, alone or before a ':'.
// Returns the path, or NULL when nameP names a device.
static const char *
ufsPath(const char *nameP)
{
static const char *const devs[] =
{
    "tty", "ptr", "ptp", "dcs", "drum", "microtape", "lpt", NULL
};
const char *restP;
int i;

    restP = devName(nameP, "ufs");
    if( restP )
    {
        return ( *restP?(restP + 1):restP );
    }
    for( i = 0; devs[i]; i++ )
    {
        if( devName(nameP, devs[i]) )
        {
            return NULL;
        }
    }
    return nameP;
}

// errno for IOT 40's error result r; named is set for an open or a
// delete, which name a file, where a descriptor's call names none.
static int
ufsErrno(int r, int named)
{
    switch( r & 077 )
    {
    case UFS_ENAME:
    case UFS_EMODE:
    case UFS_ESEEK:
        return EINVAL;
    case UFS_ENOFILE:
        return ( named?ENOENT:EBADF );
    case UFS_EACCESS:
        return ( named?EACCES:EIO );
    case UFS_EEXIST:
        return EEXIST;
    case UFS_ETOOMANY:
        return EMFILE;
    case UFS_EWORD:
        return EIO;
    }
    return EIO;
}

// Fill the open or delete block for the path pathP, its name copied to a
// word's start, as the IOT reads it.
// Returns 0, or -1 with errno EINVAL for an empty name or one longer than
// FILENAME_MAX.
static int
ufsBlock(const char *pathP, int mode, int perm)
{
int i;

    for( i = 0; pathP[i]; i++ )
    {
        if( i >= FILENAME_MAX )
        {
            errno = EINVAL;
            return -1;
        }
        gUfsName[i] = pathP[i];
    }
    if( i == 0 )
    {
        errno = EINVAL;
        return -1;
    }
    gUfsName[i] = '\0';
    gUfsBlk[0] = mode;
    gUfsBlk[1] = perm;
    gUfsBlk[2] = ((int)gUfsName >> 1);
    return 0;
}

// dP's buffer, as chars.
static char *
ufsBufOf(Desc *dP)
{
    return (char *)&gUfsBuf[(dP->mode * UFS_BUFW)];
}

// A buffer no open host file holds.
// Returns its number, or -1 when all UFS_FILES are held.
static int
ufsBufFree(void)
{
int b;
int fd;

    for( b = 0; b < UFS_FILES; b++ )
    {
        for( fd = 3; fd < FOPEN_MAX; fd++ )
        {
            if( (gDesc[fd].drv == DRV_UFS) && (gDesc[fd].mode == b) )
            {
                break;
            }
        }
        if( fd >= FOPEN_MAX )
        {
            return b;
        }
    }
    return -1;
}

// Open the host's file pathP on dP with the O_ flags, and give it a free
// buffer, empty.
// Returns 0, or -1 with errno set (EMFILE when every buffer is held).
static int
ufsOpen(Desc *dP, const char *pathP, int flags)
{
int mode;
int r;
int b;

    b = ufsBufFree();
    if( b < 0 )
    {
        errno = EMFILE;
        return -1;
    }
    // The access mode's values are the IOT's; O_CREAT, O_TRUNC and
    // O_BINARY are mapped, and O_APPEND, O_NONBLOCK and O_TEXT stay the
    // driver's.
    mode = (flags & O_ACCMODE);
    if( flags & O_CREAT )
    {
        mode = (mode | UFS_MODE_CREAT);
    }
    if( flags & O_TRUNC )
    {
        mode = (mode | UFS_MODE_TRUNC);
    }
    if( flags & O_BINARY )
    {
        mode = (mode | UFS_MODE_BINARY);
    }
    if( ufsBlock(pathP, mode, gUfsPerm) < 0 )
    {
        return -1;
    }
    // The IOT's status, a unit or an error, is never meaningfully -0.
    // The + 0 makes it +0 once here, so no test of it or of the unit stored
    // needs an add [0].
    r = (__c1_iot(UFS_OPEN, (int)gUfsBlk) + 0);
    if( r < 0 )
    {
        errno = ufsErrno(r, 1);
        return -1;
    }
    dP->unit = r;
    dP->mode = b;
    dP->state = 0;
    dP->arg = 0;
    return 0;
}

// Delete the host's file pathP.
// Returns 0, or -1 with errno set (ENOENT or EACCES).
static int
ufsDelete(const char *pathP)
{
int r;

    if( ufsBlock(pathP, 0, 0) < 0 )
    {
        return -1;
    }
    r = (__c1_iot(UFS_DELETE, (int)gUfsBlk) + 0);   // made +0, as ufsOpen's
    if( r < 0 )
    {
        errno = ufsErrno(r, 1);
        return -1;
    }
    return 0;
}

// One IOT read or write, fn, of n chars at the word address addr.
// Returns the chars moved, 0 at the end of the file, or -1 with errno set.
static int
ufsXfer(Desc *dP, int fn, int addr, int n)
{
int r;

    gUfsBlk[0] = dP->unit;
    gUfsBlk[1] = addr;
    gUfsBlk[2] = n;
    r = (__c1_iot(fn, (int)gUfsBlk) + 0);   // made +0, as ufsOpen's
    if( r < 0 )
    {
        errno = ufsErrno(r, 0);
        return -1;
    }
    return r;
}

// Seek dP's file to offset chars from whence (lseek's, whose values are
// the IOT's).
// Returns the new position, or -1 with errno set (EINVAL for a position
// before the start, or a whence that is none of the three).
static off_t
ufsSeek(Desc *dP, off_t offset, int whence)
{
unsigned long mag;
unsigned high;
unsigned low;
int r;

    // The offset is passed as a sign and a 35-bit magnitude, high word
    // first, and the position comes back with its high 17 bits in IO and
    // its low 18 in AC.
    high = 0;
    if( offset < 0 )
    {
        high = 0400000;
        offset = -offset;
    }
    mag = (unsigned long)offset;
    gUfsBlk[0] = dP->unit;
    gUfsBlk[1] = whence;
    gUfsBlk[2] = (high | (unsigned)(mag >> 18));
    gUfsBlk[3] = (unsigned)mag;
    r = __c1_iotac(UFS_SEEK, (int)gUfsBlk, &low);
    if( r < 0 )
    {
        errno = ufsErrno(r, 0);
        return -1;
    }
    return (off_t)(((unsigned long)(unsigned)r << 18) | low);
}

// Read or write n chars at bufP, n at least 0, as one IOT or a few; a read
// stops at the file's end, a write when the host takes fewer than it was
// given.
// Returns the count, 0 at the end of the file, or -1 with errno set when
// nothing was moved.
static int
ufsMove(Desc *dP, char *bufP, int n, int write)
{
int count;
int got;
int fn;
int k;

    fn = ( write?UFS_WRITE:UFS_READ );
    if( write && (dP->flags & O_APPEND) && (ufsSeek(dP, 0, SEEK_END) < 0) )
    {
        dP->flags = (dP->flags | DF_ERR);
        return -1;
    }
    // A piece from an even byte address is handed over as it is, an odd
    // first char and a read's odd last char through gUfsWord.
    count = 0;
    while( count < n )
    {
        k = (n - count);
        if( ((int)(bufP + count) & 1) || (!write && (k == 1)) )
        {
            // all 9 bits, since a binary file keeps the 9th and text mode's
            // IOT drops it; shifted unsigned, as an int's shift would lose
            // it to the sign
            k = 1;
            if( write )
            {
                gUfsWord = ((unsigned)(bufP[count] & 0777) << 9);
            }
            got = ufsXfer(dP, fn, (int)&gUfsWord, 1);
            if( (got > 0) && !write )
            {
                bufP[count] = ((gUfsWord >> 9) & 0777);
            }
        }
        else
        {
            if( k > UFS_XFER )
            {
                k = UFS_XFER;
            }
            if( !write )
            {
                k = (k & ~1);
            }
            got = ufsXfer(dP, fn, ((int)(bufP + count) >> 1), k);
        }
        if( got < 0 )
        {
            if( count == 0 )
            {
                dP->flags = (dP->flags | DF_ERR);
                return -1;
            }
            break;
        }
        count += got;
        if( got < k )
        {
            break;
        }
    }
    if( !write && (count == 0) && (n > 0) )
    {
        dP->flags = (dP->flags | DF_EOF);
    }
    return count;
}

#ifdef __C1_UFS_WBUF
// Send the chars dP's buffer gathered to the host, at the file's end under
// O_APPEND; the buffer is empty after, the chars dropped when the host
// refuses them, so a failing file does not fail every later call too.
// Returns 0, or -1 with errno set and the error flag.
static int
ufsFlush(Desc *dP)
{
int n;
int got;

    if( !(dP->flags & DF_DIRTY) )
    {
        return 0;
    }
    n = dP->state;
    dP->flags = (dP->flags & ~(unsigned)DF_DIRTY);
    dP->state = 0;
    dP->arg = 0;
    if( n <= 0 )
    {
        return 0;
    }
    got = ufsMove(dP, ufsBufOf(dP), n, 1);
    if( got != n )
    {
        if( got >= 0 )
        {
            errno = EIO;    // the host took fewer than it was given
        }
        dP->flags = (dP->flags | DF_ERR);
        return -1;
    }
    return 0;
}
#endif

// Read up to n chars of dP's file into bufP, n at least 0, the chars its
// buffer holds first.
// Returns the count, 0 at the end of the file, or -1 with errno set.
static int
ufsRead(Desc *dP, char *bufP, int n)
{
char *cP;
int count;
int got;

#ifdef __C1_UFS_WBUF
    if( (dP->flags & DF_DIRTY) && (ufsFlush(dP) < 0) )
    {
        return -1;
    }
#endif
    cP = ufsBufOf(dP);
    count = (dP->state - dP->arg);
    if( count > n )
    {
        count = n;
    }
    if( count > 0 )
    {
        moveChars(bufP, (cP + dP->arg), count);
        dP->arg = (dP->arg + count);
    }
    // The buffer empty, a piece of a buffer's length or more goes straight
    // into bufP, and a smaller one through the buffer, filled by one IOT
    // read from its even start, so the zero the IOT gives an odd count's
    // last low half lands in the buffer.
    if( (n - count) >= UFS_BUFC )
    {
        got = ufsMove(dP, (bufP + count), (n - count), 0);
        if( got < 0 )
        {
            return ( (count > 0)?count:-1 );
        }
        return (count + got);
    }
    if( (count > 0) || (n == 0) )
    {
        return count;
    }
    got = ufsXfer(dP, UFS_READ, ((int)cP >> 1), UFS_BUFC);
    if( got < 0 )
    {
        dP->flags = (dP->flags | DF_ERR);
        return -1;
    }
    if( got == 0 )
    {
        dP->flags = (dP->flags | DF_EOF);
        return 0;
    }
    count = ( (got < n)?got:n );
    moveChars(bufP, cP, count);
    dP->state = got;
    dP->arg = count;
    return count;
}

// Drop the chars dP's buffer read ahead, the host seeked back over them,
// before a write.
// Returns 0, or -1 with errno set and the error flag.
static int
ufsDrop(Desc *dP)
{
int left;

    left = (dP->state - dP->arg);
    dP->state = 0;
    dP->arg = 0;
    if( (left > 0) && (ufsSeek(dP, -(off_t)left, SEEK_CUR) < 0) )
    {
        dP->flags = (dP->flags | DF_ERR);
        return -1;
    }
    return 0;
}

#ifdef __C1_UFS_WBUF
// Write n chars from bufP, n at least 0, into dP's buffer, the chars read
// ahead dropped first, the buffer sent when they do not fit, and a piece
// of a buffer's length or more sent straight to the host after it.
// Returns the count, or -1 with errno set.
static int
ufsWrite(Desc *dP, const char *bufP, int n)
{
    if( !(dP->flags & DF_DIRTY) && (ufsDrop(dP) < 0) )
    {
        return -1;
    }
    if( ((dP->state + n) > UFS_BUFC) && (ufsFlush(dP) < 0) )
    {
        return -1;
    }
    if( n >= UFS_BUFC )
    {
        return ufsMove(dP, (char *)bufP, n, 1);
    }
    moveChars((ufsBufOf(dP) + dP->state), bufP, n);
    dP->state = (dP->state + n);
    dP->flags = (dP->flags | DF_DIRTY);
    return n;
}
#endif

// lseek on dP's file, the program's position counting the chars read
// ahead, or under ufs(buffered) the chars written and not yet sent.
// Returns the new position, or -1 with errno set, the buffer then kept.
static off_t
ufsLseek(Desc *dP, off_t offset, int whence)
{
off_t pos;
int left;

    // A seek that moves drops the first and sends the second; ftell's,
    // SEEK_CUR by 0, keeps both, but under O_APPEND sends the chars
    // written, whose place is the file's end only once they are sent.
#ifdef __C1_UFS_WBUF
    if( dP->flags & DF_DIRTY )
    {
        if( (whence == SEEK_CUR) && (offset == 0) && !(dP->flags & O_APPEND) )
        {
            pos = ufsSeek(dP, 0, SEEK_CUR);
            return ( (pos < 0)?pos:(pos + dP->state) );
        }
        if( ufsFlush(dP) < 0 )
        {
            return -1;
        }
    }
#endif
    left = (dP->state - dP->arg);
    if( (whence == SEEK_CUR) && (offset == 0) )
    {
        pos = ufsSeek(dP, 0, SEEK_CUR);
        return ( (pos < 0)?pos:(pos - left) );
    }
    if( whence == SEEK_CUR )
    {
        offset = (offset - left);
    }
    pos = ufsSeek(dP, offset, whence);
    if( pos >= 0 )
    {
        dP->state = 0;
        dP->arg = 0;
    }
    return pos;
}

// Close dP's host file.
// Returns 0, or -1 with errno EBADF when the IOT has no such file, as
// after the emulator stopped.
static int
ufsClose(Desc *dP)
{
    if( __c1_iot(UFS_CLOSE, dP->unit) < 0 )
    {
        errno = EBADF;
        return -1;
    }
    return 0;
}

// Nonzero when fd is a host file, for tmpfile, which deletes one at once.
int
__c1_fdhost(int fd)
{
    return ( (fd >= 3) && (fd < FOPEN_MAX) && (gDesc[fd].drv == DRV_UFS) );
}
#endif

#ifdef C1_FAST
// The read and write windows.
//
// fgetc and fgets (stream.c, stdio.c) take a host or volume file's chars
// straight from its buffer while the window is open on it.
// __c1_rfd is its descriptor, 0 for none (the console's 0 never has one),
// __c1_rp the next char, __c1_rend the end of the buffer's chars for the
// file, a volume text file's zero half left out, and __c1_rtext is set for
// a volume's text file, whose '\r' is read as '\n'.
// So a char costs two compares of plain words, not descOf and the drivers'
// tests.
// There is one window, not one a descriptor, since a field of the
// descriptor would cost descOf's multiply on every char.
// Every entry below that reads, writes, seeks or closes a descriptor first
// gives the window back (winBack), the position taken from __c1_rp;
// __c1_fdgetc reads a char the slow way and opens the window on what
// follows.
//
// fputc and fputs (stream.c) put a volume file's chars, or under
// ufs(buffered) a host file's, straight into its buffer the same way,
// while the write window is open on it.
// __c1_wfd is its descriptor, __c1_wp the next char's place, __c1_wend the
// buffer's end (a volume's block, whose words are the file's allocation),
// and __c1_wtext is set for a volume's text file, whose '\n' is written as
// '\r'.
// Given back, the window marks the buffer written and sets the position,
// and for a volume the length, as fileWrite and ufsWrite would.
// __c1_fdputc writes a char the slow way and opens it on what follows;
// __c1_fdputs opens it too, when stream.c asks.
// A stream under setvbuf's _IOLBF or _IONBF never asks, so its flushes
// stay where stream.c's modeFlush puts them.
// Opening either window gives both back first, through read and write, so
// the two are never on one descriptor.

int __c1_rfd;               // the window's descriptor, 0 for none
char *__c1_rp;              // its next char
char *__c1_rend;            // the end of its chars
int __c1_rtext;             // set for a volume's text file, '\r' read as '\n'
static char *gWinBaseP;     // the first char of the window's buffer
#ifdef C1_WFAST
int __c1_wfd;               // the write window's descriptor, 0 for none
char *__c1_wp;              // the next char's place
char *__c1_wend;            // the end of the room
int __c1_wtext;             // set for a volume's text file, '\n' as '\r'
static char *gWBaseP;       // the first char of the write window's buffer
static int gWStart;         // the window's first char, in the buffer
#endif

// Give the windows back, each one's descriptor's position from __c1_rp
// or __c1_wp, and what the write window put in its buffer marked written;
// the windows are then closed.
static void
winBack(void)
{
Desc *dP;
int at;

    if( __c1_rfd )
    {
        dP = &gDesc[__c1_rfd];
        at = (int)(__c1_rp - gWinBaseP);
#ifdef __C1_DEV_UFS
        if( dP->drv == DRV_UFS )
        {
            dP->arg = at;
        }
#endif
#ifdef __C1_DEV_FS
        if( dP->drv == DRV_FILE )
        {
            dP->wd = at;
            if( at >= BLOCK_CHARS )
            {
                dP->wd = 0;
                dP->blk++;
            }
        }
#endif
        __c1_rfd = 0;
        __c1_rend = __c1_rp;
    }
#ifdef C1_WFAST
    if( __c1_wfd )
    {
        dP = &gDesc[__c1_wfd];
        at = (int)(__c1_wp - gWBaseP);
#ifdef __C1_UFS_WBUF
        if( (dP->drv == DRV_UFS) && (at > gWStart) )
        {
            dP->state = at;
            dP->flags = (dP->flags | DF_DIRTY);
        }
#endif
#ifdef __C1_DEV_FS
        if( dP->drv == DRV_FILE )
        {
            if( at > gWStart )
            {
                fileGrow(dP, (at - 1));
            }
            dP->wd = at;
            if( at >= BLOCK_CHARS )
            {
                dP->wd = 0;
                dP->blk++;
            }
        }
#endif
        __c1_wfd = 0;
        __c1_wend = __c1_wp;
    }
#endif
}

// Open the window on fd's buffer from its position, when fd is a host
// file, or a volume's file whose block is in its buffer, and chars
// follow; else leave it closed.
static void
winOpen(int fd)
{
Desc *dP;
char *baseP;
#ifdef __C1_DEV_FS
int words;
int end;
#endif

    dP = &gDesc[fd];
    baseP = NULL;
#ifdef __C1_DEV_UFS
    if( dP->drv == DRV_UFS )
    {
        baseP = ufsBufOf(dP);
        __c1_rp = (baseP + dP->arg);
        __c1_rend = (baseP + dP->state);
        __c1_rtext = 0;
    }
#endif
#ifdef __C1_DEV_FS
    if( (dP->drv == DRV_FILE) && (dP->bufBlk == dP->blk) )
    {
        // the file's chars in the block, as fileRead counts them
        baseP = bufOf(fd);
        end = BLOCK_CHARS;
        words = (dP->lenW - (dP->blk * BLOCK_WORDS));
        if( words < BLOCK_WORDS )
        {
            end = (words * 2);
            if( (dP->flags & O_TEXT) && (end > dP->wd) && (baseP[(end - 1)] == 0) )
            {
                end--;
            }
        }
        __c1_rp = (baseP + dP->wd);
        __c1_rend = (baseP + end);
        __c1_rtext = ( (dP->flags & O_TEXT) != 0 );
    }
#endif
    if( baseP && (__c1_rp != __c1_rend) )
    {
        __c1_rfd = fd;
        gWinBaseP = baseP;
    }
    else
    {
        __c1_rend = __c1_rp;
    }
}

// fgetc's slow path, when fd has no window or it is used up, one char by
// read, which fills the buffer, then the window opened on the chars after
// it.
// Returns the char, or EOF at the end of the input or on an error.
int
__c1_fdgetc(int fd)
{
char c;

    if( read(fd, &c, 1) != 1 )
    {
        return EOF;
    }
    winOpen(fd);
    return c;
}

// The end of the line from pP, within pP to endP, just past the first
// '\n', or the first '\r' too when cr is set (a volume's text file, whose
// '\r' is read as '\n'); endP when there is none.
static char *
lineEnd(char *pP, char *endP, int cr)
{
unsigned *wP;
unsigned *wEndP;
unsigned w;
unsigned half;
unsigned hiEnd;
unsigned loEnd;
int c;

    loEnd = ( cr?015u:012u );
    hiEnd = (loEnd << 9);
    if( (pP != endP) && (((unsigned)pP & 1u) != 0) )
    {
        c = *pP;
        pP++;
        if( (c == '\n') || (c == (int)loEnd) )
        {
            return pP;
        }
    }
    // A word's two chars are tested together, a load and two masks where a
    // char is a call.
    wP = (unsigned *)pP;
    wEndP = (unsigned *)endP;
    while( wP != wEndP )
    {
        w = *wP;
        half = (w & 0777000u);
        if( (half == 012000u) || (half == hiEnd) )
        {
            return ((char *)wP + 1);
        }
        half = (w & 0777u);
        if( (half == 012u) || (half == loEnd) )
        {
            return ((char *)wP + 2);
        }
        wP++;
    }
    // an odd last char, the line's end or not, is the last there is
    return endP;
}

// fgets' fast path, up to n chars, n above 0, from fd's window into sP,
// through the first '\n', found and moved a word at a time; a volume text
// file's '\r' that ends the line is given as '\n'.
// Returns the count, 0 when fd has no window open.
int
__c1_fdgets(int fd, char *sP, int n)
{
char *pP;
char *endP;
int k;

    if( fd != __c1_rfd )
    {
        return 0;
    }
    pP = __c1_rp;
    endP = __c1_rend;
    if( (endP - pP) > n )
    {
        endP = (pP + n);
    }
    endP = lineEnd(pP, endP, __c1_rtext);
    k = (int)(endP - pP);
    moveChars(sP, pP, k);
    if( __c1_rtext && (k > 0) && (sP[(k - 1)] == '\r') )
    {
        sP[(k - 1)] = '\n';
    }
    __c1_rp = endP;
    return k;
}

#ifdef C1_WFAST
// Open the write window on fd's buffer from its position, when fd is a
// volume's file whose block is in its buffer, or a host file under
// ufs(buffered) whose buffer holds no chars read ahead; else leave it
// closed.
static void
winWOpen(int fd)
{
Desc *dP;
char *baseP;

    // Called just after a write to fd succeeded, so fd may be written.
    dP = &gDesc[fd];
    baseP = NULL;
#ifdef __C1_UFS_WBUF
    if( (dP->drv == DRV_UFS) && ((dP->flags & DF_DIRTY) || (dP->state == 0)) )
    {
        baseP = ufsBufOf(dP);
        gWStart = dP->state;
        __c1_wend = (baseP + UFS_BUFC);
        __c1_wtext = 0;
    }
#endif
#ifdef __C1_DEV_FS
    if( (dP->drv == DRV_FILE) && (dP->bufBlk == dP->blk) )
    {
        baseP = bufOf(fd);
        gWStart = dP->wd;
        __c1_wend = (baseP + BLOCK_CHARS);
        __c1_wtext = ( (dP->flags & O_TEXT) != 0 );
    }
#endif
    if( baseP )
    {
        __c1_wp = (baseP + gWStart);
        if( __c1_wp != __c1_wend )
        {
            __c1_wfd = fd;
            gWBaseP = baseP;
            return;
        }
    }
    __c1_wend = __c1_wp;
}

// fputc's slow path, when fd has no write window or it is full, one char
// by write, which sends or loads the buffer as it needs, then the window
// opened on the room after it.
// Returns the char, or EOF on an error.
int
__c1_fdputc(int fd, int c)
{
char ch;

    ch = c;
    if( write(fd, &ch, 1) != 1 )
    {
        return EOF;
    }
    winWOpen(fd);
    return ch;
}

// The n chars at sP, n above 0, into the write window, which has room for
// them; a volume text file's '\n' as '\r'.
static void
winPut(const char *sP, int n)
{
int i;
int c;

    if( __c1_wtext )
    {
        for( i = 0; i < n; i++ )
        {
            c = sP[i];
            if( c == '\n' )
            {
                c = '\r';
            }
            __c1_wp[i] = c;
        }
    }
    else
    {
        moveChars(__c1_wp, sP, n);
    }
    __c1_wp = (__c1_wp + n);
}
#endif
#endif

// Every descriptor.

// One char from the descriptor; first is set for a read's first char,
// which may wait.
// Returns the char, G_EOF at the end of the input, G_WAIT when nothing has
// come and the read may not wait, G_ERR on an error (errno set).
static int
getOne(Desc *dP, int first)
{
int c;

    // Later chars of a read are taken from the typewriter and DCS2 only
    // when they have come, so a read returns what is waiting.
    switch( dP->drv )
    {
    case DRV_CONSOLE:
#ifdef __C1_FREOPEN
        // getchar is stdin's then, which may be reopened (stdio.c)
        return __c1_congetc();
#else
        return getchar();
#endif
#ifdef __C1_DEV_TTY
    case DRV_TTY:
        if( (!first || (dP->flags & O_NONBLOCK)) && !__c1_ttyrdy() )
        {
            return G_WAIT;
        }
        return __c1_ttyget();
#endif
#ifdef __C1_DEV_PTR
    case DRV_PTR:
        for( ;; )
        {
            c = __c1_ptrget( (dP->flags & DF_SEEN)?dP->arg:0 );
            if( c < 0 )
            {
                return G_EOF;
            }
            dP->flags = (dP->flags | DF_SEEN);
            if( c || !(dP->flags & O_TEXT) )
            {
                return c;
            }
        }
#endif
#ifdef C1_ANY_DCS
    case DRV_DCS:
        // In text mode a line's end is '\n', whether the caller ends it
        // with CR, CR LF, CR NUL (telnet's two) or LF; a CR is read as
        // '\n', and an LF or NUL just after it is dropped.
        for( ;; )
        {
            c = dcsGet(dP, (first && !(dP->flags & O_NONBLOCK)));
            if( (c < 0) || !(dP->flags & O_TEXT) )
            {
                return c;
            }
            if( dP->flags & DF_CR )
            {
                dP->flags = (dP->flags & ~(unsigned)DF_CR);
                if( (c == '\n') || (c == 0) )
                {
                    continue;
                }
            }
            if( c == '\r' )
            {
                dP->flags = (dP->flags | DF_CR);
                c = '\n';
            }
            return c;
        }
#endif
    }
    errno = EBADF;
    return G_ERR;
}

// Write c to the descriptor.
// Returns 0, or -1 with errno set.
static int
putOne(Desc *dP, int c)
{
    switch( dP->drv )
    {
    case DRV_CONSOLE:
        putchar(c);
        return 0;
#ifdef __C1_DEV_TTY
    case DRV_TTY:
        __c1_ttyput(c);
        return 0;
#endif
#ifdef __C1_DEV_PTP
    case DRV_PTP:
        __c1_ptpput(c);
        return 0;
#endif
#ifdef C1_ANY_DCS
    case DRV_DCS:
        // '\n' goes as it is, since DCS2's telnet mode sends it as CR LF.
        return dcsPut(dP, c);
#endif
#ifdef __C1_DEV_LPT
    case DRV_LPT:
        return lptPut(dP, c);
#endif
    }
    errno = EBADF;
    return -1;
}

// The text after a device's name at the front of nameP, "" for the name
// alone, ":..." for the name and more.
// Returns NULL when nameP does not start with devP.
static const char *
devName(const char *nameP, const char *devP)
{
    while( *devP )
    {
        if( *nameP != *devP )
        {
            return NULL;
        }
        nameP++;
        devP++;
    }
    if( *nameP && (*nameP != ':') )
    {
        return NULL;
    }
    return nameP;
}

// Open the device nameP with the O_ flags, and the device's options optP
// (fopen's text after the comma in its mode, or NULL).
// Returns the descriptor, or -1 with errno set.
int
__c1_open(const char *nameP, int flags, const char *optP)
{
Desc *dP;
const char *restP;
const char *fileP;
int access;
int fd;
int drv;

    for( fd = 3; fd < FOPEN_MAX; fd++ )
    {
        if( !gDesc[fd].drv )
        {
            break;
        }
    }
    if( fd >= FOPEN_MAX )
    {
        errno = EMFILE;
        return -1;
    }
    dP = &gDesc[fd];
    dP->flags = (flags & ~(DF_SEEN | DF_EOF | DF_ERR | DF_CR));
    dP->unit = 0;
    dP->state = 0;
    dP->arg = 0;
    dP->mode = 0;
    access = (flags & O_ACCMODE);
    drv = 0;
    restP = NULL;
    fileP = NULL;
#ifdef C1_ANY_DCS
    restP = devName(nameP, "dcs");
    if( restP )
    {
        if( dcsOpen(dP, restP, optP) < 0 )
        {
            return -1;
        }
        drv = DRV_DCS;
    }
#endif
#ifdef C1_ANY_RAW
    dP->blk = 0;
    dP->wd = 0;
    dP->status = 0;
#endif
#ifdef __C1_DEV_DRUM
    if( !drv )
    {
        restP = devName(nameP, "drum");
        if( restP )
        {
            if( drumOpen(dP, restP, &fileP) < 0 )
            {
                return -1;
            }
            drv = DRV_DRUM;
        }
    }
#endif
#ifdef __C1_DEV_MICROTAPE
    if( !drv )
    {
        restP = devName(nameP, "microtape");
        if( restP )
        {
            if( tapeOpen(dP, restP, &fileP) < 0 )
            {
                return -1;
            }
            drv = DRV_MT;
        }
    }
#endif
#ifdef __C1_DEV_LPT
    if( !drv )
    {
        restP = devName(nameP, "lpt");
        if( restP )
        {
            if( lptOpen(dP, flags, restP, optP) < 0 )
            {
                return -1;
            }
            drv = DRV_LPT;
            optP = NULL;        // lptOpen has read them
        }
    }
#endif
    if( (drv != DRV_DCS) && !fileP && optP && *optP )
    {
        // only DCS2, the printer and files take options
        errno = EINVAL;
        return -1;
    }
#ifdef __C1_DEV_TTY
    if( strcmp(nameP, "tty") == 0 )
    {
        __c1_ttyopen();
        drv = DRV_TTY;
    }
#endif
#ifdef __C1_DEV_PTR
    if( strcmp(nameP, "ptr") == 0 )
    {
        if( access != O_RDONLY )
        {
            errno = EACCES;
            return -1;
        }
        dP->arg = PTR_WAIT;
        drv = DRV_PTR;
    }
#endif
#ifdef __C1_DEV_PTP
    if( strcmp(nameP, "ptp") == 0 )
    {
        if( access != O_WRONLY )
        {
            errno = EACCES;
            return -1;
        }
        drv = DRV_PTP;
    }
#endif
#ifdef __C1_DEV_UFS
    if( !drv )
    {
        restP = ufsPath(nameP);
        if( restP )
        {
            if( ufsOpen(dP, restP, flags) < 0 )
            {
                return -1;
            }
            drv = DRV_UFS;
        }
    }
#endif
    if( !drv )
    {
        errno = ENODEV;
        return -1;
    }
#ifdef __C1_DEV_FS
    if( fileP )
    {
        dP->drv = drv;
        if( fileOpen(dP, fd, fileP, flags, optP) < 0 )
        {
            dP->drv = 0;
            return -1;
        }
        drv = DRV_FILE;
    }
#endif
    dP->drv = drv;
    return fd;
}

// Open the device nameP (<fcntl.h>); a third argument, read under O_CREAT,
// is the permissions of a host file the open makes, and is not used
// elsewhere.
// Returns the descriptor, or -1 with errno set.
int
open(const char *nameP, int flags, ...)
{
#ifdef __C1_DEV_UFS
va_list ap;
int fd;

    if( flags & O_CREAT )
    {
        va_start(ap, flags);
        gUfsPerm = va_arg(ap, int);
        va_end(ap);
    }
    fd = __c1_open(nameP, flags, NULL);
    gUfsPerm = UFS_PERM;
    return fd;
#else
    return __c1_open(nameP, flags, NULL);
#endif
}

// Read up to n chars from fd into bufP, a line at most from the console,
// the typewriter and DCS2, and from those two only what has come once one
// char is read; up to n from the reader, fewer only at the end of the tape.
// Returns the count, 0 at the end of the input, or -1 with errno set
// (EAGAIN when non-blocking and nothing has come).
int
read(int fd, void *bufP, int n)
{
Desc *dP;
char *pP;
int count;
int c;

    dP = descOf(fd);
    if( !dP )
    {
        return -1;
    }
#ifdef C1_FAST
    winBack();
#endif
    if( (dP->drv != DRV_CONSOLE) && ((dP->flags & O_ACCMODE) == O_WRONLY) )
    {
        errno = EBADF;
        return -1;
    }
    if( n < 0 )
    {
        errno = EINVAL;
        return -1;
    }
#ifdef C1_ANY_RAW
    if( (dP->drv == DRV_DRUM) || (dP->drv == DRV_MT) )
    {
        return rawMove(dP, bufP, n, 0);
    }
#endif
#ifdef __C1_DEV_FS
    if( dP->drv == DRV_FILE )
    {
        return fileRead(dP, fd, bufP, n);
    }
#endif
#ifdef __C1_DEV_UFS
    if( dP->drv == DRV_UFS )
    {
        return ufsRead(dP, bufP, n);
    }
#endif
    pP = bufP;
    count = 0;
    while( count < n )
    {
        c = getOne(dP, (count == 0));
        if( c == G_EOF )
        {
            if( count == 0 )
            {
                dP->flags = (dP->flags | DF_EOF);
            }
            break;
        }
        if( c == G_WAIT )
        {
            if( count == 0 )
            {
                errno = EAGAIN;
                return -1;
            }
            break;
        }
        if( c == G_ERR )
        {
            if( count == 0 )
            {
                dP->flags = (dP->flags | DF_ERR);
                return -1;
            }
            break;
        }
        pP[count] = c;
        count++;
        if( (c == '\n') && (dP->drv != DRV_PTR) )
        {
            break;
        }
    }
    return count;
}

// The open descriptor fd when it may be written, the read window given
// back; NULL with errno set when it is not one, or was opened for reading
// only (EBADF).
static Desc *
writable(int fd)
{
Desc *dP;

#ifdef C1_FAST
    winBack();
#endif
    dP = descOf(fd);
    if( dP && (dP->drv != DRV_CONSOLE) && ((dP->flags & O_ACCMODE) == O_RDONLY) )
    {
        errno = EBADF;
        return NULL;
    }
    return dP;
}

// Write n chars from bufP to dP, descriptor fd, a file or a device that
// takes a char at a time, not the raw drum or tape.
// Returns the count written, or -1 with errno set when none was.
static int
writeChars(Desc *dP, int fd, const char *bufP, int n)
{
int count;

    // write and __c1_fdputs each take the raw drum and tape apart, so a
    // program that never writes them a count it does not know keeps
    // rawMove out.
#ifdef __C1_DEV_FS
    if( dP->drv == DRV_FILE )
    {
        if( n < 0 )
        {
            errno = EINVAL;
            return -1;
        }
        return fileWrite(dP, fd, bufP, n);
    }
#endif
#ifdef __C1_DEV_UFS
    if( dP->drv == DRV_UFS )
    {
        if( n < 0 )
        {
            errno = EINVAL;
            return -1;
        }
#ifdef __C1_UFS_WBUF
        return ufsWrite(dP, bufP, n);
#else
        if( ufsDrop(dP) < 0 )
        {
            return -1;
        }
        return ufsMove(dP, (char *)bufP, n, 1);
#endif
    }
#endif
    for( count = 0; count < n; count++ )
    {
        if( putOne(dP, bufP[count]) < 0 )
        {
            dP->flags = (dP->flags | DF_ERR);
            if( count == 0 )
            {
                return -1;
            }
            break;
        }
    }
    return count;
}

// Write n chars from bufP to fd.
// Returns the count written, or -1 with errno set when none was.
int
write(int fd, const void *bufP, int n)
{
Desc *dP;

    dP = writable(fd);
    if( !dP )
    {
        return -1;
    }
#ifdef C1_ANY_RAW
    if( (dP->drv == DRV_DRUM) || (dP->drv == DRV_MT) )
    {
        return rawMove(dP, (char *)bufP, n, 1);
    }
#endif
    return writeChars(dP, fd, bufP, n);
}

// Write the n chars at sP, n above 0, to fd as fputs's n writes of one
// char each would, in one write; the window is opened after when win is
// set (stream.c's fputs on a stream under _IOFBF).
// Returns n, or -1 with errno set.
#ifdef C1_WFAST
int __c1_fdputs(int fd, const char *sP, int n, int win)
#else
int __c1_fdputs(int fd, const char *sP, int n)
#endif
{
    Desc *dP;
    int count;

    // With the write window, the chars go into it when it is open on fd and
    // has room for them all; else by write.
#ifdef C1_WFAST
    if( (fd == __c1_wfd) && ((int)(__c1_wend - __c1_wp) >= n) )
    {
        winPut(sP, n);
        return n;
    }
#endif
    dP = writable(fd);
    if( !dP )
    {
        return -1;
    }
    // A raw drum or tape refuses a write of one char (EINVAL, rawMove's odd
    // count), so it refuses these.
#ifdef C1_ANY_RAW
    if( (dP->drv == DRV_DRUM) || (dP->drv == DRV_MT) )
    {
        errno = EINVAL;
        return -1;
    }
#endif
    // A write that stops short is a failure with the errno the failing
    // char's write would give, and the error flag that write would set.
    count = writeChars(dP, fd, sP, n);
    if( (count >= 0) && (count < n) )
    {
        dP->flags = (dP->flags | DF_ERR);
        return -1;
    }
#ifdef C1_WFAST
    if( win && (count == n) )
    {
        winWOpen(fd);
    }
#endif
    return count;
}

// Close fd; the console's three stay open.
// Returns 0, or -1 with errno EBADF.
int
close(int fd)
{
Desc *dP;
#ifdef __C1_UFS_WBUF
int failed;

    failed = 0;
#endif

    dP = descOf(fd);
    if( !dP )
    {
        return -1;
    }
    if( fd < 3 )
    {
        return 0;
    }
#ifdef C1_FAST
    winBack();
#endif
#ifdef C1_ANY_DCS
    if( dP->drv == DRV_DCS )
    {
        dcsClose(dP);
    }
#endif
#ifdef __C1_DEV_LPT
    if( dP->drv == DRV_LPT )
    {
        lptClose(dP);
    }
#endif
#ifdef __C1_DEV_FS
    if( dP->drv == DRV_FILE )
    {
        dP->drv = 0;
        return fileClose(dP, fd);
    }
#endif
#ifdef __C1_DEV_UFS
    if( dP->drv == DRV_UFS )
    {
        dP->drv = 0;
#ifdef __C1_UFS_WBUF
        // the chars gathered sent first; the file is closed even when
        // that fails, and the failure reported
        if( ufsFlush(dP) < 0 )
        {
            failed = errno;
        }
        if( (ufsClose(dP) < 0) || failed )
        {
            if( failed )
            {
                errno = failed;
            }
            return -1;
        }
        return 0;
#else
        return ufsClose(dP);
#endif
    }
#endif
    dP->drv = 0;
    return 0;
}

// Seek fd, which only the raw drum and tape, a volume's files and the
// host's can.
// Returns the new position in chars, or -1 with errno set (ESPIPE for a
// device that cannot seek, or EBADF).
off_t
lseek(int fd, off_t offset, int whence)
{
Desc *dP;

    dP = descOf(fd);
    if( !dP )
    {
        return -1;
    }
#ifdef C1_FAST
    winBack();
#endif
#ifdef C1_ANY_RAW
    if( (dP->drv == DRV_DRUM) || (dP->drv == DRV_MT) )
    {
        return rawSeek(dP, offset, whence);
    }
#endif
#ifdef __C1_DEV_FS
    if( dP->drv == DRV_FILE )
    {
        return fileSeek(dP, fd, offset, whence);
    }
#endif
#ifdef __C1_DEV_UFS
    if( dP->drv == DRV_UFS )
    {
        return ufsLseek(dP, offset, whence);
    }
#endif
    errno = ESPIPE;
    return -1;
}

// fcntl's F_GETFL, F_SETFL (O_NONBLOCK and O_APPEND), F_GETFD and F_SETFD.
// Returns as each asks, or -1 with errno set.
int
fcntl(int fd, int cmd, ...)
{
va_list ap;
Desc *dP;
int arg;

    dP = descOf(fd);
    if( !dP )
    {
        return -1;
    }
    va_start(ap, cmd);
    arg = va_arg(ap, int);
    va_end(ap);
    switch( cmd )
    {
    case F_GETFD:
    case F_SETFD:
        return 0;
    case F_GETFL:
        return (dP->flags & (O_ACCMODE | O_APPEND | O_NONBLOCK));
    case F_SETFL:
        dP->flags = ((dP->flags & ~(unsigned)(O_APPEND | O_NONBLOCK)) | (arg & (O_APPEND | O_NONBLOCK)));
        return 0;
    }
    errno = EINVAL;
    return -1;
}

// A device's settings (<pdp1/devctl.h>).
// Returns 0 or the value asked for, or -1 with errno set.
int
devctl(int fd, int request, ...)
{
va_list ap;
Desc *dP;
int arg;

    dP = descOf(fd);
    if( !dP )
    {
        return -1;
    }
    va_start(ap, request);
    arg = va_arg(ap, int);
    va_end(ap);
#ifdef C1_FAST
    winBack();
#endif
    switch( dP->drv )
    {
#ifdef __C1_DEV_PTR
    case DRV_PTR:
        if( (request == DC_TIMEOUT) && (arg >= 0) )
        {
            dP->arg = arg;
            return 0;
        }
        break;
#endif
#ifdef C1_ANY_DCS
    case DRV_DCS:
        return dcsCtl(dP, request, arg);
#endif
#ifdef C1_ANY_RAW
    case DRV_DRUM:
    case DRV_MT:
        return rawCtl(dP, request, arg);
#endif
#ifdef __C1_DEV_FS
    case DRV_FILE:
        return fileCtl(dP, fd, request, arg);
#endif
#ifdef __C1_DEV_LPT
    case DRV_LPT:
        return lptCtl(dP, request, arg);
#endif
    }
    errno = EINVAL;
    return -1;
}

#ifdef C1_WFAST
// Write fd's buffered chars to its volume, or under ufs(buffered) to the
// host, for fflush; every file's when fd is -1.
// A volume file's length reaches the volume only at the close.
// Returns 0, or -1 with errno set.
int
__c1_fdflush(int fd)
{
int failed;
int k;

    winBack();
    failed = 0;
    for( k = 3; k < FOPEN_MAX; k++ )
    {
        if( (fd >= 0) && (fd != k) )
        {
            continue;
        }
#ifdef __C1_DEV_FS
        if( (gDesc[k].drv == DRV_FILE) && (bufFlush(&gDesc[k], k) < 0) )
        {
            failed = 1;
        }
#endif
#ifdef __C1_UFS_WBUF
        if( (gDesc[k].drv == DRV_UFS) && (ufsFlush(&gDesc[k]) < 0) )
        {
            failed = 1;
        }
#endif
    }
    return ( failed?-1:0 );
}
#endif

// The end-of-file and error flags of fd, DF_EOF and DF_ERR, for <stdio.h>.
int
__c1_fdflags(int fd)
{
    if( (fd < 0) || (fd >= FOPEN_MAX) )
    {
        return 0;
    }
    return (gDesc[fd].flags & (DF_EOF | DF_ERR));
}

// Clear fd's end-of-file and error flags.
void
__c1_fdclear(int fd)
{
    if( (fd >= 0) && (fd < FOPEN_MAX) )
    {
        gDesc[fd].flags = (gDesc[fd].flags & ~(unsigned)(DF_EOF | DF_ERR));
    }
}

// Close every descriptor the program opened, at each of its ends, main's
// return, exit and __fault.
// Once only, so a fault in a driver while closing does not close again.
void
__c1_closeall(void)
{
int fd;

    if( gEnding )
    {
        return;
    }
    gEnding = 1;
    for( fd = 3; fd < FOPEN_MAX; fd++ )
    {
        if( gDesc[fd].drv )
        {
            close(fd);
        }
    }
}

// Clear fd's end-of-file flag alone, for ungetc.
void
__c1_fdnoeof(int fd)
{
    if( (fd >= 0) && (fd < FOPEN_MAX) )
    {
        gDesc[fd].flags = (gDesc[fd].flags & ~(unsigned)DF_EOF);
    }
}

// remove, rename and the temporaries.
//
// Each works on a file of a volume, named as open names it, through a
// descriptor opened for the call.
// remove deletes the file by it; rename keeps it open while the volume's
// directory is rewritten, so the volume stays mounted; tmpnam opens each
// name it makes to see that no file has it.
// rename's new name is on the same volume, written the same way; a file of
// that name already there is refused (EEXIST).
//
// A host file (#pragma device(ufs)) is removed by IOT 40's delete, by its
// name; no IOT renames one, so rename refuses a host name.
// The temporaries are host files when #pragma tmpdir names a host
// directory, or when it names none and no volume is mounted, and then in
// the emulator's working directory, "ufs:TMPnnnn".

#if defined(__C1_DEV_FS) || defined(__C1_DEV_UFS)
#define TMP_DIGITS 4            // a temporary's counter, TMP_MAX's digits

static char gTmpName[L_tmpnam]; // tmpnam's name for a NULL argument
static int gTmpNext;            // the counter tmpnam tries next

// Delete the file nameP from its volume, or from the host.
// Returns 0, or -1 with errno set (ENOENT when it does not exist, EACCES
// when it is read-only, EINVAL when nameP is not a file of a volume or
// the host's, ENODEV when it names a device the program does not have).
int
remove(const char *nameP)
{
#ifdef __C1_DEV_FS
Desc *dP;
int status;
int fd;
int e;
#endif
#ifdef __C1_DEV_UFS
const char *pathP;

    pathP = ufsPath(nameP);
    if( pathP )
    {
        return ufsDelete(pathP);
    }
#endif
#ifdef __C1_DEV_FS
    fd = __c1_open(nameP, O_RDWR, NULL);
    if( fd < 0 )
    {
        return -1;
    }
    dP = &gDesc[fd];
    if( dP->drv != DRV_FILE )
    {
        close(fd);
        errno = EINVAL;
        return -1;
    }
    gPb[0] = fileOf(fd);
    status = fsCall(dP, FC_DELETE);
    if( status )
    {
        e = fsErrno(status, 1);
        close(fd);
        errno = e;
        return -1;
    }
    // the library closed its descriptor with the file
    dP->drv = 0;
    gVol[dP->vol].files--;
    return 0;
#else
    errno = ENODEV;
    return -1;
#endif
}

// Give the file oldP the name newP, both device paths of one volume.
// Returns 0, or -1 with errno set (ENOENT for no file oldP, EEXIST for a
// file newP already there, EINVAL for another volume, a bad name or a
// host file's name, ENODEV for a device the program does not have).
int
rename(const char *oldP, const char *newP)
{
#ifdef __C1_DEV_FS
const char *oldNameP;
const char *newNameP;
Desc *dP;
int status;
int fd;
#endif

#ifdef __C1_DEV_UFS
    // IOT 40 renames nothing
    if( ufsPath(oldP) || ufsPath(newP) )
    {
        errno = EINVAL;
        return -1;
    }
#endif
#ifdef __C1_DEV_FS
    oldNameP = strrchr(oldP, ':');
    newNameP = strrchr(newP, ':');
    if( !oldNameP || !newNameP || ((oldNameP - oldP) != (newNameP - newP))
        || (strncmp(oldP, newP, (size_t)(oldNameP - oldP)) != 0) )
    {
        errno = EINVAL;
        return -1;
    }
    fd = __c1_open(oldP, O_RDONLY, NULL);
    if( fd < 0 )
    {
        return -1;
    }
    dP = &gDesc[fd];
    if( dP->drv != DRV_FILE )
    {
        close(fd);
        errno = EINVAL;
        return -1;
    }
    gPb[0] = handleOf(dP->vol);
    gPb[1] = fsName(&gFsName[0], (oldNameP + 1));
    gPb[2] = fsName(&gFsName[NAME_WORDS], (newNameP + 1));
    gPb[3] = 0;
    status = ( (gPb[2] < 0)?FS_ENAME:fsCall(dP, FC_RENAME) );
    close(fd);
    if( status )
    {
        errno = fsErrno(status, 0);
        return -1;
    }
    return 0;
#else
    errno = ENODEV;
    return -1;
#endif
}

#ifdef __C1_DEV_FS
// n, 0 to 999, in decimal at pP.
// Returns the place after its digits.
static char *
putNumber(char *pP, int n)
{
    if( n >= 100 )
    {
        *pP = ('0' + (n / 100));
        pP++;
    }
    if( n >= 10 )
    {
        *pP = ('0' + ((n / 10) % 10));
        pP++;
    }
    *pP = ('0' + (n % 10));
    return (pP + 1);
}
#endif

// The temporaries' place as a device path at pathP, #pragma tmpdir's when
// the program gives one (c1 checks it fits L_tmpnam), else the mounted
// volume of the lowest handle, else, with the host's files, "ufs:".
// Returns the path's length, or -1 when there is none.
static int
tmpDir(char *pathP)
{
#ifdef __C1_TMPDIR
    strcpy(pathP, __C1_TMPDIR);
    return (int)strlen(pathP);
#else
#ifdef __C1_DEV_FS
    char *pP;
    int v;

    for( v = 0; v < FS_VOLS; v++ )
    {
        if( gVol[v].files > 0 )
        {
            break;
        }
    }
#ifdef __C1_DEV_UFS
    if( v >= FS_VOLS )
    {
        strcpy(pathP, "ufs:");
        return 4;
    }
#else
    if( v >= FS_VOLS )
    {
        return -1;
    }
#endif
    if( gVol[v].drv == DRV_DRUM )
    {
        strcpy(pathP, "drum:");
        pP = putNumber((pathP + 5), gVol[v].unit);
        *pP = '-';
        pP = putNumber((pP + 1), ((gVol[v].unit + (gVol[v].blocks / TRACK_BLOCKS)) - 1));
    }
    else
    {
        strcpy(pathP, "microtape:");
        pP = putNumber((pathP + 10), gVol[v].unit);
    }
    *pP = '\0';
    return (int)(pP - pathP);
#else
    strcpy(pathP, "ufs:");
    return 4;
#endif
#endif
}

// A name no file of the temporaries' place has, into sP, or into a name
// of the library's when sP is NULL; errno is left as it was.
// Returns the name, or NULL when there is no place for temporaries, it
// cannot be read, or all TMP_MAX names are taken.
char *
tmpnam(char *sP)
{
char *pP;
int saved;
int tries;
int len;
int fd;
int n;
int i;
#ifdef __C1_DEV_UFS
int sep;
#endif

    if( !sP )
    {
        sP = gTmpName;
    }
    len = tmpDir(sP);
    if( len < 0 )
    {
        return NULL;
    }
    // The name is PATH:TMPnnnn on a volume, PATH/TMPnnnn in a host
    // directory, and PATHTMPnnnn when PATH ends in ':' or '/'.
#ifdef __C1_DEV_UFS
    // the separator, 0 for none; a path is never empty
    sep = sP[(len - 1)];
    if( (sep == ':') || (sep == '/') )
    {
        sep = 0;
    }
    else
    {
        sep = ( ufsPath(sP)?'/':':' );
    }
#endif
    saved = errno;
    for( tries = 0; tries < TMP_MAX; tries++ )
    {
        n = gTmpNext;
        gTmpNext = ((gTmpNext + 1) % TMP_MAX);
        pP = (sP + len);
#ifdef __C1_DEV_UFS
        // pP[0] the separator, or the path's last char when there is none,
        // so the digits are at pP[4] on, as after ":TMP"
        if( sep )
        {
            *pP = sep;
        }
        else
        {
            pP--;
        }
        strcpy((pP + 1), "TMP");
#else
        strcpy(pP, ":TMP");
#endif
        for( i = (TMP_DIGITS - 1); i >= 0; i-- )
        {
            pP[4 + i] = ('0' + (n % 10));
            n = (n / 10);
        }
        pP[4 + TMP_DIGITS] = '\0';
        fd = __c1_open(sP, O_RDONLY, NULL);
        if( fd >= 0 )
        {
            close(fd);
            continue;
        }
        if( errno != ENOENT )
        {
            errno = saved;
            return NULL;
        }
        errno = saved;
        return sP;
    }
    errno = saved;
    return NULL;
}

#ifdef __C1_DEV_FS
// Mark fd, a file tmpfile has just made, to be deleted at its close.
void
__c1_fdtemp(int fd)
{
    gDesc[fd].flags = (gDesc[fd].flags | DF_TEMP);
}
#endif
#else
// With no file system there is no file to delete.
// Returns -1 with errno ENODEV.
int
remove(const char *nameP)
{
    errno = ENODEV;
    return -1;
}

// With no file system there is no file to rename.
// Returns -1 with errno ENODEV.
int
rename(const char *oldP, const char *newP)
{
    errno = ENODEV;
    return -1;
}

// With no file system there is no volume for temporaries.
// Returns NULL.
char *
tmpnam(char *sP)
{
    return NULL;
}
#endif
