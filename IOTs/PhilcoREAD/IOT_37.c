/*
 * Device 37 is the Philco READ keyboard multiplexer's rkb.
 * READ is compiled into IOT 10, which shares devices 36 and 46 with the
 * IBM 1301 disk's 131D channel, this is aliased to it.
 *
 * 18-Dec-2026 Claude - written.
 * 21-Dec-2026 wje - review and cleanup
 */
#include "iotHandler.h"

// Returns the device that handles device 37's IOTs, 010.
int
iotAlias()
{
    return( 010 );
}
