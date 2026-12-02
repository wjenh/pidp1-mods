// stream.c - c1's streams.
// A FILE is a descriptor (fd.c), with no buffer of its own (a volume's
// file has its block's, and a host file under ufs(buffered) a separate
// one), its end-of-file and error flags the descriptor's.
// There is one FILE a descriptor, so fopen's stream for descriptor fd is
// gFiles[fd].
// fopen's mode is C's ("r", "w", "a", then "+" and "b" in any order),
// text (O_TEXT) unless "b", which gives O_BINARY, a host file's PDP-1
// words (fcntl.h), then the device's options after a comma, which go to
// the driver.
// fprintf is printf.c's, through the same formatter.
//
// What C89 adds beside them is compiled into the calls above only for a
// program that names it (devices.c), so one that does not keeps its tape.
// These are ungetc's char, held per descriptor and read before the device
// (__C1_UNGETC), setvbuf's mode, a file's buffer written at each call for
// _IONBF and at each '\n' for _IOLBF (__C1_SETVBUF), and freopen's
// standard streams, which printf, puts, putchar and getchar then follow
// (__C1_FREOPEN).
// freopen keeps the stream and gives it the new descriptor, or for the
// name "console" a standard stream's own.
//

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// fd.c's.
int __c1_open(const char *nameP, int flags, const char *optP);
#if defined(__C1_DEV_FS) || defined(__C1_UFS_WBUF)
int __c1_fdputs(int fd, const char *sP, int n, int win);
#else
int __c1_fdputs(int fd, const char *sP, int n);
#endif
int __c1_fdflags(int fd);
void __c1_fdclear(int fd);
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
// A file whose writes are buffered, a volume's, or under ufs(buffered) a
// host's.
// fputc and fputs put its chars through fd.c's write window, and fflush
// and setvbuf's modes send its buffer.
#define C1_WFAST 1
int __c1_fdputc(int fd, int c);
int __c1_fdflush(int fd);
extern int __c1_wfd;            // fd.c's write window
extern char *__c1_wp;
extern char *__c1_wend;
extern int __c1_wtext;
#endif

#define DF_EOF 0100000          // fd.c's descriptor flags
#define DF_ERR 0200000

static FILE gFiles[FOPEN_MAX];

#ifdef __C1_UNGETC
#define UNGOT 01000             // marks a char held; 0 is none
int __c1_ungot[FOPEN_MAX];      // each descriptor's char pushed back
#endif

#ifdef __C1_SETVBUF
static int gBufMode[FOPEN_MAX]; // each descriptor's _IO mode, _IOFBF at 0
#endif

#if defined(__C1_SETVBUF) && defined(C1_WFAST)
#define C1_MODEFLUSH 1

// After c is written to the stream, send its buffer to the volume or the
// host when its mode says so, every char for _IONBF and '\n' for _IOLBF.
static void modeFlush(FILE *streamP, int c)
{
    int mode;

    mode = gBufMode[streamP->__fd];
    if( (mode == _IONBF) || ((mode == _IOLBF) && (c == '\n')) )
    {
        __c1_fdflush(streamP->__fd);
    }
}
#endif

// Open the device nameP as a stream, in the fopen mode modeP.
// Returns the stream, or NULL with errno set.
FILE *fopen(const char *nameP, const char *modeP)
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

// Close the stream.
// Returns 0, or EOF with errno set.
int fclose(FILE *streamP)
{
#ifdef __C1_UNGETC
    __c1_ungot[streamP->__fd] = 0;
#endif
#ifdef __C1_SETVBUF
    gBufMode[streamP->__fd] = _IOFBF;
#endif
    return ( (close(streamP->__fd) < 0)?EOF:0 );
}

