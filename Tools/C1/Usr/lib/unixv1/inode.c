/* inode.c - the unixv1 package's i-nodes, links and times.

   An open file's i-node is held in core, one copy for all the descriptors
   naming the file, and written to its block at its last close and at a
   sync.
   Every other i-node is read from and written to its block, so a read of
   an i-node always finds the newest copy.
   The link count is kept as V1 keeps it, -n in ones' complement, +0 for
   none.
   A time is seconds since 00:00, 1 January 2000, in two words, the high
   first.
   Time() counts from 1970, 946,684,800 seconds earlier.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include "unixv1p.h"
#include <string.h>
#include <time.h>

#define V1_EPOCH 946684800L

// Returns the mounted volume vol, or 0 with errno EBADF when vol is not one.
struct v1Vol *
unixv1_volume(int vol)
{
    if( (vol < 0) || (vol >= UNIXV1_NVOL) || !unixv1_g.vol[vol].used )
    {
        errno = EBADF;
        return (0);
    }
    return (&unixv1_g.vol[vol]);
}

// Returns the index of inum's in-core i-node on volume vol, or -1 when the
// file is not open.
int
unixv1_coreFind(int vol, unsigned inum)
{
struct v1Core *cP;
int c;

    for( c = 0; c < UNIXV1_NFILE; c++ )
    {
        cP = &unixv1_g.core[c];
        if( (cP->refs > 0) && (cP->vol == vol) && (cP->inum == inum) )
        {
            return (c);
        }
    }
    return (-1);
}

// Reads i-node inum of volume vol into iP's sixteen words, the in-core copy
// when the file is open.
// Returns 0, or -1 with errno EIO for a bad i-number or an unreadable block.
int
unixv1_iget(int vol, unsigned inum, unsigned *iP)
{
struct v1Vol *vP;
const unsigned *pP;
int c;

    if( (c = unixv1_coreFind(vol, inum)) >= 0 )
    {
        memcpy(iP, unixv1_g.core[c].w, (V1_INODEWORDS * sizeof(unsigned)));
        return (0);
    }
    vP = &unixv1_g.vol[vol];
    if( (inum == 0) || (inum >= vP->nInodes) )
    {
        errno = EIO;
        return (-1);
    }
    if( !(pP = unixv1_blockRead(vol, (vP->iBlock + (inum / V1_INOPB)))) )
    {
        return (-1);
    }
    memcpy(iP, (pP + ((inum % V1_INOPB) * V1_INODEWORDS)), (V1_INODEWORDS * sizeof(unsigned)));
    return (0);
}

// Writes i-node inum of volume vol from iP to its block, held.
// Returns 0, or -1 with errno EIO.
int
unixv1_iwrite(int vol, unsigned inum, const unsigned *iP)
{
struct v1Vol *vP;
unsigned *hP;

    vP = &unixv1_g.vol[vol];
    if( !(hP = unixv1_blockHold(vol, (vP->iBlock + (inum / V1_INOPB)), V1_C_INODE, 0)) )
    {
        return (-1);
    }
    memcpy((hP + ((inum % V1_INOPB) * V1_INODEWORDS)), iP, (V1_INODEWORDS * sizeof(unsigned)));
    return (0);
}

// Sets i-node inum of volume vol from iP, in the in-core copy when the file
// is open, which is written at its last close, else in its block.
// Returns 0, or -1 with errno EIO.
int
unixv1_iput(int vol, unsigned inum, const unsigned *iP)
{
int c;

    if( (c = unixv1_coreFind(vol, inum)) >= 0 )
    {
        memcpy(unixv1_g.core[c].w, iP, (V1_INODEWORDS * sizeof(unsigned)));
        unixv1_g.core[c].dirty = 1;
        return (0);
    }
    return (unixv1_iwrite(vol, inum, iP));
}

// Returns the i-number of volume vol's first free i-node from 33, as the
// kernel's icreat takes it, or 0 with errno ENOSPC when none is free, or
// with EIO when a block cannot be read.
unsigned
unixv1_ialloc(int vol)
{
struct v1Vol *vP;
const unsigned *pP;
unsigned inum;

    vP = &unixv1_g.vol[vol];
    inum = V1_FIRSTINUM;
    while( inum < vP->nInodes )
    {
        if( !(pP = unixv1_blockRead(vol, (vP->iBlock + (inum / V1_INOPB)))) )
        {
            return (0);
        }
        do
        {
            if( !(pP[(inum % V1_INOPB) * V1_INODEWORDS] & UNIXV1_IUSED) &&
                (unixv1_coreFind(vol, inum) < 0) )
            {
                return (inum);
            }
            inum++;
        } while( (inum < vP->nInodes) && ((inum % V1_INOPB) != 0) );
    }
    errno = ENOSPC;
    return (0);
}

// Stores the time now in tP's two words, leaving them as they are when the
// clock gives none.
void
unixv1_now(unsigned *tP)
{
time_t t;
unsigned long v;

    t = time(0);
    if( t == (time_t)-1 )
    {
        return;
    }
    v = (unsigned long)(t - V1_EPOCH);
    tP[0] = (unsigned)((v >> 18) & 0777777);
    tP[1] = (unsigned)(v & 0777777);
}

// Returns the links of the i-node at iP, as a count.
int
unixv1_links(const unsigned *iP)
{
    if( iP[V1_I_NLKS] == 0 )
    {
        return (0);
    }
    return ((int)(0777777 - iP[V1_I_NLKS]));
}

// Gives the i-node at iP n links.
void
unixv1_setLinks(unsigned *iP, int n)
{
    if( n <= 0 )
    {
        iP[V1_I_NLKS] = 0;
    }
    else
    {
        iP[V1_I_NLKS] = (0777777 - (unsigned)n);
    }
}

// Frees i-node inum of volume vol, its last link gone and its file not open,
// its blocks freed and its flags cleared as the kernel's unlink leaves it.
// Returns 0, or -1 with errno EIO.
int
unixv1_release(int vol, unsigned inum, unsigned *iP)
{
    if( unixv1_trunc(vol, iP) < 0 )
    {
        return (-1);
    }
    iP[V1_I_FLAGS] = 0;
    return (unixv1_iput(vol, inum, iP));
}
