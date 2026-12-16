/* volume.c - the unixv1 package's volumes, with mount, umount, sync and the
   flush at the program's end.

   Mount takes a raw disk name and refuses a layout other than twelve
   64-word records a track.
   It checks the system block as the kernel's mount in dev.ac does.
   The last block must lie within the range, the i-node and map blocks must
   be present, the map's blocks must hold a bit for every block, and the
   root, i-number 4, must be a directory in use.
   The system block's unique number is written back at sync and umount.
   The first mount registers the flush at the program's end with atexit.
   The flush closes every file and syncs every volume, and leaves the raw
   disk's descriptors to the end's closes.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include "unixv1p.h"
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <pdp1/devctl.h>

// Closes every file and syncs every volume, at the program's end.
static void
atEnd(void)
{
int fd;
int vol;

    for( fd = 0; fd < UNIXV1_NFILE; fd++ )
    {
        if( unixv1_g.file[fd].core != 0 )
        {
            unixv1_close(fd);
        }
    }
    for( vol = 0; vol < UNIXV1_NVOL; vol++ )
    {
        if( unixv1_g.vol[vol].used )
        {
            unixv1_syncVol(vol);
        }
    }
}

// Registers the end's flush, once.
void
unixv1_register(void)
{
    if( !unixv1_g.registered )
    {
#ifndef UNIXV1_TEST_NOATEXIT
        atexit(atEnd);
#endif
        unixv1_g.registered = 1;
    }
}

// Mounts the file system on the raw disk dev.
// Returns its volume, or -1 with errno EMFILE when UNIXV1_NVOL are mounted,
// EIO for another layout or a system block that does not fit, or open's errno.
int
unixv1_mount(const char *dev)
{
struct dk_layout lay;
struct v1Vol *vP;
const unsigned *pP;
int vol;
int fd;
int e;
int ok;

    for( vol = 0; (vol < UNIXV1_NVOL) && unixv1_g.vol[vol].used; vol++ )
    {
    }
    if( vol == UNIXV1_NVOL )
    {
        errno = EMFILE;
        return (-1);
    }
    if( (fd = open(dev, O_RDWR)) < 0 )
    {
        return (-1);
    }
    if( devctl(fd, DC_DKLAYOUT, &lay) < 0 )
    {
        e = errno;
        close(fd);
        errno = e;
        return (-1);
    }
    vP = &unixv1_g.vol[vol];
    vP->fd = fd;
    ok = ((lay.recwords == V1_BLOCKWORDS) && (lay.records == V1_TRACKBLOCKS));
    if( ok )
    {
        vP->rangeBlocks = ((unsigned)lay.tracks * V1_TRACKBLOCKS);
        ok = ((pP = unixv1_blockRead(vol, 0)) != 0);
    }
    if( ok )
    {
        vP->mapBlock = pP[V1_S_MAP];
        vP->mapBlocks = pP[V1_S_MAPN];
        vP->iBlock = pP[V1_S_IBLK];
        vP->iBlocks = pP[V1_S_NIBLK];
        vP->last = pP[V1_S_LAST];
        vP->uniq = pP[V1_S_UNIQ];
        vP->mapWords = ((vP->last / V1_MAPBITS) + 1);
        vP->nInodes = (vP->iBlocks * V1_INOPB);
        ok = ((vP->last >= 1) && (vP->last < vP->rangeBlocks) && (vP->last < V1_MAXBLOCKS) &&
              (vP->iBlocks >= 1) && (vP->iBlocks <= V1_MAXIBLK) && (vP->iBlock >= 1) &&
              ((vP->iBlock + vP->iBlocks) <= vP->last) && (vP->mapBlocks >= 1) &&
              (vP->mapBlock >= 1) && ((vP->mapBlock + vP->mapBlocks) <= vP->last) &&
              ((vP->mapBlocks * V1_BLOCKWORDS) >= vP->mapWords));
    }
    if( ok )
    {
        // the root, i-number 4, a directory in use
        ok = ((pP = unixv1_blockRead(vol, (vP->iBlock + (V1_ROOT / V1_INOPB)))) != 0);
        ok = (ok && ((pP[(V1_ROOT % V1_INOPB) * V1_INODEWORDS] & (UNIXV1_IUSED | UNIXV1_IDIR)) ==
                     (UNIXV1_IUSED | UNIXV1_IDIR)));
    }
    if( !ok )
    {
        unixv1_dropVol(vol);
        close(fd);
        errno = EIO;
        return (-1);
    }
    vP->sysDirty = 0;
    vP->allocWord = 0;
    vP->used = 1;
    unixv1_register();
    return (vol);
}

// Writes volume vol's open i-nodes, its unique number and every held block.
// Returns 0, or -1 with errno EIO.
int
unixv1_syncVol(int vol)
{
struct v1Vol *vP;
struct v1Core *cP;
unsigned *hP;
int status;
int c;

    vP = &unixv1_g.vol[vol];
    status = 0;
    for( c = 0; c < UNIXV1_NFILE; c++ )
    {
        cP = &unixv1_g.core[c];
        if( (cP->refs > 0) && (cP->vol == vol) && cP->dirty )
        {
            if( unixv1_iwrite(vol, cP->inum, cP->w) < 0 )
            {
                status = -1;
            }
            cP->dirty = 0;
        }
    }
    if( vP->sysDirty )
    {
        if( !(hP = unixv1_blockHold(vol, 0, V1_C_MAP, 0)) )
        {
            status = -1;
        }
        else
        {
            hP[V1_S_UNIQ] = vP->uniq;
            vP->sysDirty = 0;
        }
    }
    if( unixv1_flush() < 0 )
    {
        status = -1;
    }
    return (status);
}

// Writes everything held for volume vol.
// Returns 0, or -1 with errno EBADF for no volume or EIO.
int
unixv1_sync(int vol)
{
    if( !unixv1_volume(vol) )
    {
        return (-1);
    }
    return (unixv1_syncVol(vol));
}

// Unmounts volume vol, writing everything held for it first.
// Returns 0, or -1 with errno EBADF for no volume, EBUSY while a file of
// it is open, or EIO.
int
unixv1_umount(int vol)
{
struct v1Vol *vP;
int status;
int fd;

    if( !(vP = unixv1_volume(vol)) )
    {
        return (-1);
    }
    for( fd = 0; fd < UNIXV1_NFILE; fd++ )
    {
        if( (unixv1_g.file[fd].core != 0) && (unixv1_g.core[unixv1_g.file[fd].core - 1].vol == vol) )
        {
            errno = EBUSY;
            return (-1);
        }
    }
    status = unixv1_syncVol(vol);
    unixv1_dropVol(vol);
    if( close(vP->fd) < 0 )
    {
        status = -1;
    }
    vP->used = 0;
    return (status);
}

// Sets the owner of each new file and directory from now on.
void
unixv1_setuid(unsigned uid)
{
    unixv1_g.uid = uid;
}