// The next char of the stream, for a host or volume file from fd.c's read
// window while it is open on the stream's descriptor and holds one.
// Returns it, or EOF at the end of the input or on an error, which feof
// and ferror tell apart.
int fgetc(FILE *streamP)
{
    char c;

#ifdef __C1_UNGETC
    int held;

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

// fgetc.
int getc(FILE *streamP)
{
    return fgetc(streamP);
}

// Write c, made a char, to the stream.
// Returns it, or EOF on an error.
int fputc(int c, FILE *streamP)
{
    char ch;

    ch = c;
    // A file whose writes are buffered takes c into fd.c's write window
    // while it is open on the stream's descriptor and has room, else by
    // __c1_fdputc, which opens it.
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

// fputc.
int putc(int c, FILE *streamP)
{
    return fputc(c, streamP);
}

// Write s, without a newline, to the stream, as fputc a char at a time
// would.
// Returns 0, or EOF on an error.
int fputs(const char *sP, FILE *streamP)
{
    const char *endP;
#ifdef C1_MODEFLUSH
    int mode;

    mode = gBufMode[streamP->__fd];
#endif
    // s goes in one write, or, where setvbuf's mode flushes a file's
    // buffer, one a line under _IOLBF and one a char under _IONBF, each
    // flushed after it as fputc flushes after its char.
    // Under _IOFBF fd.c's write window takes the chars when it has room,
    // and is opened after a write.
    while( *sP )
    {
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

// Read up to count items of size chars into bufP.
// Returns the items read whole, fewer than count at the end of the input
// or on an error.
int fread(void *bufP, int size, int count, FILE *streamP)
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

// Write count items of size chars from bufP.
// Returns the items written whole.
int fwrite(const void *bufP, int size, int count, FILE *streamP)
{
    const char *pP;
    int want;
    int done;
    int n;

    if( (size <= 0) || (count <= 0) )
    {
        return 0;
    }
    pP = bufP;
    want = (size * count);
    done = 0;
    while( done < want )
    {
        n = write(streamP->__fd, (pP + done), (want - done));
        if( n <= 0 )
        {
            break;
        }
        done += n;
    }
#ifdef C1_MODEFLUSH
    // a line-buffered stream is flushed as at a '\n', more often than C
    // asks, which it allows
    if( done > 0 )
    {
        modeFlush(streamP, '\n');
    }
#endif
    return (done / size);
}

// Seek the stream (lseek).
// Returns 0, or -1 with errno set.
int fseek(FILE *streamP, long offset, int whence)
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

// The stream's position (lseek).
// Returns it, or -1 with errno set.
long ftell(FILE *streamP)
{
#ifdef __C1_UNGETC
    long pos;

    // a char pushed back is one before the device's position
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

// Nonzero once a read of the stream has found the end of its input.
int feof(FILE *streamP)
{
    return ( (__c1_fdflags(streamP->__fd) & DF_EOF) != 0 );
}

// Nonzero once a read or write of the stream has failed.
int ferror(FILE *streamP)
{
    return ( (__c1_fdflags(streamP->__fd) & DF_ERR) != 0 );
}

// Clear the stream's end-of-file and error flags.
void clearerr(FILE *streamP)
{
    __c1_fdclear(streamP->__fd);
}

#ifdef C1_WFAST
// Write a file's buffered block to its volume, or under ufs(buffered) send
// a host file's buffer to the host, every file's for a NULL stream; the
// devices are not buffered.
// Returns 0, or EOF with errno set.
int fflush(FILE *streamP)
{
    return ( (__c1_fdflush((streamP ? streamP->__fd : -1)) < 0) ? EOF : 0 );
}
#else
// Streams are not buffered, so there is nothing to do.
// Returns 0.
int fflush(FILE *streamP)
{
    return 0;
}
#endif

// The stream's descriptor.
int fileno(FILE *streamP)
{
    return streamP->__fd;
}

#ifdef __C1_UNGETC
// Push c back onto the stream, made an unsigned char, for the next read,
// one char at a time; the end-of-file flag is cleared.
// Returns c, or EOF for EOF or a char already held.
int ungetc(int c, FILE *streamP)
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

// Seek the stream to its start, its error flag cleared as well.
void rewind(FILE *streamP)
{
    fseek(streamP, 0L, SEEK_SET);
    clearerr(streamP);
}

// The stream's position into *posP, for fsetpos.
// Returns 0, or -1 with errno set.
int fgetpos(FILE *streamP, fpos_t *posP)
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

// Seek the stream to a position fgetpos gave.
// Returns 0, or -1 with errno set.
int fsetpos(FILE *streamP, const fpos_t *posP)
{
    return fseek(streamP, *posP, SEEK_SET);
}

#ifdef __C1_FREOPEN
// Close the stream, then open nameP in the mode modeP on it.
// Returns the stream, or NULL with errno set, the stream then closed but
// for a NULL name.
FILE *freopen(const char *nameP, const char *modeP, FILE *streamP)
{
    FILE *newP;
    int std;

    // A NULL name, which C99 gives to change the mode alone, is refused
    // (EINVAL), the stream left open.
    // The name "console" puts stdin, stdout or stderr back on its standard
    // descriptor, the console's.
    if( !nameP )
    {
        errno = EINVAL;
        return NULL;
    }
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
    fclose(streamP);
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
// Set the stream's buffering mode, honored where the stream buffers a
// file's block, or under ufs(buffered) a host file's chars.
// The buffer is the library's, bufP and size not used.
// Returns 0, or -1 with errno EINVAL for a mode C does not name.
int setvbuf(FILE *streamP, char *bufP, int mode, size_t size)
{
    // C asks for the call before any other on the stream; should the write
    // window be open on it all the same, its room is ended, so the next
    // fputc takes the slow path, which gives the window back.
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

// setvbuf's _IOFBF with a buffer, _IONBF for NULL.
void setbuf(FILE *streamP, char *bufP)
{
    setvbuf(streamP, bufP, ( bufP?_IOFBF:_IONBF ), BUFSIZ);
}
#endif

// A new file for update in the temporaries' place (tmpnam's), gone once
// it is closed, at the latest at the program's end.
// Returns its stream, or NULL with errno set.
FILE *tmpfile(void)
{
    // A volume's file is deleted at its close, a host file at once, the
    // Unix way, its descriptor still good, so nothing is left if the
    // program is stopped.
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

// Write errno's text on stderr, after sP and ": " when sP is a string with
// chars.
void perror(const char *sP)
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
