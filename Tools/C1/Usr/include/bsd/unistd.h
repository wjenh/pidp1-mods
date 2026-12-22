#ifndef COMPAT_BSD_UNISTD_H
#define COMPAT_BSD_UNISTD_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here:
// usleep() and sleep(), getopt(), the user and process ids, and unlink().
// Each is a function, not a macro, so it can be used anywhere a call can,
// an if without braces or an expression included, and costs words only
// in a program that calls it.
// 16-Dec-2026 claude - comments cleaned for the release.
// 21-Dec-2026 claude - unlink() added.

#pragma library(bsd)

#include <sys/types.h>
#include_next <unistd.h>

// The delays wait on clock(), whose unit is the millisecond, so usleep
// rounds up to whole milliseconds.
// Both return 0.
int usleep(useconds_t usec);
unsigned int sleep(unsigned int seconds);

// The getopt() function and its globals
extern char *optarg;
extern int optind;
extern int opterr;
extern int optopt;
extern int optreset;

int getopt(int argc, char * const argv[], const char *optstring);

// The PDP-1 has one user and one process.
// The ids are fixed, and setting one succeeds, so error-checking wrappers
// don't abort.
uid_t getuid(void);
uid_t geteuid(void);
gid_t getgid(void);
gid_t getegid(void);
int setuid(uid_t uid);
int seteuid(uid_t euid);
int setreuid(uid_t ruid, uid_t euid);
int setgid(gid_t gid);
int setegid(gid_t egid);
int setregid(gid_t rgid, gid_t egid);
pid_t getpid(void);

// The login name, "user", as <pwd.h>'s.
char *getlogin(void);

// Ends the program as c1's _Exit() does, without the atexit functions.
// A stream's buffer is not written.
void _exit(int status);

// Removes a file as c1's remove() does, through the devices the program
// names.
// c1's files have no links, so the file's one name is its last.
// Returns 0, or -1 with errno set.
int unlink(const char *path);

#endif
