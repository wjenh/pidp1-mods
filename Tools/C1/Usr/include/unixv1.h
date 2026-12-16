/* unixv1.h - Unix V1's file system on the IBM 1301, the unixv1 package.

   A program reads and writes the files of a Unix V1 file system on a 1301
   module.
   It is the file system the PDP-1 Unix V1 kernel mounts as dskM and its
   mkfs makes, and the one the host's v0fs makes and reads.
   Including this names the package.

   The program names the disk by #pragma device(disk).
   The package reaches the module through c1's raw disk, a block a 64-word
   record, twelve a track.
   A volume is mounted from a raw disk name.
   "disk:M" is module M whole, the kernel's dskM.
   "disk:M:F-L" is a file system from track F, which the kernel mounts only
   when F is 0.
   Mount refuses with EIO a layout other than twelve 64-word records a
   track, or a system block whose layout does not fit the range.

   Every call returns -1 and sets errno on failure.
   Mount returns a volume, and open and creat a descriptor, 0 or more.
   The descriptors are the package's, not c1's file descriptors.
   Paths start at the volume's root, with or without a leading "/".
   There is no current directory.
   A name keeps its first eight chars, as V1's kernel does.
   "." and ".." are entries like any other.
   The package acts as the super-user and checks no permission.
   A new file's or directory's uid is unixv1_setuid's, 0 at the start.
   A V1 byte is half a word, a c1 char, so a file's bytes are its chars
   with nothing converted.
   A file holds at most 57,344 bytes.
   Open takes V1's modes, 0 read, 1 write, 2 both.
   Creat makes a file with V1's mode bits, or empties one that exists,
   keeping its mode, and opens it for writing.
   A directory opens for reading only, its entries read as struct
   unixv1_dirent, 16 chars each.
   A special file can be listed and stat'ed, but open fails on it with ENODEV.
   Unlink removes a name.
   The file is freed at its last link, or at its last close when it is open.
   A directory is removed by rmdir alone, once only its "." and ".." are left.
   Link refuses a directory with EPERM.
   A file's times are set from time() less 946,684,800, seconds since
   00:00, 1 January 2000, as the kernel keeps them.
   When time() gives (time_t)-1 they are left as they were.

   A block read takes its whole track into a 768-word track cache.
   Writes are held, at most four blocks, and written a record each in the
   kernel's order, which is data, zeros, indirect blocks, the map, i-nodes,
   then directories.
   They are written at close, sync and umount, when a fifth block would be
   held, and at the program's end through atexit.
   Mkfs lays a file system out as the kernel's mkfs does.
   It makes one i-node block for each 64 blocks, 9 to 1,023, and the root
   "rw r-", owned by the super-user.

   UNIXV1_NVOL volumes can be mounted simultaneously and UNIXV1_NFILE files
   open, 4 and 8 unless defined before this file is included.
   Give either on the command line, as -DUNIXV1_NFILE=12, so the package's
   files see it too.
   A device mounted twice is not detected, and neither is mkfs of a
   mounted one.
   Two defines are for testing only, given on the command line.
   UNIXV1_TEST_NOFREE leaves a freed block out of the map.
   UNIXV1_TEST_NOATEXIT leaves out the flush at the program's end.

   10-Dec-2026 Claude - written.
   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _UNIXV1_H
#define _UNIXV1_H

#pragma library(unixv1)

#include <errno.h>

#ifndef UNIXV1_NVOL
#define UNIXV1_NVOL 4
#endif
#ifndef UNIXV1_NFILE
#define UNIXV1_NFILE 8
#endif

// The errors <errno.h> lacks, at glibc's numbers.
#ifndef EPERM
#define EPERM 1             /* a directory cannot be linked */
#endif
#ifndef ENOTDIR
#define ENOTDIR 20          /* a name on the way is not a directory */
#endif
#ifndef EISDIR
#define EISDIR 21           /* a directory where a file is needed */
#endif
#ifndef ENOTEMPTY
#define ENOTEMPTY 39        /* the directory holds more than . and .. */
#endif

// An i-node's flags word, V1's.
#define UNIXV1_IUSED 0400000
#define UNIXV1_ILARGE 0200000
#define UNIXV1_ISUID 0200   /* u, set-uid and executable */
#define UNIXV1_IEXEC 0100   /* x */
#define UNIXV1_ISPECIAL 040
#define UNIXV1_IDIR 020
#define UNIXV1_IREAD 010    /* the owner's read */
#define UNIXV1_IWRITE 04    /* the owner's write */
#define UNIXV1_IOREAD 02    /* the others' read */
#define UNIXV1_IOWRITE 01   /* the others' write */

// A file's i-node as stat and fstat give it.
struct unixv1_stat
{
    unsigned st_ino;
    unsigned st_flags;          // UNIXV1_I...
    unsigned st_addr[7];        // the block numbers, a large file's its indirect blocks
    unsigned st_uid;
    int st_nlink;
    unsigned st_size;           // in bytes
    unsigned st_uniq;
    unsigned long st_mtime;     // seconds since 00:00, 1 January 2000
    unsigned long st_ctime;
};

// A directory's entry, 16 chars, as a read of a directory gives it.
// d_ino is 0 for a free entry.
// The name, d_name, is padded with spaces, with no 0 at its end.
struct unixv1_dirent
{
    unsigned d_ino;
    char d_name[8];
    unsigned d_uniq;
    unsigned d_zero[2];
};

int unixv1_mount(const char *dev);
int unixv1_umount(int vol);
int unixv1_sync(int vol);
int unixv1_mkfs(const char *dev, unsigned blocks);
void unixv1_setuid(unsigned uid);

int unixv1_open(int vol, const char *path, int mode);
int unixv1_creat(int vol, const char *path, unsigned mode);
int unixv1_read(int fd, void *buf, int count);
int unixv1_write(int fd, const void *buf, int count);
long unixv1_seek(int fd, long offset, int whence);
int unixv1_close(int fd);

int unixv1_link(int vol, const char *oldPath, const char *newPath);
int unixv1_unlink(int vol, const char *path);
int unixv1_mkdir(int vol, const char *path, unsigned mode);
int unixv1_rmdir(int vol, const char *path);
int unixv1_chmod(int vol, const char *path, unsigned mode);
int unixv1_chown(int vol, const char *path, unsigned uid);
int unixv1_stat(int vol, const char *path, struct unixv1_stat *stP);
int unixv1_fstat(int fd, struct unixv1_stat *stP);

#endif
