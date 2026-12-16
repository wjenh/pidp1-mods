/* map.c - the unixv1 package's free map and a file's blocks.

   The map has a bit a block, set when free, block b at bit
   0400000 >> (b mod 18) of word b / 18.
   Alloc takes the lowest free block, as the kernel's alloc does, and holds
   it zeroed, as the kernel zeroes a block it takes.
   A file of at most seven blocks names them in its i-node.
   Past seven it is large, and the i-node names indirect blocks of 64 block
   numbers each.
   Indirect block 0 takes over the seven at the eighth.
   Each new indirect block is taken before the data block it is for, as the
   kernel lays out a file it writes and as v0fs lays one out.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include "unixv1p.h"
#include <string.h>

// Takes a free block of volume vol from the map and holds it zeroed.
// Returns the block, or 0 with errno ENOSPC when none is free, or EIO when
// the map cannot be read.
unsigned
unixv1_alloc(int vol)
{
struct v1Vol *vP;
const unsigned *pP;
unsigned *hP;
unsigned w;
unsigned v;
unsigned bit;
unsigned b;
int k;

    vP = &unixv1_g.vol[vol];
    w = vP->allocWord;
    while( w < vP->mapWords )
    {
        if( !(pP = unixv1_blockRead(vol, (vP->mapBlock + (w / V1_BLOCKWORDS)))) )
        {
            return (0);
        }
        v = pP[w % V1_BLOCKWORDS];
        if( v != 0 )
        {
            // the leftmost bit set is the lowest block
            bit = 0400000;
            k = 0;
            while( (v & bit) == 0 )
            {
                bit = (bit >> 1);
                k++;
            }
            b = ((w * V1_MAPBITS) + k);
            if( b > vP->last )
            {
                break;
            }
            if( !(hP = unixv1_blockHold(vol, (vP->mapBlock + (w / V1_BLOCKWORDS)), V1_C_MAP, 0)) )
            {
                return (0);
            }
            hP[w % V1_BLOCKWORDS] = (hP[w % V1_BLOCKWORDS] & (0777777 ^ bit));
            vP->allocWord = w;
            if( !unixv1_blockHold(vol, b, V1_C_ZEROS, 1) )
            {
                return (0);
            }
            return (b);
        }
        w++;
    }
    errno = ENOSPC;
    return (0);
}

// Marks block b of volume vol free in the map, unless it lies outside the
// data.
// Returns 0, or -1 with errno EIO when the map cannot be read.
int
unixv1_free(int vol, unsigned b)
{
struct v1Vol *vP;
unsigned *hP;
unsigned w;

    vP = &unixv1_g.vol[vol];
    if( (b < (vP->mapBlock + vP->mapBlocks)) || (b > vP->last) )
    {
        return (0);
    }
#ifndef UNIXV1_TEST_NOFREE
    w = (b / V1_MAPBITS);
    if( !(hP = unixv1_blockHold(vol, (vP->mapBlock + (w / V1_BLOCKWORDS)), V1_C_MAP, 0)) )
    {
        return (-1);
    }
    hP[w % V1_BLOCKWORDS] = (hP[w % V1_BLOCKWORDS] | (0400000 >> (b % V1_MAPBITS)));
    if( w < vP->allocWord )
    {
        vP->allocWord = w;
    }
#endif
    return (0);
}

// Sets *bP to the disk block holding block k of the file whose i-node's
// words are at iP, 0 for a hole unless alloc, when a block is taken for it.
// Returns 0, or -1 with errno EFBIG past a file's 448 blocks, ENOSPC or EIO.
// Notes:
// - Under alloc iP can change, as a block is taken or the file is made large
//   when k is past the seven, so the caller writes the i-node back whatever
//   the result.
int
unixv1_bmap(int vol, unsigned *iP, unsigned k, int alloc, unsigned *bP)
{
const unsigned *pP;
unsigned *hP;
unsigned b;
unsigned ind;
int j;

    *bP = 0;
    if( k >= V1_MAXFILEBLOCKS )
    {
        errno = EFBIG;
        return (-1);
    }
    if( !(iP[V1_I_FLAGS] & UNIXV1_ILARGE) )
    {
        if( k < V1_NDSKPS )
        {
            b = iP[V1_I_DSKPS + k];
            if( (b == 0) && alloc )
            {
                if( !(b = unixv1_alloc(vol)) )
                {
                    return (-1);
                }
                iP[V1_I_DSKPS + k] = b;
            }
            *bP = b;
            return (0);
        }
        if( !alloc )
        {
            return (0);
        }
        // At the eighth block, indirect block 0 takes over the seven.
        if( !(ind = unixv1_alloc(vol)) )
        {
            return (-1);
        }
        if( !(hP = unixv1_blockHold(vol, ind, V1_C_IND, 0)) )
        {
            return (-1);
        }
        for( j = 0; j < V1_NDSKPS; j++ )
        {
            hP[j] = iP[V1_I_DSKPS + j];
            iP[V1_I_DSKPS + j] = 0;
        }
        iP[V1_I_DSKPS] = ind;
        iP[V1_I_FLAGS] = (iP[V1_I_FLAGS] | UNIXV1_ILARGE);
    }
    j = (int)(k / V1_BLOCKWORDS);
    ind = iP[V1_I_DSKPS + j];
    if( ind == 0 )
    {
        if( !alloc )
        {
            return (0);
        }
        if( !(ind = unixv1_alloc(vol)) )
        {
            return (-1);
        }
        iP[V1_I_DSKPS + j] = ind;
    }
    if( !(pP = unixv1_blockRead(vol, ind)) )
    {
        return (-1);
    }
    b = pP[k % V1_BLOCKWORDS];
    if( (b == 0) && alloc )
    {
        if( !(b = unixv1_alloc(vol)) )
        {
            return (-1);
        }
        if( !(hP = unixv1_blockHold(vol, ind, V1_C_IND, 0)) )
        {
            return (-1);
        }
        hP[k % V1_BLOCKWORDS] = b;
    }
    *bP = b;
    return (0);
}

// Frees every block of the file whose i-node is at iP, indirect blocks'
// blocks too, and clears the block numbers, the large flag and the size,
// the modification time set to now, as the kernel's itrunc does.
// Returns 0, or -1 with errno EIO.
// Notes:
// - A special file keeps its words, since a device's words name its device.
int
unixv1_trunc(int vol, unsigned *iP)
{
unsigned ind[V1_BLOCKWORDS];
const unsigned *pP;
unsigned b;
int j;
int e;

    if( iP[V1_I_FLAGS] & UNIXV1_ISPECIAL )
    {
        return (0);
    }
    for( j = 0; j < V1_NDSKPS; j++ )
    {
        if( (b = iP[V1_I_DSKPS + j]) == 0 )
        {
            continue;
        }
        if( iP[V1_I_FLAGS] & UNIXV1_ILARGE )
        {
            // a copy, since freeing reads the map through the track cache
            if( !(pP = unixv1_blockRead(vol, b)) )
            {
                return (-1);
            }
            memcpy(ind, pP, (V1_BLOCKWORDS * sizeof(unsigned)));
            for( e = 0; e < V1_BLOCKWORDS; e++ )
            {
                if( (ind[e] != 0) && (unixv1_free(vol, ind[e]) < 0) )
                {
                    return (-1);
                }
            }
        }
        if( unixv1_free(vol, b) < 0 )
        {
            return (-1);
        }
        iP[V1_I_DSKPS + j] = 0;
    }
    iP[V1_I_FLAGS] = (iP[V1_I_FLAGS] & (0777777 ^ UNIXV1_ILARGE));
    iP[V1_I_SIZE] = 0;
    unixv1_now(&iP[V1_I_MTIME]);
    return (0);
}
