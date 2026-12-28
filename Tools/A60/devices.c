// devices.c - the devices a program's files are on, as c1 names them.
// c1 must be told which it needs, and a file's name says so.

#include <string.h>

#include "devices.h"

// Each device that a file's name can begin with, and the colons in the name
// of a file on a volume of it, or 0 if it has no volumes.
static const struct
{
    const char *nameP;
    int volumeColons;
} devices[] =
{
    { "tty", 0 }, { "ptr", 0 }, { "ptp", 0 }, { "dcs", 0 }, { "drum", 2 },
    { "microtape", 2 }, { "disk", 3 }, { "lpt", 0 }, { "ufs", 0 }
};

// The devices c1 has that no file's name begins with.
static const char *const otherDevices[] = { "fs", "plotter" };

// Returns the number of the device a file's name begins with, or -1.
static int
findDevice(const char *fileNameP)
{
size_t length;
int i;

    length = strcspn(fileNameP, ":");
    for( i = 0; i < (int)(sizeof(devices) / sizeof(devices[0])); i++ )
    {
        if( (strlen(devices[i].nameP) == length) && !memcmp(devices[i].nameP, fileNameP, length) )
        {
            return( i );
        }
    }
    return( -1 );
}

// Returns true if c1 has a device of the name.
bool
isDevice(const char *nameP)
{
size_t i;

    for( i = 0; i < (sizeof(otherDevices) / sizeof(otherDevices[0])); i++ )
    {
        if( !strcmp(otherDevices[i], nameP) )
        {
            return( true );
        }
    }
    return( !strchr(nameP, ':') && (findDevice(nameP) >= 0) );
}

// Returns true if a file's name is on the device.
bool
isOnDevice(const char *fileNameP, const char *deviceP)
{
int found;

    found = findDevice(fileNameP);
    return( (found >= 0) && !strcmp(devices[found].nameP, deviceP) );
}

// Returns true if a file's name is of a file on a volume.
static bool
isOnVolume(const char *fileNameP)
{
int found;
int colons;

    found = findDevice(fileNameP);
    colons = 0;
    for( ; *fileNameP; fileNameP++ )
    {
        colons += (*fileNameP == ':');
    }
    return( (found >= 0) && devices[found].volumeColons && (colons >= devices[found].volumeColons) );
}

// Returns true if a file's name is of a whole device or part of one, which
// only whole words can be moved to.
bool
isRaw(const char *fileNameP)
{
int found;

    found = findDevice(fileNameP);
    return( (found >= 0) && devices[found].volumeColons && !isOnVolume(fileNameP) );
}

// Adds a device to those the program needs, unless it is there.
// argumentsP is what c1 is told of it in parentheses, or NULL.
void
needDevice(Compiler *compP, const char *nameP, const char *argumentsP)
{
Device *deviceP;
Device **linkPP;

    for( linkPP = &compP->devicesP; (deviceP = *linkPP); linkPP = &deviceP->nextP )
    {
        if( !strcmp(deviceP->nameP, nameP) )
        {
            deviceP->argumentsP = argumentsP?argumentsP:deviceP->argumentsP;
            return;
        }
    }
    deviceP = arenaAlloc(&compP->arena, sizeof(Device));
    deviceP->nameP = nameP;
    deviceP->argumentsP = argumentsP;
    *linkPP = deviceP;
}

// Adds the devices a file's name needs.
// A name with no device is a file of the host's.
void
needFileDevices(Compiler *compP, const char *fileNameP)
{
int found;

    found = findDevice(fileNameP);
    needDevice(compP, (found >= 0)?devices[found].nameP:"ufs", NULL);
    if( isOnVolume(fileNameP) )
    {
        needDevice(compP, "fs", NULL);
    }
}
