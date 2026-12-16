// strtonum() for the BSD compatibility package, its bounds and value long
// rather than BSD's long long, which c1 does not have.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <stdlib.h>
#include <errno.h>
#include <limits.h>

// Converts the decimal number sP, which must be all of the string, when it
// is within minval to maxval.
// Returns it with *errstrPP NULL, else 0 with *errstrPP set as the Notes
// say.
// Notes:
// - *errstrPP is "invalid", errno EINVAL, for no number, trailing chars or
//   minval above maxval.
// - It is "too small" or "too large", errno ERANGE, for one out of the
//   bounds.
// - errstrPP can be NULL.
long
strtonum(const char *sP, long minval, long maxval, const char **errstrPP)
{
long v;
char *endP;
const char *errP;
int code;

    errP = NULL;
    code = 0;
    v = 0L;
    if( minval > maxval )
    {
        errP = "invalid";
        code = EINVAL;
    }
    else
    {
        errno = 0;
        v = strtol(sP, &endP, 10);
        if( (endP == sP) || (*endP != '\0') )
        {
            errP = "invalid";
            code = EINVAL;
        }
        else if( ((v == LONG_MIN) && (errno == ERANGE)) || (v < minval) )
        {
            errP = "too small";
            code = ERANGE;
        }
        else if( ((v == LONG_MAX) && (errno == ERANGE)) || (v > maxval) )
        {
            errP = "too large";
            code = ERANGE;
        }
    }
    if( errstrPP )
    {
        *errstrPP = errP;
    }
    if( errP )
    {
        errno = code;
        return 0L;
    }
    return v;
}
