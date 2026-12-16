#ifndef COMPAT_BSD_PWD_H
#define COMPAT_BSD_PWD_H
// This is a shim for the BSD addition.
// It just returns a fixed 'user' as the name, uid and gid of 100,
// real name of 'user', working directory as /tmp, and shell as 'none'.
// 16-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)
#include <sys/types.h>

struct passwd {
    char   *pw_name;    /* User's login name */
    char   *pw_passwd;  /* Encrypted password (stubbed) */
    uid_t   pw_uid;     /* User ID */
    gid_t   pw_gid;     /* Group ID */
    char   *pw_gecos;   /* User's real name / comment */
    char   *pw_dir;     /* Initial working directory */
    char   *pw_shell;   /* Initial shell program */
};

/* Core lookup functions */
struct passwd *getpwuid(uid_t uid);
struct passwd *getpwnam(const char *name);

/* User database iteration stubs */
struct passwd *getpwent(void);
void setpwent(void);
void endpwent(void);

#endif

