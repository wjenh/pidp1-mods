// The pwd.h functions.
// The PDP-1 has no password file, so every lookup returns one fixed
// struct passwd, a user named "user" whose home is /tmp.
// 16-Dec-2026 claude - headers added and comments cleaned for the release.
#include <pwd.h>

static int pw_slot;

static struct passwd dummy =
{
    "user",
    "user",
    100,
    100,
    "user",
    "/tmp",
    "none"
};

// Returns the fixed entry, whatever uid is.
struct passwd *
getpwuid(uid_t uid)
{
    return( &dummy );
}

// Returns the fixed entry, whatever name is.
struct passwd
*getpwnam(const char *name)
{
    return( &dummy );
}

// Returns the fixed entry on the first call after setpwent or endpwent,
// and NULL, the end of the file, after it.
struct passwd *
getpwent(void)
{
    if( pw_slot == 0 )
    {
        ++pw_slot;
        return( &dummy );
    }
    else
    {
        return(0);
    }
}

// Rewinds getpwent to the fixed entry.
void
setpwent(void)
{
    pw_slot = 0;
}

// Closes the password file, which here only rewinds getpwent.
void
endpwent(void)
{
    pw_slot = 0;
}


