// The environment, the login name, the program's name and _exit() for the
// BSD compatibility package.
// The PDP-1 has no environment and one user, so the values are fixed, the
// user's as <pwd.h>'s.
// A name given a value by the program's command line, by c1's -env or by a
// #pragma env takes that value first, so a BSD program's pragma file can set
// TERM or USER.
// getenv() here replaces c1's, which has the values given alone, as a
// package's definition does.
//
// 16-Dec-2026 claude - comments cleaned for the release.
// 19-Dec-2026 claude - comments cleaned for the release.
// 30-Dec-2026 claude - the command line's settings first.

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

#ifdef __C1_ENV
// The names and values the program's #pragma env lines and -env give, each name
// followed by its value, as c1 defines __C1_ENV for c1's getenv, which this
// one replaces.
static const char *const gEnvPairs[] = { __C1_ENV, NULL };
#endif

#ifdef __C1_ARGS_ENV
// The library's search of the settings on the command line (Lib/args.c).
char *__c1_argsenv(const char *nameP);
#endif

// Returns the value the command line sets for nameP, else the value -env or
// a #pragma env gives, else the environment's fixed value, or NULL for a name
// with none.
char *
getenv(const char *nameP)
{
#ifdef __C1_ARGS_ENV
char *valueP;
#endif
int i;

#ifdef __C1_ARGS_ENV
    valueP = __c1_argsenv(nameP);
    if( valueP )
    {
        return valueP;
    }
#endif
#ifdef __C1_ENV
    for( i = 0; gEnvPairs[i]; i += 2 )
    {
        if( strcmp(gEnvPairs[i], nameP) == 0 )
        {
            return (char *)gEnvPairs[i + 1];
        }
    }
#endif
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
