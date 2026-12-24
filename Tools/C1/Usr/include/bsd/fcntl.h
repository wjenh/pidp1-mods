#ifndef COMPAT_BSD_FCNTL_H
#define COMPAT_BSD_FCNTL_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here:
// creat(), in addition to c1's open() and fcntl().
//
// 22-Dec-2026 claude - initial version.
// 24-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)

#include <sys/types.h>
#include_next <fcntl.h>

// Opens path for writing, as open() does with O_WRONLY, O_CREAT and O_TRUNC.
// mode is the permissions of a host file it creates.
// Returns the descriptor, or -1 with errno set.
// Notes:
// - A host file is text unless the program has ufs(binary), since creat()
//   takes no flags and so no O_BINARY.
int creat(const char *path, mode_t mode);

#endif
