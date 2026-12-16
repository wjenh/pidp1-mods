// stat() and its neighbors for the BSD compatibility package, emulated on
// c1's files, which have no modes, owners, links or directories.
// stat() opens the name for reading through c1's fopen, so it reaches the
// devices the program's #pragma device names, as the program's fopen
// would.
// A file that opens is a regular file, its size counted by reading to its
// end, its times the time of the call.
// fstat() asks the descriptor itself.
// One that cannot seek is a character device, as the console is, and a
// file's size is its end by lseek.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <errno.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#define BSD_ID 1000                         // the user and group, as getuid's
#define BSD_FILE_MODE (S_IFREG | 0644)
#define BSD_DEVICE_MODE (S_IFCHR | 0666)
#define BSD_UMASK 0022                      // umask's first value, BSD's usual

static mode_t gUmask = BSD_UMASK;

// Fills *sbP with the fields every file shares, one link, the fixed owner,
// and the time of the call, 0 when the clock gives none.
static void
fillCommon(struct stat *sbP, mode_t mode, off_t size)
{
time_t now;

    now = time(NULL);
    if( now == (time_t)-1 )
    {
        now = 0;
    }
    sbP->st_dev = 0;
    sbP->st_ino = 0;
    sbP->st_mode = mode;
    sbP->st_nlink = 1;
    sbP->st_uid = BSD_ID;
    sbP->st_gid = BSD_ID;
    sbP->st_rdev = 0;
    sbP->st_size = size;
    sbP->st_atime = now;
    sbP->st_mtime = now;
    sbP->st_ctime = now;
}

// Fills *sbP for the file pathP names.
// Returns 0, or -1 with errno from fopen when the file does not open.
int
stat(const char *pathP, struct stat *sbP)
{
FILE *fP;
off_t size;

    fP = fopen(pathP, "r");
    if( !fP )
    {
        return -1;
    }
    size = 0;
    while( getc(fP) != EOF )
    {
        size++;
    }
    fclose(fP);
    fillCommon(sbP, BSD_FILE_MODE, size);
    return 0;
}

// Fills *sbP for the open descriptor fd, its position left where it was.
// Returns 0, or -1 with errno EBADF when fd is not open.
int
fstat(int fd, struct stat *sbP)
{
off_t here;
off_t end;

    here = lseek(fd, 0L, SEEK_CUR);
    if( here < 0 )
    {
        // A device that cannot seek, the console included, is a
        // character device.
        // Any other failure is the descriptor's.
        if( errno != ESPIPE )
        {
            return -1;
        }
        fillCommon(sbP, BSD_DEVICE_MODE, 0L);
        return 0;
    }
    end = lseek(fd, 0L, SEEK_END);
    lseek(fd, here, SEEK_SET);
    if( end < 0 )
    {
        return -1;
    }
    fillCommon(sbP, BSD_FILE_MODE, end);
    return 0;
}

// Succeeds for a file that opens, since there are no modes to change.
// Returns 0, or -1 with errno from fopen.
int
chmod(const char *pathP, mode_t mode)
{
FILE *fP;

    (void)mode;
    fP = fopen(pathP, "r");
    if( !fP )
    {
        return -1;
    }
    fclose(fP);
    return 0;
}

// Fails, since c1's volumes have no directories.
// Returns -1 with errno EACCES.
int
mkdir(const char *pathP, mode_t mode)
{
    (void)pathP;
    (void)mode;
    errno = EACCES;
    return -1;
}

// Keeps mask, which nothing here consults.
// Returns the mask before.
mode_t
umask(mode_t mask)
{
mode_t old;

    old = gUmask;
    gUmask = (mask & 0777);
    return old;
}
