#ifndef COMPAT_BSD_STAT_H
#define COMPAT_BSD_STAT_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here are the sys/stat.h replacements.
// stat() and the rest are functions on struct stat itself, not macros, so
// a program can take their address.
// c1's library has none to collide with.
// 16-Dec-2026 claude - comments cleaned for the release.
#pragma library(bsd)
#include <sys/types.h>

struct stat {
    dev_t     st_dev;       // ID of device containing file
    ino_t     st_ino;       // Inode number
    mode_t    st_mode;      // File type and mode
    nlink_t   st_nlink;     // Number of hard links
    uid_t     st_uid;       // User ID of owner
    gid_t     st_gid;       // Group ID of owner
    dev_t     st_rdev;      // Device ID (if special file)
    off_t     st_size;      // Total size, in bytes
    time_t    st_atime;     // Time of last access
    time_t    st_mtime;     // Time of last modification
    time_t    st_ctime;     // Time of last status change
};

/* File type bitmasks (octal) */
#define S_IFMT   0170000  /* Type of file mask */
#define S_IFIFO  0010000  /* Named pipe (FIFO) */
#define S_IFCHR  0020000  /* Character special */
#define S_IFDIR  0040000  /* Directory */
#define S_IFBLK  0060000  /* Block special */
#define S_IFREG  0100000  /* Regular file */
#define S_IFLNK  0120000  /* Symbolic link (4.1c/4.2BSD+) */
#define S_IFSOCK 0140000  /* Socket (4.1c/4.2BSD+) */

#define S_ISFIFO(m)  (((m) & S_IFMT) == S_IFIFO)
#define S_ISCHR(m)   (((m) & S_IFMT) == S_IFCHR)
#define S_ISDIR(m)   (((m) & S_IFMT) == S_IFDIR)
#define S_ISBLK(m)   (((m) & S_IFMT) == S_IFBLK)
#define S_ISREG(m)   (((m) & S_IFMT) == S_IFREG)
#define S_ISLNK(m)   (((m) & S_IFMT) == S_IFLNK)
#define S_ISSOCK(m)  (((m) & S_IFMT) == S_IFSOCK)

/* Permission & execution bits */
#define S_ISUID  0004000  /* Set user ID on execution */
#define S_ISGID  0002000  /* Set group ID on execution */
#define S_ISVTX  0001000  /* Save swapped text after use */
#define S_IREAD  0000400  /* Read permission, owner */
#define S_IWRITE 0000200  /* Write permission, owner */
#define S_IEXEC  0000100  /* Execute/search permission, owner */

/* Optional POSIX convenience macros (safe to include) */
#define S_IRWXU  0000700
#define S_IRUSR  0000400
#define S_IWUSR  0000200
#define S_IXUSR  0000100
#define S_IRWXG  0000070
#define S_IRGRP  0000040
#define S_IWGRP  0000020
#define S_IXGRP  0000010
#define S_IRWXO  0000007
#define S_IROTH  0000004
#define S_IWOTH  0000002
#define S_IXOTH  0000001

int stat(const char *path, struct stat *buf);
int fstat(int fd, struct stat *buf);
int chmod(const char *path, mode_t mode);
int mkdir(const char *path, mode_t mode);
mode_t umask(mode_t mask);

#endif
