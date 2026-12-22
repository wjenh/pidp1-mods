// unlink() for the BSD compatibility package.
// c1's files have no links, so a file has one name, and removing that
// name removes the file.
// unlink() calls c1's remove(), so it reaches the devices the program's
// #pragma device names.
//
// 21-Dec-2026 claude - initial version.

#include <stdio.h>
#include <unistd.h>

// Removes the file pathP names.
// Returns 0, or -1 with errno set by remove().
int
unlink(const char *pathP)
{
    return remove(pathP);
}
