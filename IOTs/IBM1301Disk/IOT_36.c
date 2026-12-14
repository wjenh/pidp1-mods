/*
 * Device 36 is the IBM 1301 disk's 131D channel location counter, RLD.
 * Processing is handled by IOT 10 (IOT_10.c), this aliased to it.
 */
#include "iotHandler.h"

// Returns the device that handles device 36's IOTs, 010.
int
iotAlias()
{
    return( 010 );
}
