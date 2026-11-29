/*
 * This is a nonstandard IOT to allow the Unix V1 implementation and the c1 C compiler
 * to access host files from within the PDP-1 emulator.
 * Using it is not portable to other PDP-1 emulator implementations.
 *
 * There are 6 subcommands.
 * IOT 0040 open - open or create a host file
 *   address of a FileOpenBlock in IO, the file fd returned in IO
 * IOT 0140 close - close an open file
 *   the file fd in IO, status returned in IO
 * IOT 0240 delete - delete a host file
 *   address of a FileOpenBlock in IO, status returned in IO
 * IOT 0340 read - read from an open file
 *   address of a FileAccessBlock in IO, the bytes read returned in IO, 0 at end of file
 * IOT 0440 write - write to an open file
 *   address of a FileAccessBlock in IO, the bytes written returned in IO
 * IOT 0540 seek - lseek within an open file
 *   address of a FileSeekBlock in IO, the resulting position returned in AC and IO,
 *   IO holding the high 17 bits, AC the low 18 bits.
 *   A success return will always result in a positive IO, negative is an error.
 *
 * The transfer lengths are always in bytes, proper conversion from
 * Unix bytes to PDP-1 bytes is done.
 * A read or a write moves at most MAXXFER bytes, more is UFS_ERR_TOOBIG.
 * This IOT always completes immediately, i and C do nothing and if set,
 * a completion pulse will be issued automatically.
 * There is also no memory transfer delay time.
 *
 * 29-Nov-2026 - fix some byte/word errors and status returns.
 *
 */
#include <unistd.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>

#include "iotHandler.h"
#include "ufsdefs.h"

//#define DOLOGGING
#include "iotLogger.h"
#define LOG_START 0
#define LOG_STOP 0
#define LOG_OPEN 0
#define LOG_CLOSE 0
#define LOG_DELETE 0
#define LOG_READ 0
#define LOG_WRITE 0
#define LOG_SEEK 0
#define LOG_MEM 0

#define MAXFILES 10         // most files open at one time
#define MAXXFER 16384       // max bytes for a read or a write, 8192 PDP-1 words
#define MAXSEEK 0377777777777L  // largest seek position the block's 35 bits can hold

// The fields are explicitly 32 bits just in case some random compiler thinks otherwise
typedef struct {
    uint32_t mode;          // used for open only, same values as fcntl O_x
    uint32_t permissions;   // used for create only, an open mode
    uint32_t name;          // the address of the file name, packed 9-bit ascii, null terminated
    } FileOpenBlock, *FileOpenBlockP;

// For a read, the length is the maximum number of bytes to read, fewer can be returned.
// For a write, it is the number of bytes to write.
// Bytes are packed 2 per 18-bit word, byte 0 in the high 9 bits, byte 1 in the low 9 bits.
typedef struct {
    uint32_t fd;            // the fd assigned from the open call
    uint32_t buffer;        // the address of the buffer to read/write from
    uint32_t length;        // see above
    } FileAccessBlock, *FileAccessBlockP;

// Passed to a seek command.
// The seek address is a positive 35 bit value, 34,359,738,368 bytes.
// The high bit, bit 0 in high, below, using DEC silly numbering
// specifies if the address is a positive value or a negative value.
// This is NOT the same as a 1's or 2's complement number!
// It is packed in 2 PDP-1 18-bit words.
// Should be enough.
// On success the resulting position is written back into IO and AC, low 18 bits in AC,
// high 17 bits in IO.
typedef struct {
    uint32_t fd;            // the fd assigned from the open call
    uint32_t mode;          // UFS_SEEK_SET, _CUR, _END, same as lseek()
    int32_t high;           // high 18 bits of the lseek address
    uint32_t low;           // low 18 bits of the lseek address
    } FileSeekBlock, *FileSeekBlockP;

static bool initialized = false;

static int fds[MAXFILES];   // all we keep after a file is opened

