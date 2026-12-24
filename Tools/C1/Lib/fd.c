// fd.c - c1's descriptors, FOPEN_MAX of them.
// Descriptors 0, 1 and 2 are the current console.
// In a program with #pragma console(none), under __C1_NO_CONSOLE, they are
// not open, and neither "dcs" nor "dcs:2030", the console's line, opens.
// The rest are opened by name on the drivers the program's #pragma device
// names.
// Each driver is compiled only when named, since devices.c gives the
// library __C1_DEV_<NAME>.
// A driver not named is never reached, and open of its name fails with
// ENODEV.
// The drivers' IOTs are run-time functions in am1 (devio.am1, dcs.am1).
//
// The console's descriptors keep the console's behavior.
// A read is getchar's edited line, a write is putchar, and closing them
// does nothing.
// The typewriter ("tty") reads each key unedited and prints through the
// console's FIODEC table, sharing its case shift.
// The punch ("ptp") takes every char as a frame.
// The reader ("ptr") gives every frame as a char, skipping blank frames in
// text mode.
// It reads the end of the tape once no frame has come for DC_TIMEOUT
// milliseconds after the first.
// A DCS2 stream ("dcs:PORT") is a server channel, the lowest free from 1
// up, opened after one reset of DCS2 a program.
// "dcs" and "dcs:2030" are the console's line 0, sharing its state with
// putchar and getchar.
// A channel keeps the console line's states, closed, listening, connected
// and lost.
// A lost caller reads as the end of the input, and writes fail with EPIPE
// until devctl(fd, DC_WAIT, 0).
// Reading a channel takes it by roc, so the scanner's choice never matters.
// A DCS2 stream in text mode, opened by fopen without "b", reads a line's
// end as '\n', however the caller sends it.
// '\n' is written as it is, and DCS2's telnet mode sends it as CR LF.
// A CR written alone goes as CR NUL.
//
// The raw drum ("drum", "drum:F-L") and the raw microtape ("microtape:U")
// bypass the file system.
// They have no directory, no blocks on the drum and no buffer.
// The words move straight between the device and the program's array, two
// chars a word.
// A count or a position in chars that is odd, or a buffer at an odd byte
// address, is refused (EINVAL).
// A tape moves only whole blocks of 0400 words, so on a tape a count that
// is not whole blocks, or a position not at a block's start, is refused
// too.
// A position is kept as a block of 0400 words and a word within it, since
// a drum of 131072 words or a tape of 147456 has more words than an int
// counts.
// devctl's DC_SEEKBLOCK reaches any block, and lseek, whose off_t is a
// long, reaches any char.
// The range's word w of its track k is drum track F + k's word w.
// The drum driver refuses tracks holding the program's overlays (EACCES),
// read from am1's table at run time.
//
// The IBM 1301 disk ("disk:M" for module M entire, "disk:M:F-L" for its
// tracks F to L) is a raw device too, with positions in chars, two a word.
// Its tracks move whole through one track buffer, and whole records move
// straight to the program's array.
// Its section below says how.
//
// Files on a volume ("drum:F-L:NAME", "drum:F:NAME", "microtape:U:NAME",
// and the disk's "disk:M:F-L:NAME" and "disk:M:F:NAME") go through the file
// system's library, Am1Includes' FILESYSTEM, named by #pragma device(fs).
// c1 places that library outside bank 0.
// Their section below says how.
//
// The line printer ("lpt", "lpt:PATH") is write only, one descriptor at a
// time.
// A line of up to 120 chars is gathered in the printer's buffer and
// printed at '\n'.
// Its section below says how.
//
// A file of the Linux host ("ufs:PATH", or with #pragma device(ufs) any
// name that is no device's) goes through IOT 40.
// Its reads are buffered, and its writes too under
// #pragma device(ufs(buffered)).
// Under O_BINARY it holds PDP-1 words.
// Its section below says how.
//
// fgetc and fgets take a host or volume file's chars straight from its
// buffer through a read window.
// fputc and fputs put them there through a write window.
// Their section below says how.
//
// Every descriptor the program opened is closed at each of its ends, since
// the start-up code and __fault call __c1_closeall.
//
// 06-Dec-2026 claude - comments cleaned for the release.
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.
// 18-Dec-2026 claude - __c1_fdputs laid out to the standard.
// 23-Dec-2026 claude - the raw drum's and tape's seek works in ints, so it links no long.am1.
// 23-Dec-2026 claude - #pragma console(none), under __C1_NO_CONSOLE.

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
#if defined(C1_ANY_DCS) && !defined(__C1_NO_CONSOLE)
#define C1_LINE0 1          // the console's line can be a stream
#endif
#if defined(__C1_DEV_DRUM) || defined(__C1_DEV_MICROTAPE)
#define C1_ANY_RAW 1
#endif
#if defined(C1_ANY_RAW) || defined(__C1_DEV_DISK)
#define C1_ANY_POS 1        // a raw device's position in a descriptor
#endif
#if defined(__C1_DEV_UFS) || defined(__C1_DEV_FS)
#define C1_FAST 1           // the read window, for a buffered file
#endif
#if defined(__C1_DEV_FS) || defined(__C1_UFS_WBUF)
#define C1_WFAST 1          // the write window, for a file whose writes
                            // are buffered
#endif
#if defined(C1_WFAST) || defined(__C1_DEV_DISK)
#define C1_FLUSH 1          // fflush reaches a file's buffer or the disk's
                            // track
#endif
#if defined(__C1_DEV_DISK) && defined(__C1_DEV_FS)
#define C1_DKFS 1           // the file system on the disk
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
#define DRV_DISK 11

// A descriptor's DF_ flags, next to the O_ flags it was opened with.
#define DF_DIRTY 04         // A file's block buffer holds unwritten chars.
                            // A host file's buffer holds chars written and
                            // not yet sent.
#define DF_NEW 010          // a file made by this open, trimmed at close
#define DF_SCRATCH 020      // A file written under a scratch name.
                            // It is renamed over the file it replaces at
                            // close.
#define DF_ODDKNOWN 040     // a text file whose last word is known to hold
                            // one char or two
#define DF_TEMP 0400        // a tmpfile file, deleted at close
#define DF_SEEN 010000      // the reader has given a frame
#define DF_CR 040000        // In DCS2 text mode, the last char read was a
                            // CR.
                            // It is O_BINARY's bit, which the open reads
                            // from its flags and does not keep.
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

#ifdef __C1_DEV_DISK
// The IBM 1301's geometry, devio.am1's __c1_dkio's ops, the 7631's order
// codes and the sense's character 3 bits.
// Docs/UsingIBM1301Disk.md and Am1Includes' IBM1301/ibm1301defs.ah
// describe them.
#define DK_MODULES 10
#define DK_TRACKS 10000
#define DK_BUFW 936         // the largest six-bit track's DVTA, one record of
                            // 2800 chars and its address
#define DK_ADDRW 2          // a record address's words, its six chars
#define DK_TRIES 2000       // DSEKs refused while an access left moving by
                            // an earlier program comes to rest.
                            // Each takes about 0.4 ms, against a seek's
                            // 180 ms at most.
#define DK_FMTW 957         // The largest six-bit format record.
                            // It holds 31 chars and 2838 of records, padded
                            // to whole words.
#define DK_CYLS 250
#define DK_HEADS 40         // a cylinder's tracks
#define DK_CAP 2838         // A six-bit track's 2840 positions less HA2's 2.
                            // A record costs its chars and 38, for its
                            // address, the gaps and the areas' 4 each.
#define DK_RESET 0
#define DK_READ 1
#define DK_WRITE 2
#define DK_CHECK 3          // a write with no seek, for DWRC
#define DK_DSEK 01000
#define DK_DVSR 01002
#define DK_DWRF 01003
#define DK_DVTN 01004
#define DK_DWRC 01006
#define DK_DVTA 01010
#define DK_INVC 04          // the sense's character 1, invalid code
#define DK_INOP 020         // its character 3, access inoperative
#define DK_NRDY 04          // and access not ready, still moving
#endif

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
#define FS_HBLKS 7          // a handle's word holding the volume's blocks
#define FS_FILEW 012
#define FS_FALLOC 3         // the blocks allocated
#define FS_FLEN 4           // the length in words
#define FS_FPOS 5           // the position in words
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

// At -O alone, since each costs words.
#ifdef __C1_OPT_SPEED
#define C1_FSPOS 1          // the file system's seek skipped where its
                            // position is already the one wanted
#define C1_WHOLEBLK 1       // a binary file's whole block moved straight
                            // between the file and the program's array
#endif
#endif

#ifdef C1_DKFS
// The disk's two calls, its mount and format (devio.am1's C1_FSDISK), and
// the directory header's words a disk:M:F:NAME open reads for the volume's
// tracks.
#define FC_DKMOUNT 15
#define FC_DKFORMAT 16
#define FS_HBUF 0410        // a handle's block buffer
#define FS_DIRBLK 1         // the directory, and its copy
#define FS_DIRBLK2 2
#define FS_DMAGIC 0         // the directory header's magic,
#define FS_DVER 1           // its version,
#define FS_DBLKS 3          // the volume's blocks,
#define FS_DDEV 4           // the block layer's first track and tracks
#define FS_MAGIC 0556446U  // unsigned, since it has the sign bit
#define FS_VERSION 1
#define DK_VOLMAX 15844     // the most blocks a volume can use, 31 files of
                            // 0777 and the three before them
#define DK_RUNBLKS 0177     // the blocks a dkMove call takes, its chars
                            // within an int
#endif

#ifdef __C1_DEV_LPT
// The printer's type, 62 or 64, which #pragma device's lpt or lpt(64)
// gives.
#define LPT_TYPE __C1_DEV_LPT

// The printers' IOTs, as the device and pulse bits __c1_iot takes.
// Docs/UsingTheType62LinePrinter.md and UsingTheType64LinePrinter.md
// describe them.
// LPT_WAIT is the IOT's wait, and a spacing format goes in 0700.
// The two printers give the same codes different meanings, and only lpf
// and lpm are common to both.
#define LPT_WAIT 010000
#define LPT_PRL 0045        // Type 62, prints and sets the position to 0
#define LPT_FLB 01045       // Type 62, loads the chars in IO
#define LPT_SLP 02045       // Type 62, writes the line, spacing by a format
#define LPT_LPB 0045        // Type 64, loads the chars in IO
#define LPT_PAS 01045       // Type 64, prints and spaces by a format
#define LPT_LPC 02045       // Type 64, clears the buffer
#define LPT_LPF 03045       // both, sets the host file from IO, a name's
                            // word or 0
#define LPT_LPM 03145       // both, sets the mode from IO's LM_ bits
#define LM_ASCII 1          // ASCII chars, two a word, else FIODEC, three
#define LM_CLOSE 2          // closes the host file, resets the line count
                            // and the FIODEC shift
// The spacing formats, as each printer's default spacing tape has them.
// A line on the Type 62 is format 0, and on the Type 64 format 1, since
// the Type 64's format 0 is overstrike.
// A form feed is format 7 on both.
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
#define LP_UPPER 010        // in FIODEC, the last shift was upper case

#define FIO_STOP 013
#define FIO_LOWER 072
#define FIO_UPPER 074
#define FIO_CR 077
#endif

typedef struct Desc
{
    int drv;                // DRV_, 0 when free
    unsigned flags;         // the O_ flags, and the DF_ flags
    int unit;               // DCS2, the channel.
                            // The printer, the FIODEC codes not yet loaded.
                            // A host file, the host's descriptor.
                            // The disk, the module.
    int state;              // DCS2, the state, for a channel past 0.
                            // The printer, how many codes unit holds.
                            // A host file, the chars its buffer holds,
                            // read ahead, or written under DF_DIRTY.
    int arg;                // DCS2, the port.
                            // The reader, its wait in ms.
                            // The printer, the column.
                            // A host file, its buffer's next char.
                            // The disk, the range's first track.
    int mode;               // DCS2, the DM_ mode.
                            // The printer, the LP_ mode.
                            // A host file, its buffer's number.
                            // A volume file, its slot.
#ifdef C1_ANY_POS
    int blk;                // Raw, the position's block.
                            // The disk, the position's track in the range.
    int wd;                 // raw, the position's word in that block or
                            // track
    int blocks;             // Raw, the blocks of the drum's tracks or the
                            // tape.
                            // The disk, the range's tracks.
    int status;             // raw, the last transfer's status, FS_ codes
#endif
#ifdef __C1_DEV_FS
    int vol;                // a file's volume, gVol's index
    int lenW;               // a file's length in words
    int odd;                // a text file's last word holds one char
    int bufBlk;             // the block a file's buffer holds, or -1
#endif
} Desc;

#ifdef __C1_DEV_FS
// A mounted volume, one per handle, with the device, its unit, its blocks
// and the files open on it.
// The unit is a drum volume's first track, a tape's drive, or a disk
// volume's module x 10000 plus its first track.
// A disk volume's blocks are its tracks.
// The handle is free when no file is open on it.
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
int __c1_dcs0held(void);
int __c1_drio(int write, int track, int addr, int count, int core);
int __c1_ovcount(void);
int __c1_ovtrack(int k);
int __c1_mtio(int write, int drive, int block, int count, int core);
int __c1_mtmount(int drive, int name);
int __c1_fscall(int fn, int *pbP);
int __c1_dkio(int op, unsigned *blkP, int count, int core);
int __c1_iot(int bits, int io);     // iot.c
#ifdef __C1_DEV_UFS
int __c1_iotac(int bits, int io, unsigned *acP);
#endif
#ifdef __C1_FREOPEN
int __c1_congetc(void);             // stdio.c's line editor
#endif
#ifdef __C1_TERMIOS
#include <termios.h>
extern struct termios __c1_tio;     // termios.c's console settings
int __c1_conread(char *bufP, int n);    // stdio.c's read in character mode
int __c1_conheld(void);                 // stdio.c's chars of a line left
#endif

static Desc gDesc[FOPEN_MAX];
static int gEnding;         // __c1_closeall has begun

