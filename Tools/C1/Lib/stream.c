// stream.c - c1's streams.
// A FILE is a descriptor of fd.c, and its end-of-file and error flags are
// the descriptor's.
// A FILE has no buffer.
// A volume's file uses its block's buffer, and a host file under
// ufs(buffered) uses a separate one.
// There is one FILE per descriptor, so fopen's stream for descriptor fd is
// gFiles[fd].
// fopen's mode is C's, "r", "w" or "a", then "+" and "b" in any order.
// The file is text, O_TEXT, unless "b" gives O_BINARY, a host file's PDP-1
// words as fcntl.h describes.
// The device's options follow a comma and go to the driver.
// fprintf is printf.c's, through the same formatter.
//
// The C89 additions below are compiled into these calls only for a
// program that names them, so a program that does not keeps its tape
// size.
// These are:
// - ungetc's char, held per descriptor and read before the device, under
//   __C1_UNGETC.
// - setvbuf's mode, under __C1_SETVBUF, which writes a file's buffer at
//   each call for _IONBF and at each '\n' for _IOLBF.
// - freopen's standard streams, under __C1_FREOPEN, which printf, puts,
//   putchar and getchar then follow.
// freopen keeps the stream and gives it the new descriptor, or for the
// name "console" the standard stream's descriptor.
// Under __C1_NO_CONSOLE the standard streams' descriptors are not open, so a
// call on one fails with EBADF, and "console" is no name freopen knows.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.
// 18-Dec-2026 claude - fgetc's locals and fflush's ?: laid out to the standard.
// 23-Dec-2026 claude - #pragma console(none), under __C1_NO_CONSOLE.

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// These are in fd.c.
int __c1_open(const char *nameP, int flags, const char *optP);
#if defined(__C1_DEV_FS) || defined(__C1_UFS_WBUF)
int __c1_fdputs(int fd, const char *sP, int n, int win);
#else
int __c1_fdputs(int fd, const char *sP, int n);
#endif
int __c1_fdflags(int fd);
int __c1_fdopen(int fd);
void __c1_fdclear(int fd);
#ifdef __C1_OPT_SPEED
int __c1_conputs(const char *sP, int n);    // stdio.c's, the console's runs
#define RUN_ANY 0377777         // a run that only its NUL ends, the largest int
#endif
void __c1_fdnoeof(int fd);
#ifdef __C1_DEV_FS
void __c1_fdtemp(int fd);
#endif
#ifdef __C1_DEV_UFS
int __c1_fdhost(int fd);
#endif
#if defined(__C1_DEV_UFS) || defined(__C1_DEV_FS)
#define C1_FAST 1
int __c1_fdgetc(int fd);
extern int __c1_rfd;            // fd.c's read window
extern char *__c1_rp;
extern char *__c1_rend;
extern int __c1_rtext;
#endif
#if defined(__C1_DEV_FS) || defined(__C1_UFS_WBUF)
// A file whose writes are buffered is a volume's, or under ufs(buffered) a
// host's.
// fputc, fputs and fwrite put its chars through fd.c's write window.
// fflush and setvbuf's modes send its buffer.
#define C1_WFAST 1
int __c1_fdputc(int fd, int c);
int __c1_fdwrite(int fd, const char *bufP, int n, int win);
extern int __c1_wfd;            // fd.c's write window
extern char *__c1_wp;
extern char *__c1_wend;
extern int __c1_wtext;
#endif
#if defined(C1_WFAST) || defined(__C1_DEV_DISK)
// fflush reaches a buffer, a file's or the disk's track buffer.
#define C1_FLUSH 1
int __c1_fdflush(int fd);
#endif

#define DF_EOF 0100000          // fd.c's descriptor flags
#define DF_ERR 0200000

static FILE gFiles[FOPEN_MAX];

#ifdef __C1_UNGETC
#define UNGOT 01000             // marks a char held, and 0 is none
int __c1_ungot[FOPEN_MAX];      // each descriptor's char pushed back
#endif