static bool readMem(PDP1P pdp1P, int from, void *destP, int words);
static bool writeMem(PDP1P pdp1P, void *srcP, int to, int words);
static bool addFd(int fd);
static bool removeFd(int fd);
static bool hasFd(int fd);
static int mapMode(uint32_t mode);
static int mapErrno(int hostErr, int otherErr);
bool packBytes(PDP1P pdp1P, int from, char *destP, int bytes);
bool unpackBytes(PDP1P pdp1P, char *srcP, int to, int bytes);

extern char *getFileName(PDP1P pdp1P, unsigned int addr, char *bufP, size_t bufLen);

// Called when the emulator transitions to run state.
// If this is the first call, Mark all files as closed.
// If already called, close all open files and mark as closed.
// When a program is restarted, it should not see open files from
// its previous run.
void
iotStart()
{
int i;

    iotCondLog(LOG_START, "UFS start, initialized %d.\n", initialized);
    if( !initialized )
    {
        initialized = true;
        for( i = 0; i < MAXFILES; ++i )
        {
            fds[i] = -1;        // nothing open
        }
    }
    else
    {
        for( i = 0; i < MAXFILES; ++i )
        {
            if( fds[i] != -1 )
            {
                close( fds[i] );
                fds[i] = -1;
            }
        }
    }
}

