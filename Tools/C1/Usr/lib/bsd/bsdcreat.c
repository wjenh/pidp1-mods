// creat() for the BSD compatibility package.
// creat() calls c1's open(), so it reaches the devices the program's
// #pragma device names.
//
// 22-Dec-2026 claude - initial version.
// 24-Dec-2026 claude - comments cleaned for the release.

#include <fcntl.h>

// Opens pathP for writing, creating the file or emptying one that exists.
// mode is the permissions of a host file it creates.
// Returns the descriptor, or -1 with errno set by open().
int
creat(const char *pathP, mode_t mode)
{
    return open(pathP, (O_WRONLY | O_CREAT | O_TRUNC), mode);
}