#ifdef __C1_SETVBUF
static int gBufMode[FOPEN_MAX]; // each descriptor's _IO mode, _IOFBF at 0
#endif

#if defined(__C1_SETVBUF) && defined(C1_WFAST)
#define C1_MODEFLUSH 1

// Sends the stream's buffer to the volume or the host after c is written,
// when its mode says so, at every char for _IONBF and at '\n' for _IOLBF.
static void
modeFlush(FILE *streamP, int c)
{
int mode;

    mode = gBufMode[streamP->__fd];
    if( (mode == _IONBF) || ((mode == _IOLBF) && (c == '\n')) )
    {
        __c1_fdflush(streamP->__fd);
    }
}
#endif

// Opens the device nameP as a stream, in the fopen mode modeP.
// Returns the stream, or NULL with errno set.
FILE *
fopen(const char *nameP, const char *modeP)
{
const char *pP;
int flags;
int fd;

    switch( *modeP )
    {
    case 'r':
        flags = O_RDONLY;
        break;
    case 'w':
        flags = (O_WRONLY | O_CREAT | O_TRUNC);
        break;
    case 'a':
        flags = (O_WRONLY | O_CREAT | O_APPEND);
        break;
    default:
        errno = EINVAL;
        return NULL;
    }
    flags = (flags | O_TEXT);
    for( pP = (modeP + 1); *pP && (*pP != ','); pP++ )
    {
        if( *pP == '+' )
        {
            flags = ((flags & ~O_ACCMODE) | O_RDWR);
        }
        else if( *pP == 'b' )
        {
            flags = ((flags & ~O_TEXT) | O_BINARY);
        }
        else
        {
            errno = EINVAL;
            return NULL;
        }
    }
    if( *pP == ',' )
    {
        pP++;
    }
    fd = __c1_open(nameP, flags, pP);
    if( fd < 0 )
    {
        return NULL;
    }
    gFiles[fd].__fd = fd;
    return &gFiles[fd];
}

// Returns the open descriptor fd as a stream, or NULL with errno EINVAL
// for a bad mode or EBADF for a descriptor not open.
// The letters of modeP are checked but change nothing, since the access
// and the text or binary mode are those the open gave.
FILE *
fdopen(int fd, const char *modeP)
{
const char *pP;

    if( (*modeP != 'r') && (*modeP != 'w') && (*modeP != 'a') )
    {
        errno = EINVAL;
        return NULL;
    }
    for( pP = (modeP + 1); *pP; pP++ )
    {
        if( (*pP != '+') && (*pP != 'b') )
        {
            errno = EINVAL;
            return NULL;
        }
    }
    if( !__c1_fdopen(fd) )
    {
        return NULL;
    }
    gFiles[fd].__fd = fd;
    return &gFiles[fd];
}

// Closes the stream.
// Returns 0, or EOF with errno set.
int
fclose(FILE *streamP)
{
#ifdef __C1_UNGETC
    __c1_ungot[streamP->__fd] = 0;
#endif
#ifdef __C1_SETVBUF
    gBufMode[streamP->__fd] = _IOFBF;
#endif
    return ( (close(streamP->__fd) < 0)?EOF:0 );
}

// Returns the next char of the stream, or EOF at the end of the input or
// on an error, which feof and ferror tell apart.
// A host or volume file's char comes from fd.c's read window while the
// window is open on the stream's descriptor and holds one.
int
fgetc(FILE *streamP)
{
char c;
#ifdef __C1_UNGETC
int held;
#endif

#ifdef __C1_UNGETC
    held = __c1_ungot[streamP->__fd];
    if( held )
    {
        __c1_ungot[streamP->__fd] = 0;
        return (held & 0777);
    }
#endif
#ifdef C1_FAST
    if( (streamP->__fd == __c1_rfd) && (__c1_rp != __c1_rend) )
    {
        c = *__c1_rp;
        __c1_rp++;
#ifdef __C1_DEV_FS
        if( (c == '\r') && __c1_rtext )
        {
            c = '\n';
        }
#endif
        return c;
    }
    return __c1_fdgetc(streamP->__fd);
#else
    if( read(streamP->__fd, &c, 1) == 1 )
    {
        return c;
    }
    return EOF;
#endif
}

