/* cache.c - the unixv1 package's track cache and held writes.

   A block is read with its whole track, twelve records, by one read of the
   raw disk from the track's first record, which c1's driver moves by one
   DVTN straight into the track cache.
   A block to be changed is copied into one of four held blocks and changed
   there.
   The held blocks are written a record each, by DVSR, in the kernel's order
   of classes, when a fifth would be held and whenever unixv1_flush is called.
   A held block is newer than the disk, so a read looks there first, and a
   held block written back is copied into the track cache when its track
   is there.
   A pointer blockRead gives lasts until the next blockRead.
   One blockHold gives lasts until the next blockHold of another block.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include "unixv1p.h"
#include <string.h>
#include <unistd.h>
#include <pdp1/devctl.h>

struct v1State unixv1_g;

// Returns a pointer to the 64 words of block b of volume vol, from the held
// writes or the track cache, or 0 with errno EIO when its track cannot be
// read.
const unsigned *
unixv1_blockRead(int vol, unsigned b)
{
struct v1State *gP;
int fd;
int i;
unsigned t;

    gP = &unixv1_g;
    for( i = 0; i < V1_HELD; i++ )
    {
        if( gP->heldUsed[i] && (gP->heldVol[i] == vol) && (gP->heldBlock[i] == b) )
        {
            return (gP->held[i]);
        }
    }
    t = (b / V1_TRACKBLOCKS);
    if( !gP->trackValid || (gP->trackVol != vol) || (gP->track != t) )
    {
        gP->trackValid = 0;
        fd = gP->vol[vol].fd;
        if( (devctl(fd, DC_SEEKBLOCK, (int)(t * V1_TRACKBLOCKS)) < 0) ||
            (read(fd, gP->trackWords, V1_TRACKCHARS) != V1_TRACKCHARS) )
        {
            errno = EIO;
            return (0);
        }
        gP->trackValid = 1;
        gP->trackVol = vol;
        gP->track = t;
    }
    return (&gP->trackWords[(b % V1_TRACKBLOCKS) * V1_BLOCKWORDS]);
}

// Holds block b of volume vol for a change of class cls, zeroed when fresh,
// else as the disk or the held writes have it.
// Returns a pointer to its 64 words, or 0 with errno EIO.
unsigned *
unixv1_blockHold(int vol, unsigned b, int cls, int fresh)
{
struct v1State *gP;
const unsigned *pP;
int i;

    gP = &unixv1_g;
    for( i = 0; i < V1_HELD; i++ )
    {
        if( gP->heldUsed[i] && (gP->heldVol[i] == vol) && (gP->heldBlock[i] == b) )
        {
            break;
        }
    }
    if( i == V1_HELD )
    {
        for( i = 0; i < V1_HELD; i++ )
        {
            if( !gP->heldUsed[i] )
            {
                break;
            }
        }
        if( i == V1_HELD )
        {
            if( unixv1_flush() < 0 )
            {
                return (0);
            }
            i = 0;
        }
        if( !fresh )
        {
            if( !(pP = unixv1_blockRead(vol, b)) )
            {
                return (0);
            }
            memcpy(gP->held[i], pP, (V1_BLOCKWORDS * sizeof(unsigned)));
        }
        gP->heldUsed[i] = 1;
        gP->heldVol[i] = vol;
        gP->heldBlock[i] = b;
    }
    if( fresh )
    {
        memset(gP->held[i], 0, (V1_BLOCKWORDS * sizeof(unsigned)));
    }
    gP->heldClass[i] = cls;
    return (gP->held[i]);
}

// Writes every held block, a record each, class by class in the kernel's
// order, and holds none.
// Returns 0, or -1 with errno EIO when a write failed, the rest still written.
int
unixv1_flush(void)
{
struct v1State *gP;
int status;
int cls;
int i;
int fd;
unsigned b;

    gP = &unixv1_g;
    status = 0;
    for( cls = 0; cls < V1_CLASSES; cls++ )
    {
        for( i = 0; i < V1_HELD; i++ )
        {
            if( !gP->heldUsed[i] || (gP->heldClass[i] != cls) )
            {
                continue;
            }
            b = gP->heldBlock[i];
            fd = gP->vol[gP->heldVol[i]].fd;
            if( (devctl(fd, DC_SEEKBLOCK, (int)b) < 0) ||
                (write(fd, gP->held[i], V1_BLOCKCHARS) != V1_BLOCKCHARS) )
            {
                status = -1;
            }
            if( gP->trackValid && (gP->trackVol == gP->heldVol[i]) && (gP->track == (b / V1_TRACKBLOCKS)) )
            {
                memcpy(&gP->trackWords[(b % V1_TRACKBLOCKS) * V1_BLOCKWORDS], gP->held[i],
                       (V1_BLOCKWORDS * sizeof(unsigned)));
            }
        }
    }
    for( i = 0; i < V1_HELD; i++ )
    {
        gP->heldUsed[i] = 0;
    }
    if( status < 0 )
    {
        errno = EIO;
    }
    return (status);
}

// Forgets volume vol's track and held blocks, as it is unmounted.
void
unixv1_dropVol(int vol)
{
struct v1State *gP;
int i;

    gP = &unixv1_g;
    if( gP->trackVol == vol )
    {
        gP->trackValid = 0;
    }
    for( i = 0; i < V1_HELD; i++ )
    {
        if( gP->heldVol[i] == vol )
        {
            gP->heldUsed[i] = 0;
        }
    }
}