int
iotHandler(PDP1 *pdp1P, int dev, int pulse, int completion)
{
int cmd;
int fd;
int mode;
int err;
long got;
off_t pos;
uint32_t posWords[2];

FileOpenBlock fob;
FileAccessBlock fab;
FileSeekBlock fsb;

char str[512];
char buffer[MAXXFER];

    if( pulse )
    {
        return(1);
    }

    err = UFS_ERR_NONE;
    // get the command from the iot instruction
    cmd = (MB(pdp1P) >> 6) & 077;

    switch( cmd )
    {
    case 00:        // open
        if( readMem(pdp1P, IO(pdp1P), &fob, sizeof(fob)/sizeof(uint32_t)) )
        {
            if( !getFileName(pdp1P, fob.name, str, sizeof(str)) )
            {
                err = UFS_ERR_NAME;
                iotCondLog(LOG_OPEN, "File open failed, bad name.\n");
            }
            else
            {
//#if LOG_OPEN
                iotCondLog(LOG_OPEN, "File '%s' open, cwd '%s'\n", str, getcwd(buffer, sizeof(buffer)));
//#endif
                if( (mode = mapMode(fob.mode)) < 0 )
                {
                    err = UFS_ERR_MODE;
                    iotCondLog(LOG_OPEN, "File '%s' open failed, bad mode %d.\n", str, fob.mode);
                }
                else if( (fd = open(str, mode, fob.permissions)) < 0 )
                {
                    err = mapErrno(errno, UFS_ERR_OPEN);
                    iotCondLog(LOG_OPEN, "File '%s' open failed, %s.\n", str, strerror(errno));
                }
                else
                {
                    if( addFd(fd) )
                    {
                        err = fd;       // for no error, IO has the fd
                        iotCondLog(LOG_OPEN, "File '%s' opened as %d.\n", str, fd);
                    }
                    else
                    {
                        err =  UFS_ERR_TOOMANY;
                        iotCondLog(LOG_OPEN, "File '%s' open failed, too many open.\n", str);
                        close(fd);
                    }
                }
            }
        }
        else
        {
            err = UFS_ERR_ADDR;
            iotCondLog(LOG_OPEN, "File  open failed, bad fob address.\n");
        }
        break;

    case 01:        // close
        fd = IO(pdp1P);
        if( !removeFd(fd) )
        {
            err = UFS_ERR_NOFILE;
            iotCondLog(LOG_CLOSE, "File %d close failed, no such fd.\n", fd);
        }
        else
        {
            close(fd);
            iotCondLog(LOG_CLOSE, "File %d closed.\n", fd);
        }
        break;

    case 02:        // delete
        if( readMem(pdp1P, IO(pdp1P), &fob, sizeof(fob)/sizeof(uint32_t)) )
        {
            if( !getFileName(pdp1P, fob.name, str, sizeof(str)) )
            {
                err = UFS_ERR_NAME;
                iotCondLog(LOG_DELETE, "File delete failed, bad name.\n");
            }
            else
            {
                if( remove(str) )
                {
                    err = mapErrno(errno, UFS_ERR_ACCESS);
                    iotCondLog(LOG_DELETE, "File '%s' delete failed, %s.\n", str, strerror(errno));
                }
                else
                {
                    err = UFS_ERR_NONE;
                    iotCondLog(LOG_DELETE, "File '%s' deleted.\n", str);
                }
            }
        }
        else
        {
            err = UFS_ERR_ADDR;
            iotCondLog(LOG_DELETE, "File delete failed, bad fob address.\n");
        }
        break;

    case 03:            // read
        if( readMem(pdp1P, IO(pdp1P), &fab, sizeof(fab)/sizeof(uint32_t)) )
        {
            if( fab.length > MAXXFER )
            {
                err = UFS_ERR_TOOBIG;
                iotCondLog(LOG_READ, "File %d read transfer bytes %d too large.\n", fab.fd, fab.length);
            }
            else if( (fab.buffer + ((fab.length + 1)/2)) > MAXMEM )
            {
                err = UFS_ERR_ADDR;
                iotCondLog(LOG_READ, "File %d read buffer %d runs past memory.\n", fab.fd, fab.buffer);
            }
            else if( hasFd(fab.fd) )
            {
                iotCondLog(LOG_READ, "File %d read %d bytes to %d.\n", fab.fd, fab.length, fab.buffer);
                if( (got = read(fab.fd, buffer, fab.length)) < 0 )
                {
                    err = UFS_ERR_ACCESS;
                    iotCondLog(LOG_READ, "File %d read failed.\n", fab.fd);
                }
                else
                {
                    unpackBytes(pdp1P, buffer, fab.buffer, got);
                    err = got;          // for no error, the bytes we read, 0 at end of file
                    iotCondLog(LOG_READ, "File %d read %ld bytes.\n", fab.fd, got);
                }
            }
            else
            {
                err = UFS_ERR_NOFILE;
                iotCondLog(LOG_READ, "File %d read fd not found.\n", fab.fd);
            }
        }
        else
        {
            err = UFS_ERR_ADDR;
            iotCondLog(LOG_READ, "File read failed, bad fab address.\n");
        }
        break;

    case 04:            // write
        if( readMem(pdp1P, IO(pdp1P), &fab, sizeof(fab)/sizeof(uint32_t)) )
        {
            // buffer holds MAXXFER bytes, so a longer write would overrun the host's stack
            if( fab.length > MAXXFER )
            {
                err = UFS_ERR_TOOBIG;
                iotCondLog(LOG_WRITE, "File %d write transfer bytes %d too large.\n", fab.fd, fab.length);
            }
            else if( (fab.buffer + ((fab.length + 1)/2)) > MAXMEM )
            {
                err = UFS_ERR_ADDR;
                iotCondLog(LOG_WRITE, "File %d write buffer %d runs past memory.\n", fab.fd, fab.buffer);
            }
            else if( hasFd(fab.fd) )
            {
                if( packBytes(pdp1P, fab.buffer, buffer, fab.length) )
                {
                    if( (got = write(fab.fd, buffer, fab.length)) < 0 )
                    {
                        iotCondLog(LOG_WRITE, "File %d failed.\n", fab.fd);
                        err = UFS_ERR_ACCESS;
                    }
                    else
                    {
                        iotCondLog(LOG_WRITE, "File %d write %d bytes from %d.\n", fab.fd, fab.length, fab.buffer);
                        err = got;          // for no error, the bytes we wrote
                    }
                }
                else
                {
                    iotCondLog(LOG_WRITE, "File %d write buffer load failed.\n", fab.fd);
                    err = UFS_ERR_ADDR;
                }
            }
            else
            {
                iotCondLog(LOG_WRITE, "File %d write fd not found.\n", fab.fd);
                err = UFS_ERR_NOFILE;
            }
        }
        else
        {
            err = UFS_ERR_ADDR;
            iotCondLog(LOG_WRITE, "File write failed, bad fab address.\n");
        }
        break;

    case 05:            // seek
        if( readMem(pdp1P, IO(pdp1P), &fsb, sizeof(fsb)/sizeof(uint32_t)) )
        {
            if( hasFd(fsb.fd) )
            {
                switch( fsb.mode )
                {
                case UFS_SEEK_SET:
                    mode = SEEK_SET;
                    break;
                case UFS_SEEK_CUR:
                    mode = SEEK_CUR;
                    break;
                case UFS_SEEK_END:
                    mode = SEEK_END;
                    break;
                default:
                    err = UFS_ERR_SEEK;
                    break;
                }

                if( err == UFS_ERR_NONE )
                {
                    // widen before the shift, an int would overflow from a high word of 020000
                    pos = (((off_t)(fsb.high & 0377777)) << 18) | (fsb.low & 0777777);
                    if( fsb.high & 0400000 )
                    {
                        pos = -pos;
                    }

                    if( (pos = lseek(fsb.fd, pos, mode)) < 0 )
                    {
                        err = UFS_ERR_SEEK;
                        iotCondLog(LOG_SEEK, "File %d lseek whence %d failed.\n", fsb.fd, mode);
                    }
                    else if( pos > MAXSEEK )
                    {
                        // the host may go where the block cannot say, so report it rather than truncate
                        err = UFS_ERR_SEEK;
                        iotCondLog(LOG_SEEK, "File %d lseek to %ld past 35 bits.\n", fsb.fd, (long)pos);
                    }
                    else
                    {
                        // An error still sets the high bit, we don't set it here.
                        err = (pos >> 18) & 0377777;    // will be copied into IO on return
                        AC(pdp1P) = pos & 0777777;
                        iotCondLog(LOG_SEEK, "File %d lseek to %ld.\n", fsb.fd, (long)pos);
                    }
                }
            }
            else
            {
                err = UFS_ERR_NOFILE;
                iotCondLog(LOG_SEEK, "File %d seek fd not found.\n", fsb.fd);
            }
        }
        else
        {
            err = UFS_ERR_ADDR;
            iotCondLog(LOG_SEEK, "File seek failed, bad fsb address.\n");
        }
        break;

    default:
        err = UFS_ERR_ILLEGAL;
        break;
    }

    if( completion )
    {
        IOCOMPLETE(pdp1P);                  // no completion supported, ignore it
    }

    IO(pdp1P) = err;
    return(1);
}