// <stdio.h> makes getc and putc macros for fgetc and fputc.
// These are the functions, for a program that takes their address or
// #undefs them.
#undef getc
#undef putc

// Returns fgetc's result.
int
getc(FILE *streamP)
{
    return fgetc(streamP);
}

// Writes c, made a char, to the stream.
// Returns the char, or EOF on an error.
int
fputc(int c, FILE *streamP)
{
char ch;

    ch = c;
    // A file whose writes are buffered takes c into fd.c's write window
    // while the window is open on the stream's descriptor and has room.
    // Otherwise it takes c by __c1_fdputc, which opens the window.
    // A stream under _IOLBF or _IONBF takes it by write, so modeFlush
    // follows each char.
#ifdef C1_WFAST
    if( (streamP->__fd == __c1_wfd) && (__c1_wp != __c1_wend) )
    {
#ifdef __C1_DEV_FS
        if( (ch == '\n') && __c1_wtext )
        {
            *__c1_wp = '\r';
        }
        else
        {
            *__c1_wp = ch;
        }
#else
        *__c1_wp = ch;
#endif
        __c1_wp++;
        return ch;
    }
#endif
    // The console's three descriptors write by putchar, whatever stream
    // holds them.
    // freopen gives a redirected stream another descriptor.
    // The console has no window, no buffer and no failure to flag.
#ifndef __C1_NO_CONSOLE
    if( (unsigned)streamP->__fd < 3 )
    {
        putchar(ch);
        return ch;
    }
#endif
#ifdef C1_WFAST
#ifdef C1_MODEFLUSH
    if( gBufMode[streamP->__fd] != _IOFBF )
    {
        if( write(streamP->__fd, &ch, 1) == 1 )
        {
            modeFlush(streamP, ch);
            return ch;
        }
        return EOF;
    }
#endif
    return __c1_fdputc(streamP->__fd, ch);
#else
    if( write(streamP->__fd, &ch, 1) == 1 )
    {
        return ch;
    }
    return EOF;
#endif
}

// Returns fputc's result.
int
putc(int c, FILE *streamP)
{
    return fputc(c, streamP);
}

// Returns the address of the NUL that ends s, found a word at a time with
// both halves tested, at -O alone.
// It does not call strlen, which stays out of a program that does not
// use it.
// A string starting in a low half has that char tested alone first.
#ifdef __C1_OPT_SPEED
static const char *
textEnd(const char *sP)
{
const unsigned *wP;

    if( (unsigned)sP & 1 )
    {
        if( !*sP )
        {
            return sP;
        }
        sP++;
    }
    wP = (const unsigned *)sP;
    while( (*wP & 0777000) && (*wP & 0777) )
    {
        wP++;
    }
    // The NUL is in this word's high half, or in its low half after a char.
    sP = (const char *)wP;
    if( *sP )
    {
        sP++;
    }
    return sP;
}
#endif

