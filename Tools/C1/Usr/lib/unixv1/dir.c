/* dir.c - the unixv1 package's paths and directory entries.

   A directory is a file of 8-word entries, eight a block.
   An entry holds the i-number, 0 for a free entry, four name words, two
   chars each, high half first, padded with spaces, the unique number and
   two zeros.
   A directory's size counts 16 bytes an entry.
   A path is looked up from the root, i-number 4, its names separated by
   "/", each cut to its first eight chars as the kernel cuts them.
   A new entry takes the first free one, else goes at the end, as the
   kernel's dslot places it.
   A removed entry has its i-number cleared and its name kept as-is, as the
   kernel's unlink leaves it.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include "unixv1p.h"
#include <string.h>

// Finds name, four packed words, in the directory whose i-node is at dP,
// setting *inumP to its i-number, 0 when absent, and *entryP to its index.
// Returns 0, or -1 with errno EIO.
static int
dirFind(int vol, unsigned *dP, const unsigned *name, unsigned *inumP, unsigned *entryP)
{
const unsigned *pP;
unsigned n;
unsigned e;
unsigned b;
int o;

    *inumP = 0;
    n = (dP[V1_I_SIZE] / V1_DIRCHARS);
    e = 0;
    while( e < n )
    {
        if( unixv1_bmap(vol, dP, (e / 8), 0, &b) < 0 )
        {
            return (-1);
        }
        if( b == 0 )
        {
            e = (e + 8);
            continue;
        }
        if( !(pP = unixv1_blockRead(vol, b)) )
        {
            return (-1);
        }
        do
        {
            o = (int)((e % 8) * V1_DIRWORDS);
            if( (pP[o] != 0) && (pP[o + 1] == name[0]) && (pP[o + 2] == name[1]) &&
                (pP[o + 3] == name[2]) && (pP[o + 4] == name[3]) )
            {
                *inumP = pP[o];
                *entryP = e;
                return (0);
            }
            e++;
        } while( (e < n) && ((e % 8) != 0) );
    }
    return (0);
}

// Looks path up on volume vol into *lkP, its inum 0 when the last name is absent.
// Returns 0, or -1 with errno ENOENT for a directory missing on the way,
// ENOTDIR for a name on the way that is not a directory, or EIO.
int
unixv1_lookup(int vol, const char *path, struct v1Look *lkP)
{
unsigned d[V1_INODEWORDS];
char c[8];
unsigned cur;
unsigned found;
unsigned entry;
int n;
int i;

    cur = V1_ROOT;
    lkP->named = 0;
    lkP->parent = 0;
    lkP->entry = 0;
    for( ;; )
    {
        while( *path == '/' )
        {
            path++;
        }
        if( *path == 0 )
        {
            break;
        }

        // the next name, cut to eight chars and padded with spaces
        for( i = 0; i < 8; i++ )
        {
            c[i] = ' ';
        }
        n = 0;
        while( (*path != 0) && (*path != '/') )
        {
            if( n < 8 )
            {
                c[n] = *path;
            }
            n++;
            path++;
        }
        for( i = 0; i < V1_NAMEWORDS; i++ )
        {
            lkP->name[i] = ((((unsigned)c[2 * i] & 0777) << 9) | ((unsigned)c[(2 * i) + 1] & 0777));
        }

        if( unixv1_iget(vol, cur, d) < 0 )
        {
            return (-1);
        }
        if( !(d[V1_I_FLAGS] & UNIXV1_IDIR) )
        {
            errno = ENOTDIR;
            return (-1);
        }
        if( dirFind(vol, d, lkP->name, &found, &entry) < 0 )
        {
            return (-1);
        }
        lkP->parent = cur;
        lkP->named = 1;
        if( found == 0 )
        {
            while( *path == '/' )
            {
                path++;
            }
            if( *path != 0 )
            {
                errno = ENOENT;
                return (-1);
            }
            lkP->inum = 0;
            return (0);
        }
        lkP->entry = entry;
        cur = found;
    }
    lkP->inum = cur;
    return (0);
}

// Reads entry e of the directory whose i-node is at dP into ent's eight
// words, zeros when it lies in a hole.
// Returns 0, or -1 with errno EIO.
int
unixv1_dirEntry(int vol, unsigned *dP, unsigned e, unsigned *ent)
{
const unsigned *pP;
unsigned b;

    if( unixv1_bmap(vol, dP, (e / 8), 0, &b) < 0 )
    {
        return (-1);
    }
    if( b == 0 )
    {
        memset(ent, 0, (V1_DIRWORDS * sizeof(unsigned)));
        return (0);
    }
    if( !(pP = unixv1_blockRead(vol, b)) )
    {
        return (-1);
    }
    memcpy(ent, (pP + ((e % 8) * V1_DIRWORDS)), (V1_DIRWORDS * sizeof(unsigned)));
    return (0);
}

// Makes an entry naming inum, with the unique number uniq, in directory dir
// of volume vol, in the first free entry, else in a new one at the end.
// Returns 0, or -1 with errno ENOSPC, EFBIG or EIO.
int
unixv1_enter(int vol, unsigned dir, const unsigned *name, unsigned inum, unsigned uniq)
{
unsigned d[V1_INODEWORDS];
unsigned ent[V1_DIRWORDS];
unsigned *hP;
unsigned n;
unsigned slot;
unsigned b;
int status;
int o;
int i;

    if( unixv1_iget(vol, dir, d) < 0 )
    {
        return (-1);
    }
    n = (d[V1_I_SIZE] / V1_DIRCHARS);
    for( slot = 0; slot < n; slot++ )
    {
        if( unixv1_dirEntry(vol, d, slot, ent) < 0 )
        {
            return (-1);
        }
        if( ent[0] == 0 )
        {
            break;
        }
    }

    // the i-node is written back even on a failure, since bmap may have
    // made the directory large
    status = unixv1_bmap(vol, d, (slot / 8), 1, &b);
    if( status == 0 )
    {
        if( !(hP = unixv1_blockHold(vol, b, V1_C_DIR, 0)) )
        {
            status = -1;
        }
        else
        {
            o = (int)((slot % 8) * V1_DIRWORDS);
            hP[o] = inum;
            for( i = 0; i < V1_NAMEWORDS; i++ )
            {
                hP[o + 1 + i] = name[i];
            }
            hP[o + 5] = uniq;
            hP[o + 6] = 0;
            hP[o + 7] = 0;
            if( slot == n )
            {
                d[V1_I_SIZE] = (d[V1_I_SIZE] + V1_DIRCHARS);
            }
            unixv1_now(&d[V1_I_MTIME]);
        }
    }
    if( unixv1_iput(vol, dir, d) < 0 )
    {
        status = -1;
    }
    return (status);
}

// Frees entry e of directory dir on volume vol by clearing its i-number.
// Returns 0, or -1 with errno EIO.
int
unixv1_remove(int vol, unsigned dir, unsigned e)
{
unsigned d[V1_INODEWORDS];
unsigned *hP;
unsigned b;

    if( (unixv1_iget(vol, dir, d) < 0) || (unixv1_bmap(vol, d, (e / 8), 0, &b) < 0) )
    {
        return (-1);
    }
    if( b == 0 )
    {
        errno = EIO;
        return (-1);
    }
    if( !(hP = unixv1_blockHold(vol, b, V1_C_DIR, 0)) )
    {
        return (-1);
    }
    hP[(e % 8) * V1_DIRWORDS] = 0;
    unixv1_now(&d[V1_I_MTIME]);
    return (unixv1_iput(vol, dir, d));
}
