// a_dcs.h - a DCS2 line's connection, for Include/dcs.a60.
//
// Each function is static and c1 drops it if it is not called.
//

#ifndef _A_DCS_H
#define _A_DCS_H

#include <pdp1/devctl.h>
#include <stdio.h>

// Asks the driver for something if the file is open.
// Returns what the driver does, or -1 if the file cannot be opened.
static int
a_dcsAsk(a_file *fileP, int request)
{
#ifdef A_FILES
    if( !fileP->a_mode && a_openText(fileP, (fileP->a_direction & A_IN)?A_IN:A_OUT) )
    {
        return( -1 );
    }
#endif
    return( devctl(fileno(fileP->a_streamP), request, 0) );
}

// Returns 1 if there is a pending connect.
static int
a_connected(a_file *fileP)
{
    return( a_dcsAsk(fileP, DC_CONNECTED) == 1 );
}

// Ends the connection.
static void
a_hangup(a_file *fileP)
{
    a_dcsAsk(fileP, DC_HANGUP);
}

// Waits for a connection and returns 1 if there is one.
static int
a_waitCaller(a_file *fileP)
{
    return( (a_dcsAsk(fileP, DC_WAIT) >= 0) && a_connected(fileP) );
}

#endif