// Writes s, without a newline, to the stream, as fputc a char at a time
// would.
// Returns 0, or EOF on an error.
int
fputs(const char *sP, FILE *streamP)
{
const char *endP;
#ifdef C1_MODEFLUSH
int mode;
#endif

#if defined(__C1_OPT_SPEED) && !defined(__C1_NO_CONSOLE)
    // At -O the console's three descriptors take s by the run-time's
    // block write, as fputc sends their chars to putchar, with no scan for
    // its end.
    // The console has no window and no failure to flag.
    if( (unsigned)streamP->__fd < 3 )
    {
        __c1_conputs(sP, RUN_ANY);
        return 0;
    }
#endif
#ifdef C1_MODEFLUSH
    mode = gBufMode[streamP->__fd];
#endif
    // s goes in one write.
    // Where setvbuf's mode flushes a file's buffer, s goes in one write
    // per line under _IOLBF and one per char under _IONBF.
    // Each is flushed after it, as fputc flushes after its char.
    // Under _IOFBF fd.c's write window takes the chars when it has room,
    // and the window is opened after a write.
    while( *sP )
    {
#ifdef __C1_OPT_SPEED
#ifdef C1_MODEFLUSH
        if( mode != _IOFBF )
        {
            endP = sP;
            do
            {
                endP++;
                if( (mode == _IONBF) || ((mode == _IOLBF) && (endP[-1] == '\n')) )
                {
                    break;
                }
            } while( *endP );
        }
        else
#endif
        {
            endP = textEnd(sP);
        }
#else
        endP = sP;
        do
        {
            endP++;
#ifdef C1_MODEFLUSH
            if( (mode == _IONBF) || ((mode == _IOLBF) && (endP[-1] == '\n')) )
            {
                break;
            }
#endif
        } while( *endP );
#endif
#ifdef C1_WFAST
#ifdef C1_MODEFLUSH
        if( __c1_fdputs(streamP->__fd, sP, (int)(endP - sP), (mode == _IOFBF)) < 0 )
#else
        if( __c1_fdputs(streamP->__fd, sP, (int)(endP - sP), 1) < 0 )
#endif
#else
        if( __c1_fdputs(streamP->__fd, sP, (int)(endP - sP)) < 0 )
#endif
        {
            return EOF;
        }
#ifdef C1_MODEFLUSH
        modeFlush(streamP, endP[-1]);
#endif
        sP = endP;
    }
    return 0;
}

// Reads up to count items of size chars into bufP.
// Returns the items read whole, fewer than count at the end of the input
// or on an error.
int
fread(void *bufP, int size, int count, FILE *streamP)
{
char *pP;
int want;
int got;
int n;

    if( (size <= 0) || (count <= 0) )
    {
        return 0;
    }
    pP = bufP;
    want = (size * count);
    got = 0;
#ifdef __C1_UNGETC
    if( __c1_ungot[streamP->__fd] )
    {
        pP[0] = (__c1_ungot[streamP->__fd] & 0777);
        __c1_ungot[streamP->__fd] = 0;
        got = 1;
    }
#endif
    while( got < want )
    {
        n = read(streamP->__fd, (pP + got), (want - got));
        if( n <= 0 )
        {
            break;
        }
        got += n;
    }
    return (got / size);
}

// Writes count items of size chars from bufP.
// Returns the items written whole.
int
fwrite(const void *bufP, int size, int count, FILE *streamP)
{
const char *pP;
int want;
int done;
int n;
#ifdef C1_WFAST
int win;
#endif

    if( (size <= 0) || (count <= 0) )
    {
        return 0;
    }
    pP = bufP;
    want = (size * count);
    // A file whose writes are buffered takes the request into fd.c's
    // write window when the window is open on the stream's descriptor and
    // has room for all of it.
    // Otherwise it takes the request by write and opens the window after
    // it, as fputs does with its run.
    // A stream under _IOLBF or _IONBF never opens the window, so modeFlush
    // below still follows each call.
#ifdef C1_WFAST
#ifdef C1_MODEFLUSH
    win = (gBufMode[streamP->__fd] == _IOFBF);
#else
    win = 1;
#endif
#endif
    done = 0;
    while( done < want )
    {
#ifdef C1_WFAST
        n = __c1_fdwrite(streamP->__fd, (pP + done), (want - done), win);
#else
        n = write(streamP->__fd, (pP + done), (want - done));
#endif
        if( n <= 0 )
        {
            break;
        }
        done += n;
    }
#ifdef C1_MODEFLUSH
    // A line-buffered stream is flushed as at a '\n'.
    // That is more often than C asks, which C allows.
    if( done > 0 )
    {
        modeFlush(streamP, '\n');
    }
#endif
    return (done / size);
}

