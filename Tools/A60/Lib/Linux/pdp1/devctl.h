// devctl.h - the printer's part of c1's <pdp1/devctl.h>, for a program that
// runs on Linux and prints to a file.
// The printer is a Type 62, whose spacing format 1 is two lines.
// Every other format is one line here.

#ifndef _LINUX_DEVCTL_H
#define _LINUX_DEVCTL_H

#include <unistd.h>

#define DC_LPTTYPE 13
#define DC_LPTSPACE 14

// Does a request of the printer.
// Returns the printer's type or 0, or -1 if it cannot be written to.
static inline int
devctl(int descriptor, int request, int argument)
{
int length;

    if( request == DC_LPTTYPE )
    {
        return( 62 );
    }
    length = (argument == 1)?2:1;
    return( (write(descriptor, "\n\n", length) == length)?0:-1 );
}

#endif