#ifdef C1_FAST
static void winBack(int fd);
#endif

// Returns the open descriptor fd, or NULL with errno EBADF when fd is not
// one.
// The console's three are always open in a program that has one.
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
#ifndef __C1_NO_CONSOLE
    if( fd < 3 )
    {
        dP->drv = DRV_CONSOLE;
    }
#endif
    if( !dP->drv )
    {
        errno = EBADF;
        return NULL;
    }
    return dP;
}

// Returns nonzero when fd is an open descriptor, for termios.c, which tells
// the console's from the rest.
// Returns 0 with errno EBADF when fd is not one.
int
__c1_fdopen(int fd)
{
    return ( descOf(fd) != NULL );
}

#ifdef C1_ANY_DCS
// DCS2.

// Returns the channel's state.
// Line 0's state is the console's.
static int
dcsState(Desc *dP)
{
#ifdef C1_LINE0
    if( dP->unit == 0 )
    {
        return __c1_dcs0st();
    }
#endif
    return dP->state;
}

// Sets the channel's state.
static void
dcsSetState(Desc *dP, int state)
{
#ifdef C1_LINE0
    if( dP->unit == 0 )
    {
        __c1_dcs0set(state);
    }
    else
#endif
    {
        dP->state = state;
    }
}

// Drops a lost caller, listens again and marks the channel lost.
static void
dcsDrop(Desc *dP)
{
    __c1_dcsscb((SCB_BND | dP->unit));
    dcsSetState(dP, DS_LOST);
}

// Makes the channel ready, waiting for a caller when wait is set.
// Returns 0 with a caller connected, 1 when none has come and wait is not
// set, and -1 when the caller is lost.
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
#ifdef C1_LINE0
        if( state == DS_CLOSED )
        {
            // only line 0, closed by the console's end
            __c1_dcs0open();
            continue;
        }
#endif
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