// Seeks the stream by lseek.
// Returns 0, or -1 with errno set.
int
fseek(FILE *streamP, long offset, int whence)
{
    if( lseek(streamP->__fd, offset, whence) < 0 )
    {
        return -1;
    }
    __c1_fdclear(streamP->__fd);
#ifdef __C1_UNGETC
    __c1_ungot[streamP->__fd] = 0;
#endif
    return 0;
}

// Returns the stream's position, from lseek, or -1 with errno set.
long
ftell(FILE *streamP)
{
#ifdef __C1_UNGETC
long pos;

    // A char pushed back is one before the device's position.
    pos = lseek(streamP->__fd, 0, SEEK_CUR);
    if( (pos > 0) && __c1_ungot[streamP->__fd] )
    {
        pos--;
    }
    return pos;
#else
    return lseek(streamP->__fd, 0, SEEK_CUR);
#endif
}

// Returns nonzero once a read of the stream has found the end of its input.
int
feof(FILE *streamP)
{
    return ( (__c1_fdflags(streamP->__fd) & DF_EOF) != 0 );
}

// Returns nonzero once a read or write of the stream has failed.
int
ferror(FILE *streamP)
{
    return ( (__c1_fdflags(streamP->__fd) & DF_ERR) != 0 );
}

// Clears the stream's end-of-file and error flags.
void
clearerr(FILE *streamP)
{
    __c1_fdclear(streamP->__fd);
}

#ifdef C1_FLUSH
// Writes the stream's buffer, a volume file's block, a host file's buffer
// under ufs(buffered), or the disk's track buffer, or every file's for NULL.
// Returns 0, or EOF with errno set.
// The other devices are not buffered.
int
fflush(FILE *streamP)
{
    return ( (__c1_fdflush((streamP?streamP->__fd:-1)) < 0)?EOF:0 );
}
#else
// Does nothing, since no stream is buffered.
// Returns 0.
int
fflush(FILE *streamP)
{
    return 0;
}
#endif

// Returns the stream's descriptor.
int
fileno(FILE *streamP)
{
    return streamP->__fd;
}

#ifdef __C1_UNGETC
// Pushes c, made an unsigned char, back onto the stream for the next read,
// one char at a time, and clears the end-of-file flag.
// Returns c, or EOF for EOF or a char already held.
int
ungetc(int c, FILE *streamP)
{
int fd;

    fd = streamP->__fd;
    if( (c == EOF) || (fd < 0) || (fd >= FOPEN_MAX) || __c1_ungot[fd] )
    {
        return EOF;
    }
    c = (unsigned char)c;
    __c1_ungot[fd] = (c | UNGOT);
    __c1_fdnoeof(fd);
    return c;
}
#endif

// Seeks the stream to its start and clears its error flag.
void
rewind(FILE *streamP)
{
    fseek(streamP, 0L, SEEK_SET);
    clearerr(streamP);
}

// Stores the stream's position in *posP, for fsetpos.
// Returns 0, or -1 with errno set.
int
fgetpos(FILE *streamP, fpos_t *posP)
{
long pos;

    pos = ftell(streamP);
    if( pos < 0 )
    {
        return -1;
    }
    *posP = pos;
    return 0;
}

// Seeks the stream to a position fgetpos gave.
// Returns 0, or -1 with errno set.
int
fsetpos(FILE *streamP, const fpos_t *posP)
{
    return fseek(streamP, *posP, SEEK_SET);
}

