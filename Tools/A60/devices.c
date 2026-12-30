// devices.c - the devices a program's files are on as c1 names them.
// c1 must be told which it needs, a file's name determines that.

#include <string.h>

#include "devices.h"

// Each device that a file's name can begin with.
static const struct
{
    const char *nameP;
    int volumeColons;               // in the name of a file on a volume,or 0 if it has no volumes
    bool isOnLinux;                 // Linux has a form of it
} devices[] =
{
    { "tty", 0, true }, { "ptr", 0, true }, { "ptp", 0, true }, { "dcs", 0, false }, { "drum", 2, false },
    { "microtape", 2, false }, { "disk", 3, false }, { "lpt", 0, true }, { "ufs", 0, true }
};

// The devices c1 has that no file's name begins with.
static const char *const otherDevices[] = { "fs", "plotter" };

// Returns the number of the device a file's name begins with or -1.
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

// Returns true if c1 has a device of the given name.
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

// Returns true if a C header is for a PDP-1 device that Linux does not have.
// The headers of c1's devices are in c1's pdp1 directory.
bool
isDeviceHeader(const char *headerP)
{
    if( !strcmp(headerP, "a_dcs.h") || !strcmp(headerP, "a_t340.h") )
    {
        return( true );
    }
    return( !strncmp(headerP, "pdp1/", 5) && strcmp(headerP, "pdp1/clock.h") );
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

// Returns true if a file's name is that of an entire device or part of one to which
// only complete words can be moved.
bool
isRaw(const char *fileNameP)
{
int found;

    found = findDevice(fileNameP);
    return( (found >= 0) && devices[found].volumeColons && !isOnVolume(fileNameP) );
}

// Returns true if a file's name is on a device that Linux does not have.
bool
isOnlyPdp1(const char *fileNameP)
{
int found;

    found = findDevice(fileNameP);
    return( (found >= 0) && !devices[found].isOnLinux );
}

// Adds a device to those the program needs unless it is already added.
// argumentsP is what c1 is given in parentheses else NULL.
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
// A name with no device is a file on the host.
void
addFileDevices(Compiler *compP, const char *fileNameP)
{
int found;

    found = findDevice(fileNameP);
    needDevice(compP, (found >= 0)?devices[found].nameP:"ufs", NULL);
    if( isOnVolume(fileNameP) )
    {
        needDevice(compP, "fs", NULL);
    }
}

// Returns true if a device's arguments have the word.
static bool
hasArgument(const char *argumentsP, const char *wordP)
{
size_t length;

    for( ;; )
    {
        length = strcspn(argumentsP, ",");
        if( (length == strlen(wordP)) && !memcmp(argumentsP, wordP, length) )
        {
            return( true );
        }
        if( !argumentsP[length] )
        {
            return( false );
        }
        argumentsP += length + 1;
    }
}

// Has c1 buffer what the program writes to host files, if it uses any.
// The arguments that the program gives the device are kept.
void
bufferHostFiles(Compiler *compP)
{
Device *deviceP;

    for( deviceP = compP->devicesP; deviceP; deviceP = deviceP->nextP )
    {
        if( strcmp(deviceP->nameP, "ufs") )
        {
            continue;
        }
        if( !deviceP->argumentsP )
        {
            deviceP->argumentsP = "buffered";
        }
        else if( !hasArgument(deviceP->argumentsP, "buffered") )
        {
            // c1 refuses an argument that is given twice.
            deviceP->argumentsP = arenaPrint(&compP->arena, "%s,buffered", deviceP->argumentsP);
        }
    }
}

// Adds the devices a file's name in the program needs.
// Reports an error if the program is for Linux and Linux does not have the device.
void
needFileDevices(Compiler *compP, SourcePos pos, const char *fileNameP)
{
    if( compP->isLinux && isOnlyPdp1(fileNameP) )
    {
        reportError(compP, pos, "\"%s\" is a PDP-1 device, which Linux does not have", fileNameP);
    }
    addFileDevices(compP, fileNameP);
}