// Read words from PDP-1 core into our memory.
// The count is in PDP-1 words.
// Each word is the low 18 bits in a 32 bit C word.
// True for success, false for out-of-bounds.
bool
readMem(PDP1P pdp1P, int from, void *destP, int words)
{
    iotCondLog(LOG_MEM, "readMem of %d words from %d.\n", words, from);
    if( (from + words) > MAXMEM )
    {
        return(false);
    }

    memcpy(destP, pdp1P->core + from, words * sizeof(uint32_t));
    return(true);
}

// Write words from our memory to PDP-1 core.
// The count is in PDP-1 words.
// Each word is the low 18 bits in a 32 bit C word.
// True for success, false for out-of-bounds.
bool
writeMem(PDP1P pdp1P, void *srcP, int to, int words)
{
    iotCondLog(LOG_MEM, "writeMem of %d words to %d.\n", words, to);
    if( (to + words) > MAXMEM )
    {
        return(false);
    }

    memcpy(pdp1P->core + to, srcP, words * sizeof(uint32_t));
    return(true);
}

// Pack PDP-1 words into a C byte buffer, 2 bytes per word.
// Bytes are 9-bit fields in the 18-bit PDP-1 word, low byte
// in the high 9 bits, next byte in the low 9 bits.
// True for success, false for out-of-bounds.
bool
packBytes(PDP1P pdp1P, int from, char *destP, int bytes)
{
uint32_t word;

    if( (from + ((bytes + 1)/2)) > MAXMEM )
    {
        return(false);
    }

    while( bytes > 0 )
    {
        word = pdp1P->core[from++];
        *destP++ = (word >> 9) & 0xFF;
        if( --bytes > 0 )
        {
            *destP++ = word & 0xFF;
            --bytes;
        }
    }

    return(true);
}

