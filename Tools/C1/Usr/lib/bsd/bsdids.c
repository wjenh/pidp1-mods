// The user, group and process ids for the BSD compatibility package.
// The PDP-1 runs one program for one user, so every id is fixed and a
// call setting one succeeds without changing anything.

#include <unistd.h>

#define BSD_ID 1000             // the user and group of every call
#define BSD_PID 1               // the one process

// Returns the fixed user id.
uid_t
getuid(void)
{
    return BSD_ID;
}

// Returns the fixed user id.
uid_t
geteuid(void)
{
    return BSD_ID;
}

// Returns the fixed group id.
gid_t
getgid(void)
{
    return BSD_ID;
}

// Returns the fixed group id.
gid_t
getegid(void)
{
    return BSD_ID;
}

// Returns 0, success.
int
setuid(uid_t uid)
{
    (void)uid;
    return 0;
}

// Returns 0, success.
int
seteuid(uid_t euid)
{
    (void)euid;
    return 0;
}

// Returns 0, success.
int
setreuid(uid_t ruid, uid_t euid)
{
    (void)ruid;
    (void)euid;
    return 0;
}

// Returns 0, success.
int
setgid(gid_t gid)
{
    (void)gid;
    return 0;
}

// Returns 0, success.
int
setegid(gid_t egid)
{
    (void)egid;
    return 0;
}

// Returns 0, success.
int
setregid(gid_t rgid, gid_t egid)
{
    (void)rgid;
    (void)egid;
    return 0;
}

// Returns the fixed process id.
pid_t
getpid(void)
{
    return BSD_PID;
}