#ifdef __C1_FREOPEN
// Closes the stream, then opens nameP in the mode modeP on it.
// Returns the stream, or NULL with errno set.
// After a NULL return the stream is closed, except for a NULL name.
FILE *
freopen(const char *nameP, const char *modeP, FILE *streamP)
{
FILE *newP;
#ifndef __C1_NO_CONSOLE
int std;
#endif

    // A NULL name, which C99 gives to change the mode alone, is refused
    // with EINVAL, and the stream is left open.
    // The name "console" puts stdin, stdout or stderr back on its standard
    // descriptor, the console's.
    if( !nameP )
    {
        errno = EINVAL;
        return NULL;
    }
#ifndef __C1_NO_CONSOLE
    std = -1;
    if( streamP == stdin )
    {
        std = 0;
    }
    else if( streamP == stdout )
    {
        std = 1;
    }
    else if( streamP == stderr )
    {
        std = 2;
    }
#endif
    fclose(streamP);
#ifndef __C1_NO_CONSOLE
    if( strcmp(nameP, "console") == 0 )
    {
        if( std < 0 )
        {
            errno = EINVAL;
            return NULL;
        }
        streamP->__fd = std;
        return streamP;
    }
#endif
    newP = fopen(nameP, modeP);
    if( !newP )
    {
        return NULL;
    }
    streamP->__fd = newP->__fd;
    return streamP;
}
#endif

#ifdef __C1_SETVBUF
// Sets the stream's buffering mode, which acts where the stream buffers a
// file's block, or under ufs(buffered) a host file's chars.
// Returns 0, or -1 with errno EINVAL for a mode C does not name.
// The buffer is the library's, and bufP and size are not used.
int
setvbuf(FILE *streamP, char *bufP, int mode, size_t size)
{
    // C asks for this call before any other on the stream.
    // Should the write window be open on the stream all the same, its room
    // is ended, so the next fputc takes the slow path, which gives the
    // window back.
    if( ((mode != _IOFBF) && (mode != _IOLBF) && (mode != _IONBF))
        || (streamP->__fd < 0) || (streamP->__fd >= FOPEN_MAX) )
    {
        errno = EINVAL;
        return -1;
    }
    gBufMode[streamP->__fd] = mode;
#ifdef C1_WFAST
    if( streamP->__fd == __c1_wfd )
    {
        __c1_wend = __c1_wp;
    }
#endif
    return 0;
}

// Sets the stream's mode to _IOFBF with a buffer, or _IONBF for NULL.
void
setbuf(FILE *streamP, char *bufP)
{
    setvbuf(streamP, bufP, ( bufP?_IOFBF:_IONBF ), BUFSIZ);
}
#endif

// Opens a new file for update where tmpnam places temporaries, which is
// gone once it is closed, at the latest at the program's end.
// Returns its stream, or NULL with errno set.
FILE *
tmpfile(void)
{
// A volume's file is deleted at its close.
// A host file is deleted immediately, the Unix way, and its descriptor
// stays good, so nothing is left if the program is stopped.
#if defined(__C1_DEV_FS) || defined(__C1_DEV_UFS)
char name[L_tmpnam];
FILE *fP;
#ifdef __C1_DEV_UFS
int e;
#endif

    if( !tmpnam(name) )
    {
        errno = ENOENT;
        return NULL;
    }
    fP = fopen(name, "wb+");
#ifdef __C1_DEV_UFS
    if( fP && __c1_fdhost(fP->__fd) )
    {
        if( remove(name) < 0 )
        {
            e = errno;
            fclose(fP);
            errno = e;
            return NULL;
        }
        return fP;
    }
#endif
#ifdef __C1_DEV_FS
    if( fP )
    {
        __c1_fdtemp(fP->__fd);
    }
#endif
    return fP;
#else
    errno = ENODEV;
    return NULL;
#endif
}

// Writes errno's text on stderr, after sP and ": " when sP is a string
// with chars.
void
perror(const char *sP)
{
int e;

    e = errno;
    if( sP && *sP )
    {
        fputs(sP, stderr);
        fputs(": ", stderr);
    }
    fputs(strerror(e), stderr);
    fputc('\n', stderr);
}