// Reads one char from the channel, waiting for it when wait is set.
// Returns the char, G_EOF when the caller is lost, and G_WAIT when nothing
// has come and wait is not set.
static int
dcsGet(Desc *dP, int wait)
{
int ready;
int c;

    // On line 0 a char that a console write took and held while looking
    // for a ^C comes first.
#ifdef C1_LINE0
    if( dP->unit == 0 )
    {
        c = __c1_dcs0held();
        if( c >= 0 )
        {
            return c;
        }
    }
#endif
    for( ;; )
    {
        // A char already waiting on a connected channel is taken before
        // dcsReady acts on the closed or error bit, so what the caller sent
        // just before hanging up is read.
        // The channel is dropped only when nothing is waiting.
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

// Sends c on the channel, waiting for a caller and for room unless the
// descriptor is non-blocking.
// Returns 0, or -1 with errno EPIPE when the caller is lost, or EAGAIN.
// Notes:
// - A connected channel's char is sent immediately, and dcsReady's status
//   read is made only when the channel is not connected.
//   DCS2's send fails from the moment the status shows the caller lost, so
//   the loss is seen as soon either way.
// - Under _C1_CONTROL_DCSPUT_BLIND, a test control only, a connected
//   channel's failed send is ignored, so a lost caller is never seen.
static int
dcsPut(Desc *dP, int c)
{
int wait;
int ready;
int sent;
int check;

    wait = !(dP->flags & O_NONBLOCK);
    check = (dcsState(dP) != DS_CONN);
#ifdef _C1_CONTROL_DCSPUT_BLIND
    if( !check )
    {
        __c1_dcswr(dP->unit, c);
        return 0;
    }
#endif
    for( ;; )
    {
        if( check )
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
        }
        check = 1;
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

// Applies "dcs:PORT"'s fopen options to mode, "telnet", "notelnet",
// "echo", "noecho", "fiodec" and "ascii" separated by commas.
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

// Opens "dcs" or "dcs:PORT" on dP, restP being the text after "dcs".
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
#ifndef C1_LINE0
        // There is no console, so its line does not open.
        errno = ENODEV;
        return -1;
#else
        // the console's line 0, whose settings are the console's
        if( mode != DM_TELNET )
        {
            errno = EINVAL;
            return -1;
        }
        __c1_dcs0open();
        dP->unit = 0;
        return 0;
#endif
    }
#ifdef __C1_DEV_DCS
    // Finds the lowest channel from 1 that no other descriptor holds.
    // There are more channels than descriptors, so one is free.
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

// Closes the channel, draining a caller's output first, then clearing the
// channel, which hangs the caller up and stops the listening.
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

// Reopens the channel with a different mode or port, dropping any caller.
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

// Performs devctl on a DCS2 channel (<pdp1/devctl.h>).
// Returns the request's result, or -1 with errno set.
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

#ifdef C1_ANY_POS
// Reads a decimal number at *pP, no more than max, moving *pP past it.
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
#endif

#ifdef C1_ANY_RAW
// The raw drum and microtape.

#ifdef __C1_DEV_MICROTAPE
static char gMtName[MT_NAME_MAX + 1];   // a name copied to a word's start
#endif

#ifdef __C1_DEV_DRUM
// Returns nonzero when tracks first to last hold a track of one of the
// program's overlays, read from am1's table at run time.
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

// Opens "drum" or "drum:F-L" on dP for tracks F to L, restP being the text
// after "drum".
// Returns 0, or -1 with errno set.
// Notes:
// - "drum" alone opens every track.
//   For "drum:F-L:NAME" or "drum:F:NAME", a file that needs the file
//   system's driver, *filePP is set to NAME.
// - "drum:F:NAME" names a volume by its first track alone.
//   Its size is the one its directory records, unknown until volGet mounts
//   it, so dP->blocks is 0 and only track F is checked against the
//   overlays here, the rest after the mount.
// - A raw range needs its last track.
//   "drum:F" is refused, having no directory to give its size.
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
// Opens "microtape:U" on dP for drive U, 1 to 8, restP being the text
// after "microtape", and sets *filePP to NAME for "microtape:U:NAME".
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

// Returns the errno for a tape transfer's status.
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

// Moves n chars between bufP and the raw device at dP's position, reading
// when write is 0, and moves the position past them.
// Returns the chars moved, 0 for a read at the end, or -1 with errno set.
// Notes:
// - Fewer than n chars move only at the device's end or after a failed
//   drum transfer.
// - -1 means none moved, and a write at the end gives ENOSPC.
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
    // The drum takes a transfer for each track the run touches and each
    // bank its buffer crosses, since a transfer wraps within both.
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

// Seeks the raw device to offset chars from whence, as lseek does.
// Returns the new position in chars, or -1 with errno EINVAL for an odd
// offset or a position outside the device, leaving the position unchanged.
// Notes:
// - It works in blocks and words, each an int. Dividing or multiplying a
//   long, or comparing two, would link long.am1 into every program with a
//   raw device.
static off_t
rawSeek(Desc *dP, off_t offset, int whence)
{
long blocks;
int blk;
int wd;

    // Not offset & 1, since in ones' complement a negative even number's
    // low bit is set.
    // -2 is all ones but the last.
    if( (offset % 2) != 0 )
    {
        errno = EINVAL;
        return -1;
    }
    switch( whence )
    {
    case SEEK_SET:
        blk = 0;
        wd = 0;
        break;
    case SEEK_CUR:
        blk = dP->blk;
        wd = dP->wd;
        break;
    case SEEK_END:
        blk = dP->blocks;
        wd = 0;
        break;
    default:
        errno = EINVAL;
        return -1;
    }
    // No device has 4096 blocks, so an offset of that many or more is
    // outside any of them.
    // A smaller one fits an int with room for the sum below.
    // The shifted count always fits an int, since a long has 35 bits and a
    // sign.
    blocks = (offset >> 9);
    if( (int)(blocks >> 12) != 0 )
    {
        errno = EINVAL;
        return -1;
    }
    // In ones' complement >> and % both truncate toward 0, so a negative
    // offset gives blocks and words that are both 0 or less.
    // One carry or borrow is then enough.
    blk += (int)blocks;
    wd += (int)((offset % 512) >> 1);
    if( wd < 0 )
    {
        wd += BLOCK_WORDS;
        blk--;
    }
    else if( wd >= BLOCK_WORDS )
    {
        wd -= BLOCK_WORDS;
        blk++;
    }
    if( (blk < 0) || (blk > dP->blocks) || ((blk == dP->blocks) && (wd != 0)) )
    {
        errno = EINVAL;
        return -1;
    }
    dP->blk = blk;
    dP->wd = wd;
    return (((long)blk << 9) | (long)(wd << 1));
}

#ifdef __C1_DEV_FS
static int fsFormat(Desc *dP, int force);
#endif

// Performs devctl on a raw drum or tape (<pdp1/devctl.h>).
// Returns the request's result, or -1 with errno set.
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
        // Formatting belongs to the file system, #pragma device(fs).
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
        // mmt takes a packed name from a word's start, so the name is
        // copied there.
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

#ifdef __C1_DEV_DISK
// The IBM 1301 disk, raw.
//
// "disk:M" is module M, 0 to 9, entire.
// "disk:M:F-L" is its tracks F to L, 0 to 9999.
// A module not installed or set inoperative is refused at the open
// (ENXIO).
// Positions are in chars, two a word, as the raw drum's are.
// An odd count or position, or a buffer at an odd byte address, is
// EINVAL.
// A read at the range's end gives 0, and a write there ENOSPC.
// The range's track k is the module's track F + k.
// Word w of the range is track w / N's word w % N, N being the words of a
// track's records.
//
// The layout is any six-bit layout alike on every track of the module,
// with records of a whole number of words.
// It is found at the module's first open by one DVTA read of the range's
// first track, and kept until the program ends.
// Every DVTN read into the buffer then checks that the track moved N
// words.
// A track formatted otherwise, or eight-bit (format check), is EIO.
//
// One track buffer serves every disk descriptor and is written back, so
// two descriptors on one module see each other's writes.
// The buffer holds one track, moved whole by DVTN.
// It is written when another track is needed, at a close, at fflush, and
// so at every end of the program (__c1_closeall).
// A write of a whole track through the buffer skips the read.
// At -O a write that enters a track at its first word skips the read too.
// The reason is that the new track's DVTN read after the old track's
// write-back always misses the index, since a layout that fills the track
// leaves under 0.1 ms before the index, so the read costs two revolutions.
// A track taken that way and left partly written gets its other words
// before it is written back or read.
// They come from one DVTN read of the old track into a separate merge
// area, since the 1301 reads no part of a track but from its first record.
// A read or write of whole records into an area within one bank goes
// straight between the disk and the program's array.
// One or two records go by DVSR each.
// Three or more go by DVTN when they start at the track's first record,
// and for a write only when they are the entire track.
// A write that stops short of the track's end fills the rest of its record
// with 0, and what it does to the records after is not known.
// Anything else goes through the buffer.
// A direct read of the track the buffer holds takes the buffer's words.
// A direct write to that track writes the buffer first and drops it.
// Each command's waits poll the adapter by S_DEN (devio.am1's __c1_dkio),
// so ibm1301cks never matters.
//
// devctl gives the layout, a seek by record, a flush, the write check, the
// last unusual end's sense, and the format of whole cylinders.
// The format is refused unless the operator has set the key-lock.
// With the write check on, every write, the buffer's included, is followed
// by DWRC and the same words, and the disk is compared with them.
// That costs about a revolution more a write.

static unsigned gDkBuf[DK_FMTW];    // The track buffer, and a format's
                                    // record.
                                    // It is placed whole in one bank, as
                                    // every object under 04000 words is,
                                    // since the channel wraps within its
                                    // bank.
static unsigned gDkBlk[12];         // __c1_dkio's DSEK and prepare orders,
                                    // and the last unusual end's sense
static int gDkRecW[DK_MODULES];     // each module's record in words, 0
                                    // until its layout is found
static int gDkRecs[DK_MODULES];     // and its records a track
static int gDkHeld;                 // the buffer's track + 1, 0 for none
static int gDkHMod;                 // the buffer's module
static int gDkDirty;                // the buffer holds unwritten words
#ifdef __C1_OPT_SPEED
static unsigned gDkOld[DK_BUFW];    // A second area, the merge area to
                                    // begin with.
                                    // The two areas swap roles.
static unsigned *gDkTrkP = gDkBuf;  // the area holding the buffer's track
static unsigned *gDkMrgP = gDkOld;  // the merge area, the old track read
                                    // into it to complete one taken unread
static int gDkPart;                 // the buffer's track was taken unread
                                    // and is not yet written whole
static int gDkEnd;                  // the words of that track written from
                                    // its start
#define DK_TRACK gDkTrkP
#else
#define DK_TRACK gDkBuf
#endif
static int gDkOn;                   // the adapter has been reset this run
static int gDkCheck;                // every write is checked by DWRC

// Returns the words of a track on module mod.
static int
dkWords(int mod)
{
    return (gDkRecW[mod] * gDkRecs[mod]);
}

// Builds a ten-char order in six-bit mode at wP, four words.
// It holds op's two chars, the access 0, module mod, track's four digits
// and record rec's two.
static void
dkOrder(unsigned *wP, int op, int mod, int track, int rec)
{
    wP[0] = ((unsigned)op << 6);
    wP[1] = (((unsigned)mod << 12) | ((unsigned)(track / 1000) << 6) | (unsigned)((track / 100) % 10));
    wP[2] = (((unsigned)((track / 10) % 10) << 12) | ((unsigned)(track % 10) << 6) | (unsigned)(rec / 10));
    wP[3] = ((unsigned)(rec % 10) << 12);
}

// Builds record rec's address on track at wP, two words, as dsk1301 writes
// it, the track's four digits and rec's two.
static void
dkAddr(unsigned *wP, int track, int rec)
{
    wP[0] = (((unsigned)(track / 1000) << 12) | ((unsigned)((track / 100) % 10) << 6) | (unsigned)((track / 10) % 10));
    wP[1] = (((unsigned)(track % 10) << 12) | ((unsigned)(rec / 10) << 6) | (unsigned)(rec % 10));
}

// Returns nonzero when the two words at wP are record rec's address on
// track.
static int
dkIsAddr(const unsigned *wP, int track, int rec)
{
unsigned a[DK_ADDRW];

    dkAddr(a, track, rec);
    return ( (wP[0] == a[0]) && (wP[1] == a[1]) );
}

// Seeks module mod to track, gives order, a prepare-to-verify or format
// order, with record rec, 0 for a whole track, and moves count words.
// Returns the words moved, or -1 with errno set from the sense.
// Notes:
// - The words are read (op DK_READ) or written (DK_WRITE) at the word
//   address core.
// - errno is ENXIO for a module not installed or set inoperative, else
//   EIO, which includes a write check's difference or its words moved
//   differing from the write's.
// - With the write check on, a write is then checked by DWRC with the same
//   address and words.
// - A seek refused because the access is still moving from an earlier
//   program is given again.
static int
dkCmd(int op, int mod, int track, int order, int rec, int count, int core)
{
int tries;
int moved;
int checked;

    if( !gDkOn )
    {
        // Once a run, since a reset keeps the mode an earlier program left.
        if( __c1_dkio(DK_RESET, gDkBlk, 0, 0) < 0 )
        {
            errno = EIO;
            return -1;
        }
        gDkOn = 1;
    }
    // The second order's module and track are the seek's, whose record is
    // 0, so its words take the seek's and only the op and the record are
    // set.
    // The track's digits are divided out once a command.
    dkOrder(&gDkBlk[0], DK_DSEK, mod, track, 0);
    gDkBlk[4] = ((unsigned)order << 6);
    gDkBlk[5] = gDkBlk[1];
    gDkBlk[6] = (gDkBlk[2] | (unsigned)(rec / 10));
    gDkBlk[7] = ((unsigned)(rec % 10) << 12);
    for( tries = 0; tries < DK_TRIES; tries++ )
    {
        moved = __c1_dkio(op, gDkBlk, count, core);
        if( (moved >= 0) && (op == DK_WRITE) && gDkCheck )
        {
            // DWRC comes straight after the write with no seek between,
            // since any other order cancels the write it checks.
            // Its module, track and record are the write's.
            gDkBlk[4] = ((unsigned)DK_DWRC << 6);
            checked = __c1_dkio(DK_CHECK, gDkBlk, count, core);
            if( checked != moved )
            {
                errno = EIO;
                return -1;
            }
        }
        if( moved >= 0 )
        {
            return moved;
        }
        // The sense's character 3, the exceptional conditions, is the
        // first of its second word.
        if( ((gDkBlk[9] >> 12) & DK_NRDY) == 0 )
        {
            break;
        }
    }
    errno = ( (((gDkBlk[9] >> 12) & DK_INOP) != 0)?ENXIO:EIO );
    return -1;
}

// Performs dkCmd's transfer, which must move count words exactly.
// Returns 0, or -1 with errno set, EIO for a count that differs.
static int
dkExact(int op, int mod, int track, int order, int rec, int count, int core)
{
int moved;

    moved = dkCmd(op, mod, track, order, rec, count, core);
    if( moved < 0 )
    {
        return -1;
    }
    if( moved != count )
    {
        errno = EIO;
        return -1;
    }
    return 0;
}

#ifdef __C1_OPT_SPEED
// Completes the buffer's track, taken unread, by reading the old track
// into the merge area and copying its words past those written.
// Returns 0, or -1 with errno set, the track then dropped from the buffer.
// Notes:
// - The read also checks that the old track moves the layout's words.
// - With back nonzero, a write-back comes straight after, so the shorter
//   part is copied instead.
//   When the written words are fewer, they go into the merge area and the
//   two areas swap roles.
// - The write-back waits for the index after the read's end.
//   A copy of over about 550 words, at 57 us a word at -O, outlasts that
//   wait and costs a revolution more.
static int
dkFill(int back)
{
unsigned *swapP;
int n;

    gDkPart = 0;
    n = dkCmd(DK_READ, gDkHMod, (gDkHeld - 1), DK_DVTN, 0, DK_BUFW, (int)gDkMrgP);
    if( n != dkWords(gDkHMod) )
    {
        if( n >= 0 )
        {
            errno = EIO;
        }
        gDkHeld = 0;
        gDkDirty = 0;
        return -1;
    }
    if( back && (gDkEnd < (n - gDkEnd)) )
    {
        memcpy((char *)gDkMrgP, (char *)gDkTrkP, (gDkEnd * 2));
        swapP = gDkTrkP;
        gDkTrkP = gDkMrgP;
        gDkMrgP = swapP;
        return 0;
    }
    memcpy((char *)&gDkTrkP[gDkEnd], (char *)&gDkMrgP[gDkEnd], ((n - gDkEnd) * 2));
    return 0;
}
#endif

// Writes the buffer's track back when it holds unwritten words.
// Returns 0, or -1 with errno set, the track then dropped from the buffer.
static int
dkFlush(void)
{
    if( !gDkDirty )
    {
        return 0;
    }
#ifdef __C1_OPT_SPEED
    if( gDkPart && (dkFill(1) < 0) )
    {
        return -1;
    }
#endif
    gDkDirty = 0;
    if( dkExact(DK_WRITE, gDkHMod, (gDkHeld - 1), DK_DVTN, 0, dkWords(gDkHMod), (int)DK_TRACK) < 0 )
    {
        gDkHeld = 0;
        return -1;
    }
    return 0;
}

// Finds module mod's layout from track's record addresses, by one DVTA
// read into the buffer.
// Returns 0, or -1 with errno set, EIO for no such layout.
// Notes:
// - The second record's address lies a record and its address past the
//   first.
//   Every record's address must lie where that length puts it, which a
//   record not a whole number of words never does.
static int
dkLayout(int mod, int track)
{
int n;
int step;
int k;

    if( dkFlush() < 0 )
    {
        return -1;
    }
    gDkHeld = 0;
    n = dkCmd(DK_READ, mod, track, DK_DVTA, 0, DK_BUFW, (int)gDkBuf);
    if( n < 0 )
    {
        return -1;
    }
    for( step = (DK_ADDRW + 1); step <= n; step++ )
    {
        // A step short of n must find record 2's address.
        // A step of n itself is a track of one record.
        if( (step < n) && (((step + DK_ADDRW) > n) || !dkIsAddr(&gDkBuf[step], track, 2)) )
        {
            continue;
        }
        if( (n % step) != 0 )
        {
            continue;
        }
        for( k = 0; k < n; k += step )
        {
            if( !dkIsAddr(&gDkBuf[k], track, ((k / step) + 1)) )
            {
                break;
            }
        }
        if( k >= n )
        {
            gDkRecW[mod] = (step - DK_ADDRW);
            gDkRecs[mod] = (n / step);
            return 0;
        }
    }
    errno = EIO;
    return -1;
}

// Ensures dP's module has its layout, finding it again from the range's
// first track when it has none.
// Returns 0, or -1 with errno set.
static int
dkReady(Desc *dP)
{
    if( gDkRecW[dP->unit] )
    {
        return 0;
    }
    return dkLayout(dP->unit, dP->arg);
}

// Makes the buffer hold module mod's track, read by DVTN unless fill is 0,
// writing back the track it held.
// Returns 0, or -1 with errno set, EIO for a track not of the layout.
// Notes:
// - fill is 0 for a whole track about to be written over, or at -O for one
//   about to be written from its first word, and the track is then taken
//   unread.
static int
dkLoad(int mod, int track, int fill)
{
int n;

    if( (gDkHeld == (track + 1)) && (gDkHMod == mod) )
    {
        return 0;
    }
    if( dkFlush() < 0 )
    {
        return -1;
    }
    gDkHeld = 0;
#ifdef __C1_OPT_SPEED
    gDkPart = !fill;
    gDkEnd = 0;
#endif
    if( fill )
    {
        n = dkCmd(DK_READ, mod, track, DK_DVTN, 0, DK_BUFW, (int)DK_TRACK);
        if( n < 0 )
        {
            return -1;
        }
        if( n != dkWords(mod) )
        {
            errno = EIO;
            return -1;
        }
    }
    gDkHeld = (track + 1);
    gDkHMod = mod;
    return 0;
}

// Moves m words of whole records between pP and dP's track straight by the
// channel, when pP's area does not cross a bank's end.
// Returns 1 when moved, 0 when the move belongs to the buffer, or -1.
// Notes:
// - pP is word-aligned.
//   The channel wraps within its bank, so an area that crosses a bank's
//   end goes through the buffer.
// - -1 comes with errno set.
static int
dkDirect(Desc *dP, int write, int m, char *pP)
{
int recW;
int track;
int at;
int first;
int count;
int k;

    // Each % straight after its /, so the divide's remainder serves it.
    recW = gDkRecW[dP->unit];
    at = ((int)pP >> 1);
    first = (dP->wd / recW);
    if( (dP->wd % recW) != 0 )
    {
        return 0;
    }
    count = (m / recW);
    if( ((m % recW) != 0) || (((at & 07777) + m) > 010000) )
    {
        return 0;
    }
    track = (dP->arg + dP->blk);
    if( (count >= 3) && ((dP->wd != 0) || (write && (count != gDkRecs[dP->unit]))) )
    {
        return 0;
    }
    if( (gDkHeld == (track + 1)) && (gDkHMod == dP->unit) )
    {
        if( !write )
        {
            return 0;
        }
        if( dkFlush() < 0 )
        {
            return -1;
        }
        gDkHeld = 0;
    }
    if( count >= 3 )
    {
        return ( (dkExact((write?DK_WRITE:DK_READ), dP->unit, track, DK_DVTN, 0, m, at) < 0)?-1:1 );
    }
    for( k = 0; k < count; k++ )
    {
        if( dkExact((write?DK_WRITE:DK_READ), dP->unit, track, DK_DVSR, ((first + k) + 1), recW, (at + (k * recW))) < 0 )
        {
            return -1;
        }
    }
    return 1;
}

// Moves n chars between bufP and dP's range at its position, a track's run
// at a time, reading when write is 0, and moves the position past them.
// Returns the chars moved, 0 for a read at the end, or -1 with errno set.
// Notes:
// - Each run moves straight or through the buffer.
// - Fewer than n chars move only at the range's end or after a failed
//   transfer.
// - -1 means none moved, and a write at the end gives ENOSPC.
static int
dkMove(Desc *dP, char *bufP, int n, int write)
{
int left;
int tracks;
int perT;
int words;
int done;
int m;
int r;

    if( (n < 0) || (n & 1) || ((int)bufP & 1) )
    {
        errno = EINVAL;
        return -1;
    }
    if( dkReady(dP) < 0 )
    {
        return -1;
    }
    perT = dkWords(dP->unit);
    words = (n >> 1);
    // The range's words left, a long's worth on a big range, are needed
    // only when they may be fewer than the words wanted.
    // With more than words / perT + 1 tracks left they are not.
    // With no more, they are at most words + perT, which an int holds, so
    // no long is used.
    tracks = (dP->blocks - dP->blk);
    if( tracks <= ((words / perT) + 1) )
    {
        left = ((tracks * perT) - dP->wd);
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
    done = 0;
    while( done < words )
    {
        m = (words - done);
        if( m > (perT - dP->wd) )
        {
            m = (perT - dP->wd);
        }
        r = dkDirect(dP, write, m, (bufP + (done * 2)));
        if( r == 0 )
        {
#ifdef __C1_OPT_SPEED
            r = dkLoad(dP->unit, (dP->arg + dP->blk), !(write && (dP->wd == 0)));
            // A track taken unread holds only the words written from its
            // start.
            // A read past them, or a write leaving a gap after them, needs
            // the rest first.
            if( (r == 0) && gDkPart && ((write?dP->wd:(dP->wd + m)) > gDkEnd) && (dkFill(0) < 0) )
            {
                r = -1;
            }
#else
            r = dkLoad(dP->unit, (dP->arg + dP->blk), !(write && (dP->wd == 0) && (m == perT)));
#endif
            if( r == 0 )
            {
                if( write )
                {
                    memcpy((char *)&DK_TRACK[dP->wd], (bufP + (done * 2)), (m * 2));
                    gDkDirty = 1;
#ifdef __C1_OPT_SPEED
                    if( gDkPart && ((dP->wd + m) > gDkEnd) )
                    {
                        gDkEnd = (dP->wd + m);
                        gDkPart = (gDkEnd < perT);
                    }
#endif
                }
                else
                {
                    memcpy((bufP + (done * 2)), (char *)&DK_TRACK[dP->wd], (m * 2));
                }
            }
        }
        if( r < 0 )
        {
            if( done == 0 )
            {
                return -1;
            }
            break;
        }
        done += m;
        dP->wd += m;
        if( dP->wd == perT )
        {
            dP->blk++;
            dP->wd = 0;
        }
    }
    return (done * 2);
}

// Seeks dP's range to offset chars from whence, as lseek does.
// Returns the new position in chars, or -1 with errno EINVAL for an odd
// offset or a position outside the range, leaving the position unchanged.
static off_t
dkSeek(Desc *dP, off_t offset, int whence)
{
long q;
int perC;
int track;
int ch;

    if( dkReady(dP) < 0 )
    {
        return -1;
    }
    // The offset becomes tracks and chars by one long division, whose
    // remainder comes from the same call.
    // The rest is ints, since a track's chars and the range's tracks are
    // well within one.
    // A track's chars are even, so the offset is odd when the remainder is.
    // The offset's low bit is not used, since in ones' complement a
    // negative even number's low bit is set.
    perC = (dkWords(dP->unit) * 2);
    q = (offset / perC);
    ch = (int)(offset % perC);
    if( ((ch % 2) != 0) || (q < -DK_TRACKS) || (q > DK_TRACKS) )
    {
        errno = EINVAL;
        return -1;
    }
    track = (int)q;
    switch( whence )
    {
    case SEEK_SET:
        break;
    case SEEK_CUR:
        track += dP->blk;
        ch += (dP->wd * 2);
        break;
    case SEEK_END:
        track += dP->blocks;
        break;
    default:
        errno = EINVAL;
        return -1;
    }
    // The remainder has the offset's sign, and with the current word added
    // may pass a track.
    if( ch < 0 )
    {
        ch += perC;
        track--;
    }
    else if( ch >= perC )
    {
        ch -= perC;
        track++;
    }
    if( (track < 0) || (track > dP->blocks) || ((track == dP->blocks) && (ch != 0)) )
    {
        errno = EINVAL;
        return -1;
    }
    dP->blk = track;
    dP->wd = (ch / 2);
    if( whence == SEEK_SET )
    {
        return offset;
    }
    return (((long)track * perC) + ch);
}

// Opens "disk:M" or "disk:M:F-L" on dP, restP being the text after "disk",
// and finds the module's layout unless an earlier open has.
// Returns 0, or -1 with errno set.
// Notes:
// - errno is EINVAL for a malformed name, ENXIO for a module or tracks out
//   of range or a module not installed, and ENODEV for a file's name
//   without the file system.
// - With the file system (C1_DKFS), *filePP is set to NAME for
//   "disk:M:F-L:NAME" or "disk:M:F:NAME".
//   NAME is a file on the volume of those tracks, or of first track F at
//   the size its directory records, so dP->blocks is 0 for it until the
//   volume is mounted.
// - "disk:M:F" alone is refused, as "drum:F" is.
static int
#ifdef C1_DKFS
dkOpen(Desc *dP, const char *restP, const char **filePP)
#else
dkOpen(Desc *dP, const char *restP)
#endif
{
int mod;
int first;
int last;
int own;

    if( *restP != ':' )
    {
        errno = EINVAL;
        return -1;
    }
    restP++;
    mod = decimal(&restP, 999);
    if( mod < 0 )
    {
        errno = EINVAL;
        return -1;
    }
    first = 0;
    last = (DK_TRACKS - 1);
    own = 0;
    if( *restP == ':' )
    {
        restP++;
        first = decimal(&restP, 99999);
        if( first < 0 )
        {
            errno = EINVAL;
            return -1;
        }
        if( *restP == '-' )
        {
            restP++;
            last = decimal(&restP, 99999);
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
#ifdef C1_DKFS
            *filePP = (restP + 1);
#else
            // A file needs the file system, #pragma device(disk, fs).
            errno = ENODEV;
            return -1;
#endif
        }
        else if( *restP )
        {
            errno = EINVAL;
            return -1;
        }
    }
    else if( *restP )
    {
        errno = EINVAL;
        return -1;
    }
    if( (mod >= DK_MODULES) || (first > last) || (last >= DK_TRACKS) )
    {
        errno = ENXIO;
        return -1;
    }
    dP->unit = mod;
    dP->arg = first;
    dP->blocks = ( own?0:((last - first) + 1) );
    return dkReady(dP);
}

// Puts n chars c, values 1 to 4, into the format record in the buffer,
// zeroed first, from char pos, three chars a word from its high end.
// Returns the position of the char after them.
static int
dkPut(int pos, int c, int n)
{
unsigned *wP;
int k;

    wP = &gDkBuf[pos / 3];
    k = (pos % 3);
    pos += n;
    for( ; n > 0; n-- )
    {
        if( k == 0 )
        {
            *wP |= ((unsigned)c << 12);
            k = 1;
        }
        else if( k == 1 )
        {
            *wP |= ((unsigned)c << 6);
            k = 2;
        }
        else
        {
            *wP |= (unsigned)c;
            wP++;
            k = 0;
        }
    }
    return pos;
}

// Makes in the buffer the six-bit format record for recs records of recW
// words a track, as Docs/UsingIBM1301Disk.md gives it.
// Returns the record's words.
// Notes:
// - The record holds the track identification area, HA2's area of 2 chars,
//   then each record's X gap, address area of 6 chars, Y gap and record
//   area, then gap 3.
//   A one is a 1 and a zero a 2.
//   Each area is 4 chars longer than what it holds.
static int
dkFmtRecord(int recW, int recs)
{
int words;
int pos;
int r;

    words = ((31 + (recs * ((3 * recW) + 38)) + 2) / 3);
    memset((char *)gDkBuf, 0, (words * 2));
    pos = dkPut(0, 4, 3);
    pos = dkPut(pos, 3, 9);
    pos = dkPut(pos, 4, 1);
    pos = dkPut(pos, 3, 10);
    pos = dkPut(pos, 4, 1);
    pos = dkPut(pos, 1, (2 + 4));
    for( r = 0; r < recs; r++ )
    {
        pos = dkPut(pos, 2, 12);
        pos = dkPut(pos, 1, ((3 * DK_ADDRW) + 4));
        pos = dkPut(pos, 2, 1);
        pos = dkPut(pos, 1, 10);
        pos = dkPut(pos, 2, 1);
        pos = dkPut(pos, 1, ((3 * recW) + 4));
    }
    dkPut(pos, 2, 1);
    return words;
}

// Formats cylinders fP->first to fP->last of dP's module, by DWRF and then
// DVTA, every record address as dsk1301 writes it and every record 0.
// Returns 0, or -1 with errno set.
// Notes:
// - errno is EINVAL for a layout or cylinders refused, else as dkCmd sets
//   it.
//   It is EACCES with nothing written when the key-lock is off, which the
//   7631 reports as an invalid code.
// - The cylinders must lie whole in dP's range, and the records must be
//   whole words and fit a six-bit track.
// - The buffer's track is written back first.
//   The module's layout is found again at its next transfer.
static int
dkFormat(Desc *dP, const struct dk_format *fP)
{
int mod;
int recW;
int recs;
int cyl;
int h;
int r;
int track;
int n;

    mod = dP->unit;
    recW = fP->recwords;
    recs = fP->records;
    if( (fP->first < 0) || (fP->first > fP->last) || (fP->last >= DK_CYLS)
        || ((fP->first * DK_HEADS) < dP->arg)
        || (((fP->last * DK_HEADS) + DK_HEADS) > (dP->arg + dP->blocks))
        || (recW < 1) || (recW > ((DK_CAP - 38) / 3))
        || (recs < 1) || (recs > (DK_CAP / ((3 * recW) + 38))) )
    {
        errno = EINVAL;
        return -1;
    }
    if( dkFlush() < 0 )
    {
        return -1;
    }
    gDkHeld = 0;
    n = (recs * (recW + DK_ADDRW));
    for( cyl = fP->first; cyl <= fP->last; cyl++ )
    {
        // The count the format write moves is not checked, since the words
        // after gap 3 are not the record's.
        if( dkCmd(DK_WRITE, mod, (cyl * DK_HEADS), DK_DWRF, 0, dkFmtRecord(recW, recs), (int)gDkBuf) < 0 )
        {
            if( (cyl == fP->first) && ((((gDkBlk[8] >> 6) & 077) & DK_INVC) != 0) )
            {
                errno = EACCES;
                return -1;
            }
            break;
        }
        gDkRecW[mod] = 0;
        memset((char *)gDkBuf, 0, (n * 2));
        for( h = 0; h < DK_HEADS; h++ )
        {
            track = ((cyl * DK_HEADS) + h);
            for( r = 0; r < recs; r++ )
            {
                dkAddr(&gDkBuf[(r * (recW + DK_ADDRW))], track, (r + 1));
            }
            if( dkExact(DK_WRITE, mod, track, DK_DVTA, 0, n, (int)gDkBuf) < 0 )
            {
                break;
            }
        }
        if( h < DK_HEADS )
        {
            break;
        }
    }
    gDkRecW[mod] = 0;
    return ( (cyl <= fP->last)?-1:0 );
}

#ifdef C1_DKFS
static int dkFsFormat(Desc *dP, int force);
#endif

// Performs devctl on the disk (<pdp1/devctl.h>).
// Returns the request's result, or -1 with errno set.
static int
dkCtl(Desc *dP, int request, int arg)
{
struct dk_layout *lP;
char *sP;
int recs;
int k;

    switch( request )
    {
    case DC_DKLAYOUT:
        if( dkReady(dP) < 0 )
        {
            return -1;
        }
        lP = (struct dk_layout *)arg;
        lP->recwords = gDkRecW[dP->unit];
        lP->records = gDkRecs[dP->unit];
        lP->tracks = dP->blocks;
        return 0;
    case DC_SEEKBLOCK:
        // A block is a record.
        // The range's record j is track j / R's record j % R + 1, R being
        // the records a track.
        // The end is allowed.
        if( dkReady(dP) < 0 )
        {
            return -1;
        }
        recs = gDkRecs[dP->unit];
        if( (arg < 0) || ((long)arg > ((long)dP->blocks * recs)) )
        {
            break;
        }
        dP->blk = (arg / recs);
        dP->wd = ((arg % recs) * gDkRecW[dP->unit]);
        return 0;
    case DC_FLUSH:
        return dkFlush();
    case DC_DKWCHECK:
        gDkCheck = (arg != 0);
        return 0;
    case DC_DKSENSE:
        // the status word's ten chars, three a word from its high end
        sP = (char *)arg;
        for( k = 0; k < 10; k++ )
        {
            sP[k] = (char)((gDkBlk[(8 + (k / 3))] >> (6 * (2 - (k % 3)))) & 077);
        }
        return 0;
    case DC_DKFORMAT:
        return dkFormat(dP, (const struct dk_format *)arg);
#ifdef C1_DKFS
    case DC_FORMAT:
        return dkFsFormat(dP, arg);
#endif
    }
    errno = EINVAL;
    return -1;
}
#endif

#ifdef C1_FAST
// Copies n chars from sP to dP a word at a time, a word load and store
// where a char is two calls.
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

    // The word path needs a char to copy.
    // From an odd start with none, it would copy the char before it.
    if( n <= 0 )
    {
        return;
    }
    // An odd first char of dP goes alone.
    // Each whole word of dP is then copied when sP is in the same half,
    // else made of one word's low half and the next one's high half.
    // An odd last char goes alone.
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
#ifdef __C1_OPT_SPEED
        // Four words a pass at -O, as string.c's copyUp.
        // The words short of a multiple of four go first, one a pass.
        for( k = ((int)(wEndP - wP) & 3); k != 0; k-- )
        {
            *wP = *vP;
            wP++;
            vP++;
        }
        while( wP != wEndP )
        {
            *wP = *vP;
            wP++;
            vP++;
            *wP = *vP;
            wP++;
            vP++;
            *wP = *vP;
            wP++;
            vP++;
            *wP = *vP;
            wP++;
            vP++;
        }
#else
        while( wP != wEndP )
        {
            *wP = *vP;
            wP++;
            vP++;
        }
#endif
    }
    else if( wP != wEndP )
    {
        // sP is a word's low half, so each word of dP takes it and the
        // next word's high half, which is as far as the chars to copy reach.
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

#if defined(__C1_DEV_FS) && defined(__C1_OPT_SPEED)
// Changes each char from in the n chars at pP to the char to, converting a
// volume text file's line ends after moveChars has moved them as binary.
// Notes:
// - A word's two chars are tested together, where a char at a time is a
//   byte load and store.
//   It is compiled at -O alone, since it costs more words than the loops
//   it replaces.
// - Under _C1_CONTROL_LINEENDS_HIGH, a test control only, a whole word's
//   high half is left as it is.
static void
lineEnds(char *pP, int n, unsigned from, unsigned to)
{
unsigned *wP;
unsigned *wEndP;
unsigned hiFrom;
unsigned hiTo;
unsigned w;
char *endP;

    if( n <= 0 )
    {
        return;
    }
    // An odd first char alone, then each whole word, then an odd last char.
    endP = (pP + n);
    if( ((unsigned)pP & 1u) != 0 )
    {
        if( (unsigned)*pP == from )
        {
            *pP = (char)to;
        }
        pP++;
    }
    hiFrom = (from << 9);
    hiTo = (to << 9);
    wP = (unsigned *)pP;
    wEndP = (unsigned *)endP;
    while( wP != wEndP )
    {
        w = *wP;
#ifndef _C1_CONTROL_LINEENDS_HIGH
        if( (w & 0777000u) == hiFrom )
        {
            w = ((w & 0777u) | hiTo);
        }
#endif
        if( (w & 0777u) == from )
        {
            w = ((w & 0777000u) | to);
        }
        *wP = w;
        wP++;
    }
    pP = (char *)wP;
    if( (pP != endP) && ((unsigned)*pP == from) )
    {
        *pP = (char)to;
    }
}
#endif
#endif

#ifdef __C1_DEV_FS
// Files on a volume.
//
// A file is opened as "drum:F-L:NAME", "drum:F:NAME", "microtape:U:NAME",
// or on the disk "disk:M:F-L:NAME" and "disk:M:F:NAME".
// "drum:F:NAME" is the volume whose first track is F, at the size its
// directory records.
// The disk's volumes are described below.
// A volume is mounted at the first open of a file on it, into a free
// handle of the pool, and the handle is free again when the volume's last
// file closes.
// Each open file has a slot of a pool of FS_SLOTS, the number #pragma
// device's fs(N, F) gives.
// The slot is taken at the open, so an open with every slot in use fails
// with EMFILE.
// A slot is a file descriptor of the library's, a block buffer and a
// scratch name, outside bank 0 wherever c1 puts them.
// The file moves chars between the program and the buffer, which holds one
// block of the file.
// A block is read from the volume when the position first reaches it, and
// written back when the position leaves it or the file is closed.
// At -O a binary file's whole block, from a block's start into or out of a
// word-aligned array, goes straight between the array and the volume.
// For a write the buffer is written back first.
// A file's chars are two a word, as the library's text files are.
// In text mode '\n' is written as CR and CR read as '\n'.
// A zero in the last word's low half is not a char, since it ends a text
// file of an odd length.
// A position is a block and a char within it, since a file can hold more
// chars than an int counts.
//
// A file a write opens new, by "w", "a" or O_CREAT on a name not on the
// volume, gets the volume's largest gap, or "blocks=N" from fopen's
// options.
// It is trimmed to its actual length at close.
// "w" (O_TRUNC) on a file that exists writes a new file under a scratch
// name and renames it over the old one at close, so a halt leaves the old
// file whole.
// A write past a file's allocation fails with EFBIG.

static Vol gVol[FS_VOLS];
static int gFsHand[FS_VOLS * FS_HANDLEW];
static int gFsFile[FS_SLOTS * FS_FILEW];
static int gFsBuf[FS_SLOTS * BLOCK_WORDS];
static int gFsReal[FS_SLOTS * NAME_WORDS];  // the name a scratch file replaces
static int gFsName[2 * NAME_WORDS];         // names for a call, from a word's start
static int gPb[8];                          // __c1_fscall's parameter block

// Returns the errno for a file system's status.
// writing is set for a write, where FS_ERANGE is a write past the
// allocation.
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

// Calls the library with gPb as filled, keeping the status in dP when dP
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

// Returns a handle's word address.
static int
handleOf(int vol)
{
    return (int)&gFsHand[(vol * FS_HANDLEW)];
}

// Returns the word address of the library's file descriptor for
// descriptor fd.
static int
fileOf(int fd)
{
    return (int)&gFsFile[(gDesc[fd].mode * FS_FILEW)];
}

// Returns the block buffer of descriptor fd, as chars.
static char *
bufOf(int fd)
{
    return (char *)&gFsBuf[(gDesc[fd].mode * BLOCK_WORDS)];
}

// Finds a slot no open volume file holds.
// Returns its number, or -1 when all FS_SLOTS are held.
static int
fsSlotFree(void)
{
Desc *dP;
int s;

    // Walked by pointer, since an index costs a multiply for each field.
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

// Copies nameP to wordsP from the first word's start, as library names are.
// Returns the words' address, or -1 with errno EINVAL for an empty name or
// one longer than 9 chars.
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

// Builds the scratch name of slot s, "#C1TMPs", in gFsName.
// Returns its word address.
static int
fsScratch(int s)
{
int name;

    name = fsName(&gFsName[0], "#C1TMP0");
    ((char *)gFsName)[6] = ('0' + s);
    return name;
}

// Finds the volume of drv's unit and blocks, mounting it in a free handle
// when no file of it is open, and raises its count of open files.
// Returns the volume, or -1 with errno set, EMFILE or EACCES.
// Notes:
// - EACCES is for a volume holding an overlay's track.
// - A drum volume of blocks 0 ("drum:F:NAME") is the one at that first
//   track whatever its size.
//   One already mounted there is taken, else it is mounted at the size its
//   directory records, read back from the handle.
//   Only then are all its tracks known to check against the overlays.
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
        // The size the mount took from the directory.
        // A volume over an overlay's track is refused, its handle left
        // free as after a failed mount.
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

// Formats dP's drum tracks or tape as a volume, by force when force is set.
// Returns 0, or -1 with errno set, EBUSY while a file of the volume is
// open and EMFILE when no handle is free for it.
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

#ifdef C1_DKFS
// The disk's volumes.
//
// A volume is tracks F to L of module M, whatever their layout.
// Block b is chars b x 512 of the range, moved by dkMove through the one
// track buffer.
// So a raw descriptor and a volume on one module see each other's writes,
// and whole records go straight by the channel where dkMove can.
// A volume's blocks are the range's words / 256, at most DK_VOLMAX.
// Its handle's FS_HUNIT is M x 10000 + F.
// It is the one word the block routine takes from the handle besides
// FS_HBLKS, since the library reads blocks over the directory's device
// words while it formats and mounts.
// Those device words are F and the tracks, then two zeros.
// A mount refuses a directory whose F differs (devio.am1's C1_FSDISK).
// A volume's gVol unit is its FS_HUNIT, and its blocks are its tracks.
// Two volumes on one module whose tracks overlap are refused (EBUSY).

static Desc gDkVol;         // the block routine's place on the disk

// Moves count blocks from block blk of the volume whose FS_HUNIT is unit,
// to or from bufP, word-aligned, writing when write is set.
// Returns 0, or -1 with errno set.
static int
dkfsMove(int unit, int blk, int count, char *bufP, int write)
{
Desc *dP;
int perT;
int k;
int n;
int r;

    dP = &gDkVol;
    dP->unit = (unit / DK_TRACKS);
    dP->arg = (unit % DK_TRACKS);
    dP->blocks = (DK_TRACKS - dP->arg);
    if( dkReady(dP) < 0 )
    {
        return -1;
    }
    // Block blk's first word, blk x 256, becomes a track and a word by
    // ints.
    // blk x 8 fits an int, blk being below DK_VOLMAX, and the rest of the
    // x 32 is taken from the remainder, which is under a track's words.
    // Each % comes straight after its /, so the divide's remainder serves
    // it.
    perT = dkWords(dP->unit);
    k = (blk * 8);
    n = (k / perT);
    k = ((k % perT) * 32);
    r = (k / perT);
    dP->wd = (k % perT);
    dP->blk = ((n * 32) + r);
    while( count > 0 )
    {
        n = ( (count > DK_RUNBLKS)?DK_RUNBLKS:count );
        r = dkMove(dP, bufP, (n * BLOCK_CHARS), write);
        if( r != (n * BLOCK_CHARS) )
        {
            if( r >= 0 )
            {
                errno = EIO;
            }
            return -1;
        }
        bufP += (n * BLOCK_CHARS);
        count -= n;
    }
    return 0;
}

// Reads or writes blocks of a disk volume, as the disk layer's block
// routine for the file system.
// Returns FS_OK, FS_ERANGE for blocks off the volume, or FS_EXFER.
// Notes:
// - devio.am1's two entries for fsBRead and fsBWrite call it, with pbP an
//   FS_B parameter block and write set for a write.
//   The block holds the handle, the first block, the count and the buffer,
//   as word addresses.
// - No C calls it.
//   callgraph.c makes every call of __c1_fscall an edge to it, and gen.c
//   names it and its parameters to devio.am1 (C1_DKFS).
int
__c1_dkfsblock(int *pbP, int write)
{
int *hP;
int blk;
int count;

    hP = (int *)pbP[0];
    blk = pbP[1];
    count = pbP[2];
    if( (blk < 0) || (count < 1) || (blk > (hP[FS_HBLKS] - count)) )
    {
        return FS_ERANGE;
    }
    // hP[0] is FS_HUNIT
    if( dkfsMove(hP[0], blk, count, (char *)(int *)pbP[3], write) < 0 )
    {
        return FS_EXFER;
    }
    return 0;
}

// Returns the blocks of a volume of tracks tracks on module mod, whose
// layout is known, at most DK_VOLMAX.
static int
dkVolBlocks(int mod, int tracks)
{
long words;

    words = ((long)tracks * dkWords(mod));
    if( words >= ((long)DK_VOLMAX * BLOCK_WORDS) )
    {
        return DK_VOLMAX;
    }
    return (int)(words >> 8);
}

// Finds a free handle for tracks tracks from unit, M x 10000 + F, when no
// mounted volume holds any of them.
// Returns the handle, or -1 with errno EBUSY for an overlap or EMFILE.
static int
dkVolFree(int unit, int tracks)
{
int free;
int v;

    free = -1;
    for( v = 0; v < FS_VOLS; v++ )
    {
        if( gVol[v].files > 0 )
        {
            // A unit is M x 10000 + F and a range ends within its module,
            // so two modules' volumes never meet.
            if( (gVol[v].drv == DRV_DISK) && (gVol[v].unit < (unit + tracks)) && (unit < (gVol[v].unit + gVol[v].blocks)) )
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
    return free;
}

// Mounts (fn FC_DKMOUNT) or formats (FC_DKFORMAT) on handle v the volume
// of tracks tracks from the first track of dP, a disk descriptor.
// Returns the status, or -1 with errno set when the layout is not found.
// Notes:
// - The status is kept in dP, and a format is by force when force is set.
// - devio.am1's layer sets the handle from gPb.
static int
dkVolCall(Desc *dP, int fn, int v, int tracks, int force)
{
    if( dkReady(dP) < 0 )
    {
        return -1;
    }
    gPb[0] = handleOf(v);
    gPb[1] = ((dP->unit * DK_TRACKS) + dP->arg);
    gPb[2] = dP->arg;
    gPb[3] = tracks;
    gPb[4] = dkVolBlocks(dP->unit, tracks);
    gPb[5] = force;
    return fsCall(dP, fn);
}

// Finds the tracks of the volume at dP's first track, for "disk:M:F:NAME",
// from the directory header of block 1, else block 2, read into handle v.
// Returns the tracks, 0 when neither header gives them, or -1 with errno.
// Notes:
// - The header must be this file system's, recording this first track and
//   tracks within the module whose blocks are the header's.
static int
dkOwnTracks(Desc *dP, int v)
{
unsigned *bP;
int tracks;
int b;

    bP = (unsigned *)&gFsHand[((v * FS_HANDLEW) + FS_HBUF)];
    for( b = FS_DIRBLK; b <= FS_DIRBLK2; b++ )
    {
        if( dkfsMove(((dP->unit * DK_TRACKS) + dP->arg), b, 1, (char *)bP, 0) < 0 )
        {
            return -1;
        }
        // The magic has the sign bit, so the words are read unsigned.
        tracks = (int)bP[(FS_DDEV + 1)];
        if( (bP[FS_DMAGIC] == FS_MAGIC) && (bP[FS_DVER] == FS_VERSION) && (bP[FS_DDEV] == (unsigned)dP->arg)
            && (tracks > 0) && (tracks <= (DK_TRACKS - dP->arg)) && (bP[FS_DBLKS] == (unsigned)dkVolBlocks(dP->unit, tracks)) )
        {
            return tracks;
        }
    }
    return 0;
}

// Finds the volume of dP's disk tracks, mounting it in a free handle when
// no file of it is open, and raises its count of open files.
// Returns the volume, or -1 with errno set.
// Notes:
// - dP->blocks is the tracks as dkOpen set them, 0 for the volume at the
//   first track whatever its size.
// - errno is EBUSY for tracks a mounted volume holds, EMFILE for no free
//   handle and ENXIO for no volume there.
static int
dkVolGet(Desc *dP)
{
int status;
int unit;
int tracks;
int v;

    unit = ((dP->unit * DK_TRACKS) + dP->arg);
    tracks = dP->blocks;
    for( v = 0; v < FS_VOLS; v++ )
    {
        if( (gVol[v].files > 0) && (gVol[v].drv == DRV_DISK) && (gVol[v].unit == unit)
            && ((gVol[v].blocks == tracks) || (tracks == 0)) )
        {
            gVol[v].files++;
            return v;
        }
    }
    // A volume known by its first track alone is checked there first, then
    // whole once its directory gives its size.
    v = dkVolFree(unit, ( tracks?tracks:1 ));
    if( v < 0 )
    {
        return -1;
    }
    if( tracks == 0 )
    {
        tracks = dkOwnTracks(dP, v);
        if( tracks <= 0 )
        {
            if( tracks == 0 )
            {
                errno = ENXIO;
            }
            return -1;
        }
        if( dkVolFree(unit, tracks) < 0 )
        {
            return -1;
        }
    }
    status = dkVolCall(dP, FC_DKMOUNT, v, tracks, 0);
    if( status )
    {
        if( status > 0 )
        {
            errno = fsErrno(status, 0);
        }
        return -1;
    }
    gVol[v].drv = DRV_DISK;
    gVol[v].unit = unit;
    gVol[v].blocks = tracks;
    gVol[v].files = 1;
    return v;
}

// Formats dP's disk tracks as a volume of at most DK_VOLMAX blocks, by
// force when force is set.
// Returns 0, or -1 with errno set, EBUSY for an overlap or EMFILE.
static int
dkFsFormat(Desc *dP, int force)
{
int status;
int v;

    v = dkVolFree(((dP->unit * DK_TRACKS) + dP->arg), dP->blocks);
    if( v < 0 )
    {
        return -1;
    }
    status = dkVolCall(dP, FC_DKFORMAT, v, dP->blocks, (force != 0));
    if( status )
    {
        if( status > 0 )
        {
            errno = fsErrno(status, 0);
        }
        return -1;
    }
    return 0;
}
#endif

// Makes a file of the name at the word address name on volume v, for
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

// Reads the options of fopen's mode after its comma, "blocks=N", giving
// the blocks a new file gets, N being 1 to 0777 written in decimal.
// Returns N, 0 for no option, or -1 with errno EINVAL.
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

// Opens nameP on the volume of dP, as the raw open set it, as descriptor
// fd with the O_ flags and options optP, in a free slot kept in dP->mode.
// Returns 0, or -1 with errno set, EMFILE when every slot is held.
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
#ifdef C1_DKFS
    v = ( (dP->drv == DRV_DISK)?dkVolGet(dP):volGet(dP->drv, dP->unit, dP->blocks) );
#else
    v = volGet(dP->drv, dP->unit, dP->blocks);
#endif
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
            // The read-only bit, bit 0, is the sign.
            gPb[0] = (int)fP;
            fsCall(NULL, FC_CLOSE);
            gVol[v].files--;
            errno = EACCES;
            return -1;
        }
        if( (flags & O_TRUNC) && ((flags & O_ACCMODE) != O_RDONLY) )
        {
            // A new file is made under a scratch name and renamed over
            // this one at close.
            // A scratch file that a halt left is deleted first.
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

// Moves words words between fd's file at word pos and the word address
// addr by fn, FC_READ or FC_WRITE, after the file system's seek to pos.
// Returns the file system's status.
// Notes:
// - Under C1_FSPOS the seek is skipped when the file system's position, a
//   word of its descriptor, is pos already, as a read or write of the
//   words before leaves it.
static int
fsXfer(Desc *dP, int fd, int pos, int addr, int words, int fn)
{
int *fP;
int status;

    fP = (int *)fileOf(fd);
    status = 0;
#ifdef C1_FSPOS
    if( fP[FS_FPOS] != pos )
#endif
    {
        gPb[0] = (int)fP;
        gPb[1] = pos;
        status = fsCall(dP, FC_SEEK);
    }
    if( status == 0 )
    {
        gPb[0] = (int)fP;
        gPb[1] = addr;
        gPb[2] = words;
        status = fsCall(dP, fn);
    }
    return status;
}

// Writes the buffer's block back to the volume if it holds unwritten
// chars, only its words within the file's length.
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
    status = fsXfer(dP, fd, (dP->bufBlk * BLOCK_WORDS), (int)&gFsBuf[(dP->mode * BLOCK_WORDS)], words, FC_WRITE);
    if( status )
    {
        errno = fsErrno(status, 1);
        return -1;
    }
    dP->flags = (dP->flags & ~(unsigned)DF_DIRTY);
    return 0;
}

// Makes the buffer hold block blk, writing back the block it held, then
// reading blk's words within the length and zeroing the rest.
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
        status = fsXfer(dP, fd, (blk * BLOCK_WORDS), (int)wP, words, FC_READ);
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

#ifdef C1_WHOLEBLK
static void fileGrow(Desc *dP, int last);

// Moves a binary file's whole block at dP's position straight between the
// file and pP by fn, FC_READ or FC_WRITE, and the position past it.
// Returns 1 when moved, 0 when the block is not whole, or -1 with errno.
// Notes:
// - A whole block needs the position at a block's start, n chars or more
//   to move, and pP on a word.
// - A read also needs the file's words to reach the block's end, and the
//   buffer not to hold the block, whose words can be newer than the
//   volume's.
// - A write first writes the buffer back, so the file system's length
//   reaches the block.
//   When the buffer holds this block, the write drops it instead, since
//   the write replaces the block whole.
static int
fileStraight(Desc *dP, int fd, const char *pP, int n, int fn)
{
int status;
int blk;

    blk = dP->blk;
    if( (dP->flags & O_TEXT) || (dP->wd != 0) || (n < BLOCK_CHARS) || (((unsigned)pP & 1u) != 0) )
    {
        return 0;
    }
    if( fn == FC_READ )
    {
        if( (dP->bufBlk == blk) || ((dP->lenW - (blk * BLOCK_WORDS)) < BLOCK_WORDS) )
        {
            return 0;
        }
    }
    else
    {
        if( dP->bufBlk == blk )
        {
            dP->bufBlk = -1;
            dP->flags = (dP->flags & ~(unsigned)DF_DIRTY);
        }
        if( bufFlush(dP, fd) < 0 )
        {
            return -1;
        }
    }
    status = fsXfer(dP, fd, (blk * BLOCK_WORDS), (int)(const int *)pP, BLOCK_WORDS, fn);
    if( status )
    {
        errno = fsErrno(status, (fn == FC_WRITE));
        return -1;
    }
    if( fn == FC_WRITE )
    {
        // The buffer holds no unwritten chars, whatever fileGrow sets.
        fileGrow(dP, (BLOCK_CHARS - 1));
        dP->flags = (dP->flags & ~(unsigned)DF_DIRTY);
    }
    dP->blk = (blk + 1);
    return 1;
}
#endif

// Finds the file's end as a block and a char, reading a text file's last
// word, when not known already, to learn whether it holds one char.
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

// Reads up to n chars of the file into bufP, each block's chars from the
// position to the file's end together, in text mode '\r' as '\n'.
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
#ifndef __C1_OPT_SPEED
int c;
int i;
#endif

    blockP = bufOf(fd);
    count = 0;
    ended = 0;
    while( (count < n) && !ended )
    {
        // The file's words from this block's start, more than a block's
        // when the file goes on past it.
        words = (dP->lenW - (dP->blk * BLOCK_WORDS));
        if( (dP->wd >> 1) >= words )
        {
            break;
        }
#ifdef C1_WHOLEBLK
        k = fileStraight(dP, fd, &bufP[count], (n - count), FC_READ);
        if( k > 0 )
        {
            count += BLOCK_CHARS;
            continue;
        }
        if( (k < 0) || (bufLoad(dP, fd, dP->blk) < 0) )
#else
        if( bufLoad(dP, fd, dP->blk) < 0 )
#endif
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
#ifdef __C1_OPT_SPEED
        }
        moveChars(&bufP[count], cP, k);
        if( dP->flags & O_TEXT )
        {
            lineEnds(&bufP[count], k, '\r', '\n');
        }
#else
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
#endif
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

// Marks the buffer written and sets the length, as single chars would, for
// fileWrite's or the write window's run in block dP->blk ending at last.
static void
fileGrow(Desc *dP, int last)
{
int word;

    dP->flags = (dP->flags | DF_DIRTY);
    word = ((dP->blk * BLOCK_WORDS) + (last >> 1));
    if( word >= dP->lenW )
    {
        // The file grows.
        // In text mode a char in a word's high half leaves its low half
        // the zero that ends the file.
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

// Writes n chars from bufP to the file a block at a time, '\n' as '\r' in
// text mode, at its end under O_APPEND.
// Returns the count written, or -1 with errno set when none was, EFBIG
// past the file's allocation.
static int
fileWrite(Desc *dP, int fd, const char *bufP, int n)
{
char *blockP;
char *cP;
int count;
int k;
#ifndef __C1_OPT_SPEED
int c;
int i;
#endif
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
#ifdef C1_WHOLEBLK
        k = fileStraight(dP, fd, &bufP[count], (n - count), FC_WRITE);
        if( k > 0 )
        {
            count += BLOCK_CHARS;
            continue;
        }
        if( (k < 0) || (bufLoad(dP, fd, dP->blk) < 0) )
#else
        if( bufLoad(dP, fd, dP->blk) < 0 )
#endif
        {
            break;
        }
        k = (BLOCK_CHARS - dP->wd);
        if( k > (n - count) )
        {
            k = (n - count);
        }
        cP = (blockP + dP->wd);
#ifdef __C1_OPT_SPEED
        moveChars(cP, &bufP[count], k);
        if( dP->flags & O_TEXT )
        {
            lineEnds(cP, k, '\n', '\r');
        }
#else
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
#endif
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

// Seeks the file to offset chars from whence, as lseek does.
// Returns the new position in chars, or -1 with errno EINVAL for a position
// outside the file, leaving the position unchanged.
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

// Performs devctl on a file (<pdp1/devctl.h>).
// Returns the request's result, or -1 with errno set.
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

// Closes the file, writing its buffer back, trimming a file this open made
// and renaming a scratch file over the file it replaces.
// Returns 0, or -1 with errno set by the first step that failed.
// Notes:
// - The descriptor is closed even when one of these steps fails.
static int
fileClose(Desc *dP, int fd)
{
int failed;
int status;

#ifdef __C1_TMPFILE
    // tmpfile's file goes with its descriptor, its chars unwritten.
    if( dP->flags & DF_TEMP )
    {
        gPb[0] = fileOf(fd);
        status = fsCall(dP, FC_DELETE);
#ifdef C1_DKFS
        // The directory's words go to the disk, as at every close.
        if( (gVol[dP->vol].drv == DRV_DISK) && (dkFlush() < 0) && !status )
        {
            gVol[dP->vol].files--;
            return -1;
        }
#endif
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
#ifdef C1_DKFS
    // A disk volume's blocks and directory reach the disk only from the
    // track buffer, written back here, so a file's words are on the disk
    // after its close at every end of the program, as on the drum.
    if( (gVol[dP->vol].drv == DRV_DISK) && (dkFlush() < 0) && !failed )
    {
        failed = errno;
    }
#endif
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
// One name serves both printers, of the type the program's pragma gives.
// The Type 62 and the Type 64 share no IOT for loading or printing a line.
// No program can tell which printer the emulator has, since every IOT 45
// leaves IO 0 on both, whatever their documents say of IO.
// So lpf's failure cannot be seen either.
// On a Type 64 an open first clears the buffer.
// Each char is loaded as it is written.
// '\n' prints the line and spaces one, and '\f' prints it with a form feed.
// '\r' returns to the line's start so the next chars overstrike, the
// printer keeping the rest of its buffer.
// '\t' spaces to the next multiple of 8.
// A char past column 120 prints the line first, so nothing is lost.
// With "fiodec" each char written is a FIODEC code, loaded three a word.
// 077 prints the line and 013 is dropped.
// A word not filled when a line prints is padded with the case shift in
// force, which prints nothing and changes nothing.
// The printer's file and modes are kept across programs, so open sets the
// mode it needs.
// Close prints any part line, closes the host file, and puts back FIODEC
// mode, the printer's default.
// When the open named a file, close also puts back the default file.

static char gLptName[LPT_NAME_MAX + 1];     // a name copied to a word's start

// Loads the word of chars, two ASCII or three FIODEC, into the printer's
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

// Adds a FIODEC code to the word being made, loading it once it holds 3.
// The word is a __word, whose << is logical, since a first code of 040 or
// more reaches the sign bit.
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

// Prints the line the buffer holds and spaces by the format, 0 to 7, as
// the printer's spacing tape defines them.
// A FIODEC word partly made is padded with the shift in force first.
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
    // prl returns to the line's start, then slp writes the line, as
    // Am1Includes' printAscii does.
    __c1_iot(LPT_PRL, 0);
    __c1_iot((LPT_SLP | LPT_WAIT | (format << 6)), 0);
#endif
    dP->arg = 0;
    dP->mode = (dP->mode & ~LP_PART);
}

// Returns the printer to the line's start, keeping the buffer, so the next
// chars overstrike.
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

// Puts one printing char or code in the next column, printing the line
// first when it is full.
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

// Writes c to the printer.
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
        // The printer drops a NUL, so nothing reaches the line.
        break;
    default:
        lptColumn(dP, c);
        break;
    }
    return 0;
}

// Reads the printer's fopen options, "fiodec" and "ascii" separated by
// commas, into dP's mode.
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

// Opens "lpt" or "lpt:PATH", restP being the text after "lpt", on dP for
// writing only, one descriptor at a time.
// Returns 0, or -1 with errno set, EIO when lpf cannot open PATH.
// Notes:
// - PATH is the printer's host file, relative to the emulator's working
//   directory unless it starts with /.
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
        // lpf takes a packed name from a word's start, so the name is
        // copied there.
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
    // Nothing another program left in the buffer is printed with ours.
    __c1_iot((LPT_LPC | LPT_WAIT), 0);
#endif
    __c1_iot(LPT_LPM, ( ((dP->mode & LP_FIODEC)?0:LM_ASCII) | LM_CLOSE ));
    if( dP->mode & LP_NAMED )
    {
        // lpf opens the file immediately and gives -1 when it cannot.
        // The printer then keeps the file it had, so only the mode set
        // above is put back, FIODEC, as a close leaves it.
        if( __c1_iot(LPT_LPF, ((int)gLptName >> 1)) < 0 )
        {
            __c1_iot(LPT_LPM, LM_CLOSE);
            errno = EIO;
            return -1;
        }
    }
    return 0;
}

// Closes the printer, printing the part line and closing the host file.
// It puts back FIODEC mode and, if the open named a file, the default
// file.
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

// Performs the printer's devctl requests.
// Returns as each request asks, or -1 with errno set.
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
// A file of the Linux host goes through IOT 40 (IOTs/UFS/IOT_40.c).
// It is named "ufs:PATH", or by any name that is no device's.
// PATH is as the host takes it, relative to the emulator's working
// directory, with "~" its home.
// The IOT moves chars two a word, the even one in the high half, as a byte
// address has them.
// So a buffer at an even byte address is handed over as it is, a piece of
// at most UFS_XFER chars an IOT.
// An odd first char, and an odd last char of a read, go through a word of
// scratch, so the zero the IOT gives a read's last low half never lands on
// the caller's next char.
// Opened without O_BINARY, each char crosses as 8 bits.
// The 9th bit is lost on a write and 0 on a read.
// Text mode changes nothing, since the host's line ending is '\n' too.
// With O_BINARY, fopen's "b", the open asks for the IOT's binary mode.
// The file is then PDP-1 words, 4 host bytes each, and every char's 9 bits
// are kept.
// Counts and offsets stay in chars, so nothing below changes.
// A host word that is not a PDP-1 word fails the read with EIO.
// #pragma device(ufs(binary)) (__C1_UFS_BINARY) makes every host open ask
// for binary mode, O_BINARY or not.
// Under O_APPEND, given at the open or by fcntl, each write first seeks the
// end, as a volume's file's write does, so the host is never asked to
// append.
// The IOT closes every host file when the emulator stops.
//
// Reads are buffered.
// Each host file has a buffer of BUFSIZ chars, one of a pool of
// __C1_UFS_FILES, the number #pragma device's ufs(N) gives.
// The buffer is taken at the open, so an open with every buffer in use
// fails with EMFILE.
// A read takes what the buffer holds, then fills the buffer by one IOT
// read from its even start, or moves a piece of a buffer's length or more
// straight to the caller.
// The program's position is the host's less the chars read ahead and not
// taken.
// A seek counts them and drops them, as a write does first, seeking the
// host back over them.
// read and write share the buffer with the streams.
//
// Writes are not buffered without #pragma device(ufs(buffered)).
// Each is an IOT, which completes immediately.
// With it (__C1_UFS_WBUF) the same buffer gathers a descriptor's writes,
// its read-ahead dropped first.
// The buffer goes to the host by one IOT when a write does not fit, at
// fflush, a seek, a read of the descriptor, and its close, which every end
// of the program makes (__c1_closeall).
// A write of a buffer's length or more goes straight to the host after it.
// Until then the chars are in core only, so a halt and a start, or the
// emulator's end, loses them.
// ftell counts them.

// IOT 40's subcommands, the codes after an error's sign bit, and the open
// modes.
// They are copied from Am1Includes' FILESYSTEM/ufsdefs.ah, since the
// library is compiled with c1's headers only.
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
// An int viewed as chars, or a char's 9 bits in an int's high half, can be
// -0, and would cost every signed word read through a pointer an add [0].
static unsigned gUfsBuf[UFS_FILES * UFS_BUFW];  // the host files' buffers
static unsigned gUfsBlk[4]; // the IOT's open, access or seek block
static unsigned gUfsWord;   // one char moved alone, in its high half
static char gUfsName[FILENAME_MAX + 1]; // a name copied to a word's start
static int gUfsPerm = UFS_PERM;         // open's third argument, for the
                                        // open under way

static const char *devName(const char *nameP, const char *devP);

// Finds the host's path for nameP, the text after "ufs:", or nameP itself
// when it is no device's name, alone or before a ':'.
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

// Returns the errno for IOT 40's error result r.
// named is set for an open or a delete, which name a file, where a
// descriptor's call names none.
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

// Fills the open or delete block for pathP, copied to a word's start.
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

// Returns dP's buffer, as chars.
static char *
ufsBufOf(Desc *dP)
{
    return (char *)&gUfsBuf[(dP->mode * UFS_BUFW)];
}

// Finds a buffer no open host file holds.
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

// Opens the host's file pathP on dP with the O_ flags, and gives it a free
// buffer, empty.
// Returns 0, or -1 with errno set, EMFILE when every buffer is held.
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
    // The access mode's values are the IOT's.
    // O_CREAT, O_TRUNC and O_BINARY are mapped, and O_APPEND, O_NONBLOCK
    // and O_TEXT stay with the driver.
    mode = (flags & O_ACCMODE);
    if( flags & O_CREAT )
    {
        mode = (mode | UFS_MODE_CREAT);
    }
    if( flags & O_TRUNC )
    {
        mode = (mode | UFS_MODE_TRUNC);
    }
#ifdef __C1_UFS_BINARY
    mode = (mode | UFS_MODE_BINARY);
#else
    if( flags & O_BINARY )
    {
        mode = (mode | UFS_MODE_BINARY);
    }
#endif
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

// Deletes the host's file pathP.
// Returns 0, or -1 with errno set, such as ENOENT or EACCES.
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

// Performs one IOT read or write, fn, of n chars at the word address addr.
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

// Seeks dP's file from whence by an offset of a sign and a 35-bit
// magnitude, high holding the sign and high 17 bits and low the low 18.
// Returns the position's high 17 bits, its low 18 in *lowP, or -1.
// Notes:
// - whence's values are the IOT's, and lseek's.
// - -1 comes with errno EINVAL, for a position before the start or a
//   whence that is none of the three.
// - It works in words, so the plain read and write paths, which seek by
//   less than a buffer, link no long.am1.
//   Only ufsLseek works an off_t.
static int
ufsSeekWords(Desc *dP, unsigned high, unsigned low, int whence, unsigned *lowP)
{
int r;

    gUfsBlk[0] = dP->unit;
    gUfsBlk[1] = whence;
    gUfsBlk[2] = high;
    gUfsBlk[3] = low;
    r = (__c1_iotac(UFS_SEEK, (int)gUfsBlk, lowP) + 0);   // made +0, as ufsXfer's
    if( r < 0 )
    {
        errno = ufsErrno(r, 0);
        return -1;
    }
    return r;
}

// Reads or writes n chars at bufP, n at least 0, as one IOT or a few, a
// write stopping when the host takes fewer than it was given.
// Returns the count, 0 at the end of the file, or -1 with errno set.
static int
ufsMove(Desc *dP, char *bufP, int n, int write)
{
int count;
int got;
int fn;
int k;
unsigned low;

    fn = ( write?UFS_WRITE:UFS_READ );
    if( write && (dP->flags & O_APPEND) && (ufsSeekWords(dP, 0, 0, SEEK_END, &low) < 0) )
    {
        dP->flags = (dP->flags | DF_ERR);
        return -1;
    }
    // A piece from an even byte address is handed over as it is.
    // An odd first char and a read's odd last char go through gUfsWord.
    count = 0;
    while( count < n )
    {
        k = (n - count);
        if( ((int)(bufP + count) & 1) || (!write && (k == 1)) )
        {
            // All 9 bits go, since a binary file keeps the 9th and text
            // mode's IOT drops it.
            // They are shifted unsigned, as an int's shift would lose the
            // 9th to the sign.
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
// Sends the chars dP's buffer gathered to the host, at the file's end
// under O_APPEND, and empties the buffer.
// Returns 0, or -1 with errno set and the error flag.
// Notes:
// - Chars the host refuses are dropped, so a failing file does not also
//   fail every later call.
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

// Reads up to n chars of dP's file into bufP, n at least 0, taking the
// chars its buffer holds first.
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
    // With the buffer empty, a piece of a buffer's length or more goes
    // straight into bufP.
    // A smaller piece goes through the buffer, filled by one IOT read from
    // its even start, so the zero the IOT gives an odd count's last low
    // half lands in the buffer.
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

// Drops the chars dP's buffer read ahead before a write, seeking the host
// back over them.
// Returns 0, or -1 with errno set and the error flag.
static int
ufsDrop(Desc *dP)
{
int left;
unsigned low;

    // Back by left, at most a buffer's chars, so the low word alone.
    left = (dP->state - dP->arg);
    dP->state = 0;
    dP->arg = 0;
    if( (left > 0) && (ufsSeekWords(dP, 0400000u, (unsigned)left, SEEK_CUR, &low) < 0) )
    {
        dP->flags = (dP->flags | DF_ERR);
        return -1;
    }
    return 0;
}

#ifdef __C1_UFS_WBUF
// Writes n chars from bufP, n at least 0, into dP's buffer, sending the
// buffer when they do not fit and a buffer's length or more straight.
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

// Performs lseek on dP's file, the program's position counting the chars
// read ahead, or under ufs(buffered) the chars written and not yet sent.
// Returns the new position, or -1 with errno set, the buffer then kept.
static off_t
ufsLseek(Desc *dP, off_t offset, int whence)
{
unsigned long mag;
unsigned high;
unsigned low;
int adjust;
int tell;
int r;

    // A seek that moves drops the chars read ahead and sends the chars
    // written.
    // ftell's seek, SEEK_CUR by 0, keeps both, but under O_APPEND sends the
    // chars written, whose place is the file's end only once they are
    // sent.
    // The three cases share one seek, and the off_t is split and joined
    // here alone.
    tell = ( (whence == SEEK_CUR) && (offset == 0) );
#ifdef __C1_UFS_WBUF
    if( (dP->flags & DF_DIRTY) && (!tell || (dP->flags & O_APPEND)) && (ufsFlush(dP) < 0) )
    {
        return -1;
    }
#endif
    // The chars written and not sent count forward, those read ahead back.
    adjust = (dP->arg - dP->state);
#ifdef __C1_UFS_WBUF
    if( dP->flags & DF_DIRTY )
    {
        adjust = dP->state;
    }
#endif
    if( (whence == SEEK_CUR) && !tell )
    {
        offset = (offset + adjust);
    }
    // The IOT takes a sign and a magnitude, and gives back the position
    // with its high 17 bits as the result and its low 18 in low.
    high = 0;
    if( offset < 0 )
    {
        high = 0400000;
        offset = -offset;
    }
    mag = (unsigned long)offset;
    r = ufsSeekWords(dP, (high | (unsigned)(mag >> 18)), (unsigned)mag, whence, &low);
    if( r < 0 )
    {
        return -1;
    }
    if( tell )
    {
        return ((off_t)(((unsigned long)(unsigned)r << 18) | low) + adjust);
    }
    dP->state = 0;
    dP->arg = 0;
    return (off_t)(((unsigned long)(unsigned)r << 18) | low);
}

// Closes dP's host file.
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

// Returns nonzero when fd is a host file, for tmpfile, which deletes a
// host file immediately.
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
// __c1_rfd is the window's descriptor, 0 for none, since the console's 0
// never has a window.
// __c1_rp is the next char, and __c1_rend the end of the buffer's chars
// for the file, a volume text file's zero half left out.
// __c1_rtext is set for a volume's text file, whose '\r' is read as '\n'.
// So a char costs two compares of plain words, not descOf and the drivers'
// tests.
// There is one window, not one a descriptor, since a field of the
// descriptor would cost descOf's multiply on every char.
// Every entry below that reads, writes, seeks or closes a descriptor first
// gives back a window on that descriptor (winBack), the position taken
// from __c1_rp.
// A window on another descriptor stays open, so a loop reading one file
// and writing another keeps both on the fast path.
// __c1_fdgetc reads a char the slow way and opens the window on what
// follows, giving back a window another descriptor holds.
// With no window open, __c1_rp equals __c1_rend.
// fgetc's test matches stdin's descriptor 0 to __c1_rfd's "none", and must
// find no char.
//
// fputc, fputs and fwrite (stream.c) put a volume file's chars, or under
// ufs(buffered) a host file's, straight into its buffer the same way,
// while the write window is open on it.
// __c1_wfd is the write window's descriptor, and __c1_wp the next char's
// place.
// __c1_wend is the buffer's end, for a volume the block, whose words are
// the file's allocation.
// __c1_wtext is set for a volume's text file, whose '\n' is written as
// '\r'.
// Given back, the window marks the buffer written and sets the position,
// and for a volume the length, as fileWrite and ufsWrite would.
// __c1_fdputc writes a char the slow way and opens the window on what
// follows.
// __c1_fdputs and __c1_fdwrite open it too, when stream.c asks.
// A stream under setvbuf's _IOLBF or _IONBF never asks, so its flushes
// stay where stream.c's modeFlush puts them.
// read and write give back both kinds on their descriptor before opening
// either, so the two are never on one descriptor.
// devctl and fflush(NULL) give back both wherever they are.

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

// Gives back and closes each window fd holds, or both when fd is -1.
// fd 0 holds neither, since 0 is no window.
// Notes:
// - The descriptor's position comes from __c1_rp or __c1_wp, and what the
//   write window put in its buffer is marked written.
static void
winBack(int fd)
{
Desc *dP;
int at;

    if( __c1_rfd && ((fd < 0) || (fd == __c1_rfd)) )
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
    if( __c1_wfd && ((fd < 0) || (fd == __c1_wfd)) )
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

// Opens the window on fd's buffer from its position when fd is a host file
// or a volume's file whose block is in its buffer, and chars follow.
// A window another descriptor holds is given back first.
static void
winOpen(int fd)
{
Desc *dP;
char *baseP;
char *pP;
char *endP;
int text;
#ifdef __C1_DEV_FS
int words;
int end;
#endif

    // Worked out in locals, since the globals can hold another
    // descriptor's window, which stays open when fd gets none.
    dP = &gDesc[fd];
    baseP = NULL;
    pP = NULL;
    endP = NULL;
    text = 0;
#ifdef __C1_DEV_UFS
    if( dP->drv == DRV_UFS )
    {
        baseP = ufsBufOf(dP);
        pP = (baseP + dP->arg);
        endP = (baseP + dP->state);
    }
#endif
#ifdef __C1_DEV_FS
    if( (dP->drv == DRV_FILE) && (dP->bufBlk == dP->blk) )
    {
        // The file's chars in the block, as fileRead counts them.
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
        pP = (baseP + dP->wd);
        endP = (baseP + end);
        text = ( (dP->flags & O_TEXT) != 0 );
    }
#endif
    if( baseP && (pP != endP) )
    {
        winBack(__c1_rfd);
        __c1_rfd = fd;
        __c1_rp = pP;
        __c1_rend = endP;
        __c1_rtext = text;
        gWinBaseP = baseP;
    }
}

// Reads one char by read for fgetc, when fd has no window or the window is
// used up, then opens the window on the chars after it.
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

// Finds the line's end in pP to endP, just past the first '\n', or the
// first '\r' when cr is set, for a volume's text file.
// Returns that end, or endP when there is none.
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
    // An odd last char, the line's end or not, is the last there is.
    return endP;
}

// Moves up to n chars, n above 0, through the first '\n' from fd's window
// into sP for fgets, a volume text file's ending '\r' given as '\n'.
// Returns the count, or 0 when fd has no window open.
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
// Opens the write window on fd's buffer from its position, when room
// follows, giving back first a write window another descriptor holds.
// Notes:
// - fd must be a volume's file whose block is in its buffer, or a host
//   file under ufs(buffered) whose buffer holds no chars read ahead.
//   Otherwise the window is left as it is.
static void
winWOpen(int fd)
{
Desc *dP;
char *baseP;
char *endP;
int start;
int text;

    // Called just after a write to fd succeeded, so fd can be written.
    // Worked out in locals, as winOpen's window is.
    // gWStart is set only after the other descriptor's window, which reads
    // it, is given back.
    dP = &gDesc[fd];
    baseP = NULL;
    endP = NULL;
    start = 0;
    text = 0;
#ifdef __C1_UFS_WBUF
    if( (dP->drv == DRV_UFS) && ((dP->flags & DF_DIRTY) || (dP->state == 0)) )
    {
        baseP = ufsBufOf(dP);
        start = dP->state;
        endP = (baseP + UFS_BUFC);
    }
#endif
#ifdef __C1_DEV_FS
    if( (dP->drv == DRV_FILE) && (dP->bufBlk == dP->blk) )
    {
        baseP = bufOf(fd);
        start = dP->wd;
        endP = (baseP + BLOCK_CHARS);
        text = ( (dP->flags & O_TEXT) != 0 );
    }
#endif
    if( baseP && ((baseP + start) != endP) )
    {
        winBack(__c1_wfd);
        __c1_wfd = fd;
        __c1_wp = (baseP + start);
        __c1_wend = endP;
        __c1_wtext = text;
        gWStart = start;
        gWBaseP = baseP;
    }
}

// Writes one char by write for fputc, when fd has no write window or the
// window is full, then opens the window on the room after it.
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

// Puts the n chars at sP, n above 0, into the write window, which has room
// for them, writing a volume text file's '\n' as '\r'.
// The text path is compiled only with a volume device.
static void
winPut(const char *sP, int n)
{
#if defined(__C1_DEV_FS) && !defined(__C1_OPT_SPEED)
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
#else
    moveChars(__c1_wp, sP, n);
#if defined(__C1_DEV_FS)
    if( __c1_wtext )
    {
        lineEnds(__c1_wp, n, '\n', '\r');
    }
#endif
#endif
    __c1_wp = (__c1_wp + n);
}
#endif
#endif

// Every descriptor.

// Reads one char, first being set for a read's first char, which can wait.
// Returns the char, G_EOF at the end of the input, G_WAIT when nothing has
// come and the read cannot wait, and G_ERR with errno set on an error.
static int
getOne(Desc *dP, int first)
{
int c;

    // Later chars of a read are taken from the typewriter and DCS2 only
    // when they have come, so a read returns what is waiting.
    switch( dP->drv )
    {
#ifndef __C1_NO_CONSOLE
    case DRV_CONSOLE:
#ifdef __C1_TERMIOS_ALL
        // A line VEOF ended has no newline, so the read ends with it.
        if( !first && !__c1_conheld() )
        {
            return G_WAIT;
        }
#endif
#ifdef __C1_FREOPEN
        // getchar is then stdin's, which can be reopened (stdio.c).
        return __c1_congetc();
#else
        return getchar();
#endif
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
        // with CR, CR LF, CR NUL (telnet's two) or LF.
        // A CR is read as '\n', and an LF or NUL just after it is dropped.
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

// Writes c to the descriptor.
// Returns 0, or -1 with errno set.
static int
putOne(Desc *dP, int c)
{
    switch( dP->drv )
    {
#ifndef __C1_NO_CONSOLE
    case DRV_CONSOLE:
        putchar(c);
        return 0;
#endif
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

// Returns the text after a device's name at the front of nameP, "" for the
// name alone and ":..." for the name and more.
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

// Opens the device nameP with the O_ flags and the device's options optP.
// optP is fopen's text after the comma in its mode, or NULL.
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
#ifdef C1_ANY_POS
    dP->blk = 0;
    dP->wd = 0;
    dP->status = 0;
#endif
#ifdef __C1_DEV_DISK
    if( !drv )
    {
        restP = devName(nameP, "disk");
        if( restP )
        {
#ifdef C1_DKFS
            if( dkOpen(dP, restP, &fileP) < 0 )
#else
            if( dkOpen(dP, restP) < 0 )
#endif
            {
                return -1;
            }
            drv = DRV_DISK;
        }
    }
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
        // Only DCS2, the printer and files take options.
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

// Opens the device nameP (<fcntl.h>), a third argument under O_CREAT being
// the permissions of a host file the open makes.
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

// Reads up to n chars from fd into bufP.
// Returns the count, 0 at the end of the input, or -1 with errno set,
// EAGAIN when non-blocking and nothing has come.
// Notes:
// - The console, the typewriter and DCS2 give a line at most, and the last
//   two give only what has come once one char is read.
// - The reader gives up to n, fewer only at the end of the tape.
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
    winBack(fd);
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
#ifdef __C1_TERMIOS
    // In the console's character mode a read takes what VMIN and VTIME
    // give, and a line's end is no bound.
    // __c1_tio holds each setting's difference from its default
    // (termios.c), so its ICANON set means ICANON cleared.
    if( (dP->drv == DRV_CONSOLE) && (__c1_tio.c_lflag & ICANON) )
    {
        return __c1_conread(bufP, n);
    }
#endif
#ifdef C1_ANY_RAW
    if( (dP->drv == DRV_DRUM) || (dP->drv == DRV_MT) )
    {
        return rawMove(dP, bufP, n, 0);
    }
#endif
#ifdef __C1_DEV_DISK
    if( dP->drv == DRV_DISK )
    {
        return dkMove(dP, bufP, n, 0);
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

// Gives back fd's read window and returns fd's descriptor if writable.
// Returns NULL with errno EBADF when fd is not open, or was opened for
// reading only.
static Desc *
writable(int fd)
{
Desc *dP;

#ifdef C1_FAST
    winBack(fd);
#endif
    dP = descOf(fd);
    if( dP && (dP->drv != DRV_CONSOLE) && ((dP->flags & O_ACCMODE) == O_RDONLY) )
    {
        errno = EBADF;
        return NULL;
    }
    return dP;
}

// Writes n chars from bufP to dP, descriptor fd, which is a file or a
// device that takes a char at a time, not the raw drum or tape.
// Returns the count written, or -1 with errno set when none was.
static int
writeChars(Desc *dP, int fd, const char *bufP, int n)
{
int count;

    // write and __c1_fdputs each handle the raw drum and tape separately,
    // so a program that never writes them a count it does not know keeps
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

// Writes n chars from bufP to fd.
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
#ifdef __C1_DEV_DISK
    if( dP->drv == DRV_DISK )
    {
        return dkMove(dP, (char *)bufP, n, 1);
    }
#endif
    return writeChars(dP, fd, bufP, n);
}

// Writes the n chars at sP, n above 0, to fd in one write, as fputs's n
// writes of one char each would, opening the window after when win is set.
// Returns n, or -1 with errno set.
int
#ifdef C1_WFAST
__c1_fdputs(int fd, const char *sP, int n, int win)
#else
__c1_fdputs(int fd, const char *sP, int n)
#endif
{
Desc *dP;
int count;

    // With the write window, the chars go into it when it is open on fd and
    // has room for them all, else by write.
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
    // A raw drum, tape or disk refuses a write of one char, an odd count,
    // with EINVAL, so it refuses these.
#ifdef C1_ANY_RAW
    if( (dP->drv == DRV_DRUM) || (dP->drv == DRV_MT) )
    {
        errno = EINVAL;
        return -1;
    }
#endif
#ifdef __C1_DEV_DISK
    if( dP->drv == DRV_DISK )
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

#ifdef C1_WFAST
// Writes the n chars at bufP, n above 0, to fd for stream.c's fwrite, into
// the write window when it is open on fd and has room, else by write.
// Returns the count written, or -1 with errno set when none was.
// Notes:
// - After a whole write the window is opened when win is set, for a stream
//   under _IOFBF.
int
__c1_fdwrite(int fd, const char *bufP, int n, int win)
{
int count;

    // A request the window cannot hold goes whole by write, as fputs's run
    // does.
    // It goes by write, not by __c1_fdputs's checks, so a raw drum or tape
    // still takes it by rawMove.
    if( (fd == __c1_wfd) && ((int)(__c1_wend - __c1_wp) >= n) )
    {
        winPut(bufP, n);
        return n;
    }
    count = write(fd, bufP, n);
    if( win && (count == n) )
    {
        winWOpen(fd);
    }
    return count;
}
#endif

// Closes fd.
// The console's three descriptors stay open where there is a console.
// Returns 0, or -1 with errno set, EBADF for a descriptor not open.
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
#ifndef __C1_NO_CONSOLE
    if( fd < 3 )
    {
        return 0;
    }
#endif
#ifdef C1_FAST
    winBack(fd);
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
#ifdef __C1_DEV_DISK
    if( dP->drv == DRV_DISK )
    {
        // The track buffer is written back, and the descriptor closed
        // either way.
        dP->drv = 0;
        return dkFlush();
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
        // The chars gathered are sent first.
        // The file is closed even when that fails, and the failure is
        // reported.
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

// Seeks fd, a raw drum, tape or disk, a volume's file or a host file.
// Returns the new position in chars, or -1 with errno set, ESPIPE for a
// device that cannot seek, or EBADF.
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
    winBack(fd);
#endif
#ifdef C1_ANY_RAW
    if( (dP->drv == DRV_DRUM) || (dP->drv == DRV_MT) )
    {
        return rawSeek(dP, offset, whence);
    }
#endif
#ifdef __C1_DEV_DISK
    if( dP->drv == DRV_DISK )
    {
        return dkSeek(dP, offset, whence);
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

// Performs fcntl's F_GETFL, F_SETFL (O_NONBLOCK and O_APPEND), F_GETFD and
// F_SETFD.
// Returns as each command asks, or -1 with errno set.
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

// Reads or changes a device's settings (<pdp1/devctl.h>).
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
    // Both windows are given back, wherever they are, since a volume's
    // mount or format reaches every file on it.
#ifdef C1_FAST
    winBack(-1);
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
#ifdef __C1_DEV_DISK
    case DRV_DISK:
        return dkCtl(dP, request, arg);
#endif
    }
    errno = EINVAL;
    return -1;
}

#ifdef C1_FLUSH
// Writes fd's buffered chars for fflush, or every file's when fd is -1.
// Returns 0, or -1 with errno set.
// Notes:
// - The chars go to the volume, or under ufs(buffered) to the host, or
//   from the disk's track buffer when fd is a disk's.
// - A volume file's length reaches the volume only at the close.
int
__c1_fdflush(int fd)
{
int failed;
int k;

#ifdef C1_FAST
    winBack(fd);
#endif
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
#ifdef C1_DKFS
        // A disk volume's block reaches the disk from the track buffer.
        if( (gDesc[k].drv == DRV_FILE) && (gVol[gDesc[k].vol].drv == DRV_DISK) && (dkFlush() < 0) )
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
#ifdef __C1_DEV_DISK
        if( (gDesc[k].drv == DRV_DISK) && (dkFlush() < 0) )
        {
            failed = 1;
        }
#endif
    }
    return ( failed?-1:0 );
}
#endif

// Returns the end-of-file and error flags of fd, DF_EOF and DF_ERR, for
// <stdio.h>, or 0 for a descriptor out of range.
int
__c1_fdflags(int fd)
{
    if( (fd < 0) || (fd >= FOPEN_MAX) )
    {
        return 0;
    }
    return (gDesc[fd].flags & (DF_EOF | DF_ERR));
}

// Clears fd's end-of-file and error flags.
void
__c1_fdclear(int fd)
{
    if( (fd >= 0) && (fd < FOPEN_MAX) )
    {
        gDesc[fd].flags = (gDesc[fd].flags & ~(unsigned)(DF_EOF | DF_ERR));
    }
}

// Closes every descriptor the program opened, at main's return, exit and
// __fault.
// It acts once only, so a driver's fault while closing does not close again.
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

// Clears fd's end-of-file flag alone, for ungetc.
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
// remove deletes the file by that descriptor.
// rename keeps the descriptor open while the volume's directory is
// rewritten, so the volume stays mounted.
// tmpnam opens each name it makes to see that no file has it.
// rename's new name is on the same volume, written the same way.
// A file of that name already there is refused (EEXIST).
//
// A host file (#pragma device(ufs)) is removed by IOT 40's delete, by its
// name.
// No IOT renames a host file, so rename refuses a host name.
// The temporaries are host files when #pragma tmpdir names a host
// directory.
// They are also host files when it names none and no volume is mounted,
// and are then in the emulator's working directory, "ufs:TMPnnnn".

#if defined(__C1_DEV_FS) || defined(__C1_DEV_UFS)
#define TMP_DIGITS 4            // a temporary's counter, TMP_MAX's digits

static char gTmpName[L_tmpnam]; // tmpnam's name for a NULL argument
static int gTmpNext;            // the counter tmpnam tries next

// Deletes the file nameP from its volume, or from the host.
// Returns 0, or -1 with errno set.
// Notes:
// - errno is ENOENT when the file does not exist, EACCES when it is
//   read-only, EINVAL when nameP is not a file of a volume or the host's,
//   and ENODEV when it names a device the program does not have.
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
    // The library closed its descriptor with the file.
    dP->drv = 0;
    gVol[dP->vol].files--;
    return 0;
#else
    errno = ENODEV;
    return -1;
#endif
}

// Gives the file oldP the name newP, both device paths of one volume.
// Returns 0, or -1 with errno set.
// Notes:
// - errno is ENOENT for no file oldP, EEXIST for a file newP already
//   there, EINVAL for another volume, a bad name or a host file's name,
//   and ENODEV for a device the program does not have.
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
    // IOT 40 renames nothing.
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
// Writes n, 0 to 999, in decimal at pP.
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

#if defined(C1_DKFS) && !defined(__C1_TMPDIR)
// Writes a disk track n, 0 to 9999, in decimal at pP.
// Returns the place after its digits.
static char *
putTrack(char *pP, int n)
{
int k;

    k = 1000;
    while( (k > 1) && (n < k) )
    {
        k = (k / 10);
    }
    while( k > 0 )
    {
        *pP = ('0' + ((n / k) % 10));
        pP++;
        k = (k / 10);
    }
    return pP;
}
#endif

// Writes the temporaries' place as a device path at pathP.
// Returns the path's length, or -1 when there is none.
// Notes:
// - The place is #pragma tmpdir's when the program gives one, which c1
//   checks fits L_tmpnam, else the mounted volume of the lowest handle,
//   else, with the host's files, "ufs:".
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
#ifdef C1_DKFS
    if( gVol[v].drv == DRV_DISK )
    {
        // "disk:M:F" is the volume at its first track whatever its size.
        // It is used since "disk:M:F-L" can pass L_tmpnam's room.
        strcpy(pathP, "disk:0:");
        pathP[5] = ('0' + (gVol[v].unit / DK_TRACKS));
        pP = putTrack((pathP + 7), (gVol[v].unit % DK_TRACKS));
        *pP = '\0';
        return (int)(pP - pathP);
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

// Makes a name no file of the temporaries' place has, in sP, or in the
// library's name when sP is NULL, leaving errno as it was.
// Returns the name, or NULL for no place, an unreadable place or no free name.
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
    // The separator, 0 for none.
    // A path is never empty.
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
        // pP[0] is the separator, or the path's last char when there is
        // none, so the digits are at pP[4] on, as after ":TMP".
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
// Marks fd, a file tmpfile has just made, to be deleted at its close.
void
__c1_fdtemp(int fd)
{
    gDesc[fd].flags = (gDesc[fd].flags | DF_TEMP);
}
#endif
#else
// Refuses the deletion, since with no file system there is no file to
// delete.
// Returns -1 with errno ENODEV.
int
remove(const char *nameP)
{
    errno = ENODEV;
    return -1;
}

// Refuses the rename, since with no file system there is no file to
// rename.
// Returns -1 with errno ENODEV.
int
rename(const char *oldP, const char *newP)
{
    errno = ENODEV;
    return -1;
}

// Returns NULL, since with no file system there is no volume for
// temporaries.
char *
tmpnam(char *sP)
{
    return NULL;
}
#endif
