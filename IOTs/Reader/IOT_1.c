/**
 * This IOT is part of the pair (1, 2) that implement the paper tape reader (rpa/rpb).
 * Device 1 is rpa (alphanumeric); processing is handled by IOT 2.
 *
 * 19-Jun-2026 wje initial version.
 * 11-Sep-2026 Claude -- comment: the Microtape shares device 1.
 * 14-Dec-2026 wje clean up the comments and code
*/
#include "iotHandler.h"

int
iotAlias()
{
    return( 02 );
}
