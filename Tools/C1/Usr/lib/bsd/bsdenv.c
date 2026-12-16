// The environment, the login name, the program's name and _exit() for the
// BSD compatibility package.
// The PDP-1 has no environment and one user, so the values are fixed, the
// user's as <pwd.h>'s.
// getenv() here replaces c1's, which returns NULL for every name, as a
// package's definition does.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// The program's name, which c1 gives a package's files.
#ifdef __C1_PROG_NAME
#define PROG_NAME __C1_PROG_NAME
#else
#define PROG_NAME "prog"
#endif

static const struct
{
    const char *nameP;
    const char *valueP;
} gEnv[] =
{
    { "TERM", "vt100" },
    { "HOME", "." },
    { "USER", "user" },
    { "LOGNAME", "user" },
    { NULL, NULL }
};

// Returns the environment's fixed value for nameP, or NULL for a name it
// does not have.
char *
getenv(const char *nameP)
{
int i;

    for( i = 0; gEnv[i].nameP; i++ )
    {
        if( strcmp(gEnv[i].nameP, nameP) == 0 )
        {
            return (char *)gEnv[i].valueP;
        }
    }
    return NULL;
}

// Returns the login name, "user".
char *
getlogin(void)
{
    return (char *)"user";
}

// Returns the program's name.
const char *
getprogname(void)
{
    return PROG_NAME;
}

// Ends the program as _Exit() does, the atexit functions not run.
void
_exit(int status)
{
    _Exit(status);
}
