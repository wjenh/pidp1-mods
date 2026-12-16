/* names.c - the unixv1 package's name calls, link, unlink, mkdir, rmdir,
   chmod and chown, which act as the kernel's calls of those names in s2.ac.

   A directory's link count is its entry in its parent, its ".", and each
   subdirectory's "..", so mkdir gives the new directory two links and its
   parent one more, and rmdir takes them away.
   These calls' blocks are held, written at the next close, sync, umount or
   the program's end.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include "unixv1p.h"
#include <string.h>

// Looks path up on volume vol and reads its i-node into iP.
// Returns its i-number, or 0 with errno EBADF for no volume, ENOENT,
// ENOTDIR or EIO.
static unsigned
named(int vol, const char *path, struct v1Look *lkP, unsigned *iP)
{
    if( !unixv1_volume(vol) || (unixv1_lookup(vol, path, lkP) < 0) )
    {
        return (0);
    }
    if( lkP->inum == 0 )
    {
        errno = ENOENT;
        return (0);
    }
    if( unixv1_iget(vol, lkP->inum, iP) < 0 )
    {
        return (0);
    }
    return (lkP->inum);
}

// Gives the file oldPath on volume vol the second name newPath.
// Returns 0, or -1 with errno EBADF, ENOENT, ENOTDIR, EPERM for a
// directory, EEXIST, ENOSPC, EFBIG or EIO.
int
unixv1_link(int vol, const char *oldPath, const char *newPath)
{
unsigned w[V1_INODEWORDS];
struct v1Look lk;
struct v1Look nlk;
unsigned inum;

    if( !(inum = named(vol, oldPath, &lk, w)) )
    {
        return (-1);
    }
    if( w[V1_I_FLAGS] & UNIXV1_IDIR )
    {
        errno = EPERM;
        return (-1);
    }
    if( unixv1_lookup(vol, newPath, &nlk) < 0 )
    {
        return (-1);
    }
    if( (nlk.inum != 0) || !nlk.named )
    {
        errno = EEXIST;
        return (-1);
    }
    if( unixv1_enter(vol, nlk.parent, nlk.name, inum, w[V1_I_UNIQ]) < 0 )
    {
        return (-1);
    }
    // The i-node is read again, since the entry may have been made in the
    // file's own directory.
    if( unixv1_iget(vol, inum, w) < 0 )
    {
        return (-1);
    }
    unixv1_setLinks(w, (unixv1_links(w) + 1));
    return (unixv1_iput(vol, inum, w));
}

// Removes the name path on volume vol.
// The file is freed with its last link, or at its last close when it is open.
// Returns 0, or -1 with errno EBADF, ENOENT, ENOTDIR, EISDIR for a directory or EIO.
int
unixv1_unlink(int vol, const char *path)
{
unsigned w[V1_INODEWORDS];
struct v1Look lk;
unsigned inum;
int n;

    if( !(inum = named(vol, path, &lk, w)) )
    {
        return (-1);
    }
    if( !lk.named || (w[V1_I_FLAGS] & UNIXV1_IDIR) )
    {
        errno = EISDIR;
        return (-1);
    }
    if( unixv1_remove(vol, lk.parent, lk.entry) < 0 )
    {
        return (-1);
    }
    if( unixv1_iget(vol, inum, w) < 0 )
    {
        return (-1);
    }
    n = (unixv1_links(w) - 1);
    unixv1_setLinks(w, n);
    if( (n <= 0) && (unixv1_coreFind(vol, inum) < 0) )
    {
        return (unixv1_release(vol, inum, w));
    }
    return (unixv1_iput(vol, inum, w));
}

// Makes the directory path on volume vol with the four permission bits of
// mode, holding "." naming itself and ".." naming its parent.
// Returns 0, or -1 with errno EBADF, ENOENT, ENOTDIR, EEXIST, ENOSPC,
// EFBIG or EIO.
int
unixv1_mkdir(int vol, const char *path, unsigned mode)
{
unsigned w[V1_INODEWORDS];
unsigned p[V1_INODEWORDS];
struct v1Vol *vP;
struct v1Look lk;
unsigned *hP;
unsigned inum;
unsigned b;
int e;
int i;

    if( !(vP = unixv1_volume(vol)) || (unixv1_lookup(vol, path, &lk) < 0) )
    {
        return (-1);
    }
    if( (lk.inum != 0) || !lk.named )
    {
        errno = EEXIST;
        return (-1);
    }
    if( (unixv1_iget(vol, lk.parent, p) < 0) || !(inum = unixv1_ialloc(vol)) ||
        !(b = unixv1_alloc(vol)) )
    {
        return (-1);
    }
    vP->uniq++;
    vP->sysDirty = 1;

    // its block, "." and ".."
    if( !(hP = unixv1_blockHold(vol, b, V1_C_DIR, 0)) )
    {
        return (-1);
    }
    hP[0] = inum;
    hP[1] = V1_DOT;
    hP[V1_DIRWORDS] = lk.parent;
    hP[V1_DIRWORDS + 1] = V1_DOTDOT;
    for( i = 2; i <= V1_NAMEWORDS; i++ )
    {
        hP[i] = V1_SPACES;
        hP[V1_DIRWORDS + i] = V1_SPACES;
    }
    hP[5] = vP->uniq;
    hP[V1_DIRWORDS + 5] = p[V1_I_UNIQ];

    // its i-node, whose entry and "." are its two links
    memset(w, 0, (V1_INODEWORDS * sizeof(unsigned)));
    w[V1_I_FLAGS] = (UNIXV1_IUSED | UNIXV1_IDIR | (mode & V1_DIRMODE));
    w[V1_I_DSKPS] = b;
    w[V1_I_UID] = unixv1_g.uid;
    unixv1_setLinks(w, 2);
    w[V1_I_SIZE] = (2 * V1_DIRCHARS);
    w[V1_I_UNIQ] = vP->uniq;
    unixv1_now(&w[V1_I_MTIME]);
    w[V1_I_CTIME] = w[V1_I_MTIME];
    w[V1_I_CTIME + 1] = w[V1_I_MTIME + 1];
    if( unixv1_iput(vol, inum, w) < 0 )
    {
        return (-1);
    }
    if( unixv1_enter(vol, lk.parent, lk.name, inum, w[V1_I_UNIQ]) < 0 )
    {
        // no entry, so its block and i-node go free again
        e = errno;
        unixv1_release(vol, inum, w);
        errno = e;
        return (-1);
    }

    // the parent's link for the new ".."
    if( unixv1_iget(vol, lk.parent, p) < 0 )
    {
        return (-1);
    }
    unixv1_setLinks(p, (unixv1_links(p) + 1));
    return (unixv1_iput(vol, lk.parent, p));
}

// Removes the empty directory path on volume vol, one whose only entries
// are its "." and a ".." naming the directory it is found in.
// Returns 0, or -1 with errno EBADF, ENOENT, ENOTDIR, EINVAL for the root,
// "." or "..", ENOTEMPTY, EBUSY when it is open, or EIO.
int
unixv1_rmdir(int vol, const char *path)
{
unsigned w[V1_INODEWORDS];
unsigned p[V1_INODEWORDS];
unsigned ent[V1_DIRWORDS];
struct v1Look lk;
unsigned inum;
unsigned n;
unsigned e;

    if( !(inum = named(vol, path, &lk, w)) )
    {
        return (-1);
    }
    if( !(w[V1_I_FLAGS] & UNIXV1_IDIR) )
    {
        errno = ENOTDIR;
        return (-1);
    }
    if( !lk.named || (inum == lk.parent) ||
        ((lk.name[0] == V1_DOTDOT) && (lk.name[1] == V1_SPACES) && (lk.name[2] == V1_SPACES) &&
         (lk.name[3] == V1_SPACES)) )
    {
        errno = EINVAL;
        return (-1);
    }
    if( unixv1_coreFind(vol, inum) >= 0 )
    {
        errno = EBUSY;
        return (-1);
    }
    n = (w[V1_I_SIZE] / V1_DIRCHARS);
    for( e = 0; e < n; e++ )
    {
        if( unixv1_dirEntry(vol, w, e, ent) < 0 )
        {
            return (-1);
        }
        if( (ent[0] == 0) || (ent[0] == inum) )
        {
            continue;
        }
        if( (ent[0] != lk.parent) || (ent[1] != V1_DOTDOT) || (ent[2] != V1_SPACES) ||
            (ent[3] != V1_SPACES) || (ent[4] != V1_SPACES) )
        {
            errno = ENOTEMPTY;
            return (-1);
        }
    }
    if( (unixv1_remove(vol, lk.parent, lk.entry) < 0) || (unixv1_release(vol, inum, w) < 0) )
    {
        return (-1);
    }
    if( unixv1_iget(vol, lk.parent, p) < 0 )
    {
        return (-1);
    }
    unixv1_setLinks(p, (unixv1_links(p) - 1));
    return (unixv1_iput(vol, lk.parent, p));
}

// Sets path's mode bits on volume vol from mode, V1's u, x and the four
// permission bits for a file, and the four for a directory.
// Returns 0, or -1 with errno EBADF, ENOENT, ENOTDIR or EIO.
int
unixv1_chmod(int vol, const char *path, unsigned mode)
{
unsigned w[V1_INODEWORDS];
struct v1Look lk;
unsigned inum;
unsigned bits;

    if( !(inum = named(vol, path, &lk, w)) )
    {
        return (-1);
    }
    bits = ((w[V1_I_FLAGS] & UNIXV1_IDIR) ? V1_DIRMODE : V1_FILEMODE);
    w[V1_I_FLAGS] = ((w[V1_I_FLAGS] & (0777777 ^ bits)) | (mode & bits));
    return (unixv1_iput(vol, inum, w));
}

// Makes uid the owner of path on volume vol.
// Returns 0, or -1 with errno EBADF, ENOENT, ENOTDIR or EIO.
int
unixv1_chown(int vol, const char *path, unsigned uid)
{
unsigned w[V1_INODEWORDS];
struct v1Look lk;
unsigned inum;

    if( !(inum = named(vol, path, &lk, w)) )
    {
        return (-1);
    }
    w[V1_I_UID] = uid;
    return (unixv1_iput(vol, inum, w));
}