// Unpack a C byte buffer into PDP-1 words, 2 bytes per word.
// Bytes are 9-bit fields in the 18-bit PDP-1 word, low byte
// in the high 9 bits, next byte in the low 9 bits.
// If bytes is not full words, pad the last low 9-bit byte with 0.
// True for success, false for out-of-bounds.
bool
unpackBytes(PDP1P pdp1P, char *srcP, int to, int bytes)
{
uint32_t word;

    if( (to + (bytes + 1)/2) > MAXMEM )
    {
        return(false);
    }

    // mask before shifting: char may be signed, and a negative shift is undefined
    while( bytes > 0 )
    {
        word = ((*srcP++ & 0377) << 9);
        if( --bytes > 0 )
        {
            word |= (*srcP++ & 0377);
            --bytes;
        }

        pdp1P->core[to++] = word;
    }

    return(true);
}

// Scan the fds table, mark the passed fd as invalid if found.
// Return true on success, false if the fd is not in the table.
bool
removeFd(int fd)
{
int i;

    for( i = 0; i < MAXFILES; ++i )
    {
        if( fds[i] == fd )
        {
            fds[i] = -1;
            return(true);
        }
    }

    return(false);
}

// Scan the fds table, find an open slot and add the passed fd.
// Return true on success, false if there is no free slot.
bool
addFd(int fd)
{
int i;

    for( i = 0; i < MAXFILES; ++i )
    {
        if( fds[i] == -1 )
        {
            fds[i] = fd;
            return(true);
        }
    }

    return(false);
}

// Scan the fds table, see if the passed fd is in it.
// Return true on success, false if not.
bool
hasFd(int fd)
{
int i;

    for( i = 0; i < MAXFILES; ++i )
    {
        if( fds[i] == fd )
        {
            return(true);
        }
    }

    return(false);
}

// Map a set of UFS_MODE bits to the Unix O_x bits.
// Returns -1 for invalid flags.
int
mapMode(uint32_t mode)
{
int umode;

    umode = O_RDONLY;

    switch( mode & 03 )
    {
    case UFS_MODE_RDONLY:
        umode = O_RDONLY;
        break;

    case UFS_MODE_WRONLY:
        umode = O_WRONLY;
        break;

    case UFS_MODE_RDWR:
        umode = O_RDWR;
        break;

    default:
        return( -1 );
    }

    if( mode & UFS_MODE_CREAT )
    {
        umode |= O_CREAT;
    }

    if( mode & UFS_MODE_APPEND )
    {
        umode |= O_APPEND;
    }

    if( mode & UFS_MODE_TRUNC )
    {
        umode |= O_TRUNC;
    }

    return( umode );
}

// Map a host errno from open() or remove() to a UFS error, so the PDP-1 side can tell
// a missing file from a protected one.
// Returns UFS_ERR_NOFILE, UFS_ERR_ACCESS or UFS_ERR_EXIST, else otherErr.
int
mapErrno(int hostErr, int otherErr)
{
    switch( hostErr )
    {
    case ENOENT:
    case ENOTDIR:
        return( UFS_ERR_NOFILE );

    case EACCES:
    case EPERM:
    case EROFS:
    case EISDIR:
        return( UFS_ERR_ACCESS );

    case EEXIST:
        return( UFS_ERR_EXIST );

    default:
        return( otherErr );
    }
}
