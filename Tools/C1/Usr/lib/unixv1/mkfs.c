/* mkfs.c - the unixv1 package's mkfs.

   The file system is laid out as the kernel's mkfs lays it, and as v0fs
   make -n lays a plain image of the same blocks, word for word except the
   root's times.
   It holds, in order:
   - the system block, with the layout's five words and the unique number 4
   - block 1, zero
   - one i-node block for each 64 blocks, 9 to 1,023, with only the root's
     i-node, number 4, in use, a directory "rw r-" for the super-user with
     two links
   - the free map, with every block past the root's directory free
   - the root's directory, with "." and ".." both naming it
   The blocks past the root's are not written, since a block is zeroed when
   it is taken.
   The blocks are built a track at a time in the track cache, and each
   track is written whole, which c1's driver moves by one DVTN.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include "unixv1p.h"
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <pdp1/devctl.h>

// Returns the free map's word w for a file system of n blocks whose blocks
// past root are free.
static unsigned
mapWord(unsigned w, unsigned root, unsigned n)
{
unsigned first;
unsigned bit;
unsigned v;
unsigned b;

    first = (w * V1_MAPBITS);
    if( (first > root) && ((first + (V1_MAPBITS - 1)) < n) )
    {
        return (0777777);
    }
    v = 0;
    bit = 0400000;
    for( b = first; b < (first + V1_MAPBITS); b++ )
    {
        if( (b > root) && (b < n) )
        {
            v = (v | bit);
        }
        bit = (bit >> 1);
    }
    return (v);
}

// Makes a file system of n blocks on the raw disk dev, as the kernel's mkfs does.
// Returns 0, or -1 with errno EIO for a layout other than twelve 64-word records
// a track or a failed write, EINVAL for n past the range or too small to hold
// the root's directory, or open's errno.
int
unixv1_mkfs(const char *dev, unsigned n)
{
struct dk_layout lay;
unsigned now[2];
unsigned *tP;
unsigned *wP;
unsigned iBlocks;
unsigned mapBlock;
unsigned mapBlocks;
unsigned root;
unsigned t;
unsigned b;
unsigned w;
int fd;
int e;
int j;

    if( (fd = open(dev, O_RDWR)) < 0 )
    {
        return (-1);
    }
    e = 0;
    if( devctl(fd, DC_DKLAYOUT, &lay) < 0 )
    {
        e = errno;
    }
    else if( (lay.recwords != V1_BLOCKWORDS) || (lay.records != V1_TRACKBLOCKS) )
    {
        e = EIO;
    }
    if( e != 0 )
    {
        close(fd);
        errno = e;
        return (-1);
    }

    iBlocks = (n / V1_BLOCKWORDS);
    if( iBlocks < V1_MINIBLK )
    {
        iBlocks = V1_MINIBLK;
    }
    if( iBlocks > V1_MAXIBLK )
    {
        iBlocks = V1_MAXIBLK;
    }
    mapBlock = (2 + iBlocks);
    mapBlocks = ((((n + (V1_MAPBITS - 1)) / V1_MAPBITS) + (V1_BLOCKWORDS - 1)) / V1_BLOCKWORDS);
    root = (mapBlock + mapBlocks);
    if( (n > V1_MAXBLOCKS) || (n > ((unsigned)lay.tracks * V1_TRACKBLOCKS)) || (root >= n) )
    {
        close(fd);
        errno = EINVAL;
        return (-1);
    }
    now[0] = 0;
    now[1] = 0;
    unixv1_now(now);

    // the track cache is the build's, so whatever it held is gone
    unixv1_g.trackValid = 0;
    tP = unixv1_g.trackWords;
    for( t = 0; t <= (root / V1_TRACKBLOCKS); t++ )
    {
        memset(tP, 0, (V1_TRACKWORDS * sizeof(unsigned)));
        for( j = 0; j < V1_TRACKBLOCKS; j++ )
        {
            b = ((t * V1_TRACKBLOCKS) + j);
            wP = (tP + (j * V1_BLOCKWORDS));
            if( b == 0 )
            {
                wP[V1_S_MAP] = mapBlock;
                wP[V1_S_MAPN] = mapBlocks;
                wP[V1_S_IBLK] = 2;
                wP[V1_S_NIBLK] = iBlocks;
                wP[V1_S_LAST] = (n - 1);
                wP[V1_S_UNIQ] = V1_ROOT;
            }
            else if( b == (2 + (V1_ROOT / V1_INOPB)) )
            {
                wP += ((V1_ROOT % V1_INOPB) * V1_INODEWORDS);
                wP[V1_I_FLAGS] = V1_ROOTFLAGS;
                wP[V1_I_DSKPS] = root;
                wP[V1_I_NLKS] = 0777775;
                wP[V1_I_SIZE] = (2 * V1_DIRCHARS);
                wP[V1_I_UNIQ] = V1_ROOT;
                wP[V1_I_MTIME] = now[0];
                wP[V1_I_MTIME + 1] = now[1];
                wP[V1_I_CTIME] = now[0];
                wP[V1_I_CTIME + 1] = now[1];
            }
            else if( (b >= mapBlock) && (b < root) )
            {
                for( w = 0; w < V1_BLOCKWORDS; w++ )
                {
                    wP[w] = mapWord((((b - mapBlock) * V1_BLOCKWORDS) + w), root, n);
                }
            }
            else if( b == root )
            {
                wP[0] = V1_ROOT;
                wP[1] = V1_DOT;
                wP[2] = V1_SPACES;
                wP[3] = V1_SPACES;
                wP[4] = V1_SPACES;
                wP[5] = V1_ROOT;
                wP[V1_DIRWORDS] = V1_ROOT;
                wP[V1_DIRWORDS + 1] = V1_DOTDOT;
                wP[V1_DIRWORDS + 2] = V1_SPACES;
                wP[V1_DIRWORDS + 3] = V1_SPACES;
                wP[V1_DIRWORDS + 4] = V1_SPACES;
                wP[V1_DIRWORDS + 5] = V1_ROOT;
            }
        }
        if( (devctl(fd, DC_SEEKBLOCK, (int)(t * V1_TRACKBLOCKS)) < 0) ||
            (write(fd, tP, V1_TRACKCHARS) != V1_TRACKCHARS) )
        {
            close(fd);
            errno = EIO;
            return (-1);
        }
    }
    if( close(fd) < 0 )
    {
        return (-1);
    }
    return (0);
}
