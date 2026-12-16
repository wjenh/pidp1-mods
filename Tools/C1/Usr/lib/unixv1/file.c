/* file.c - the unixv1 package's open files.

   A descriptor names an in-core i-node, shared by every descriptor on the
   same file, and keeps its own offset in bytes.
   A V1 byte is half a word, a c1 char, so a block's 128 bytes are its 64
   words seen as chars.
   A write takes blocks as it goes, the block's old words read first unless
   the write covers it whole.
   The i-node is written at the last close, which also frees a file whose
   last link went while it was open.
   Every close writes the held blocks.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include "unixv1p.h"
#include <string.h>

// Returns the open file fd, or 0 with errno EBADF.
struct v1File *
unixv1_fileOf(int fd)
{
    if( (fd < 0) || (fd >= UNIXV1_NFILE) || (unixv1_g.file[fd].core == 0) )
    {
        errno = EBADF;
        return (0);
    }
    return (&unixv1_g.file[fd]);
}

// Returns a free descriptor, or -1 with errno EMFILE.
int
unixv1_freeFile(void)
{
int fd;

    for( fd = 0; fd < UNIXV1_NFILE; fd++ )
    {
        if( unixv1_g.file[fd].core == 0 )
        {
            return (fd);
        }
    }
    errno = EMFILE;
    return (-1);
}

// Opens i-node inum of volume vol with access, of V1_FREAD and V1_FWRITE.
// Returns the descriptor, or -1 with errno EMFILE or EIO.
int
unixv1_openInode(int vol, unsigned inum, int access)
{
unsigned w[V1_INODEWORDS];
struct v1Core *cP;
int fd;
int c;

    if( (fd = unixv1_freeFile()) < 0 )
    {
        return (-1);
    }
    if( (c = unixv1_coreFind(vol, inum)) < 0 )
    {
        // A free descriptor means a free in-core slot.
        if( unixv1_iget(vol, inum, w) < 0 )
        {
            return (-1);
        }
        for( c = 0; unixv1_g.core[c].refs > 0; c++ )
        {
        }
        cP = &unixv1_g.core[c];
        memcpy(cP->w, w, (V1_INODEWORDS * sizeof(unsigned)));
        cP->vol = vol;
        cP->inum = inum;
        cP->dirty = 0;
    }
    unixv1_g.core[c].refs++;
    unixv1_g.file[fd].core = (c + 1);
    unixv1_g.file[fd].access = access;
    unixv1_g.file[fd].offset = 0;
    return (fd);
}

// Opens path on volume vol, mode 0 to read, 1 to write, 2 both.
// Returns the descriptor, or -1 with errno EBADF for no volume, EINVAL, ENOENT,
// ENOTDIR, ENODEV for a special file, EISDIR for a directory to write, EMFILE or EIO.
int
unixv1_open(int vol, const char *path, int mode)
{
unsigned w[V1_INODEWORDS];
struct v1Look lk;
int access;

    if( !unixv1_volume(vol) )
    {
        return (-1);
    }
    if( mode == 0 )
    {
        access = V1_FREAD;
    }
    else if( mode == 1 )
    {
        access = V1_FWRITE;
    }
    else if( mode == 2 )
    {
        access = (V1_FREAD | V1_FWRITE);
    }
    else
    {
        errno = EINVAL;
        return (-1);
    }
    if( unixv1_lookup(vol, path, &lk) < 0 )
    {
        return (-1);
    }
    if( lk.inum == 0 )
    {
        errno = ENOENT;
        return (-1);
    }
    if( unixv1_iget(vol, lk.inum, w) < 0 )
    {
        return (-1);
    }
    if( w[V1_I_FLAGS] & UNIXV1_ISPECIAL )
    {
        errno = ENODEV;
        return (-1);
    }
    if( (w[V1_I_FLAGS] & UNIXV1_IDIR) && (access & V1_FWRITE) )
    {
        errno = EISDIR;
        return (-1);
    }
    return (unixv1_openInode(vol, lk.inum, access));
}

// Makes path on volume vol a new file with V1's mode bits, or empties the
// file there, keeping its mode, and opens it to write.
// Returns the descriptor, or -1 with errno EBADF for no volume, ENOENT,
// ENOTDIR, EISDIR, ENODEV, EMFILE, ENOSPC, EFBIG or EIO.
int
unixv1_creat(int vol, const char *path, unsigned mode)
{
unsigned w[V1_INODEWORDS];
struct v1Vol *vP;
struct v1Look lk;
unsigned inum;
int e;

    if( !(vP = unixv1_volume(vol)) )
    {
        return (-1);
    }
    if( (unixv1_lookup(vol, path, &lk) < 0) || (unixv1_freeFile() < 0) )
    {
        return (-1);
    }
    if( lk.inum != 0 )
    {
        if( unixv1_iget(vol, lk.inum, w) < 0 )
        {
            return (-1);
        }
        if( w[V1_I_FLAGS] & UNIXV1_IDIR )
        {
            errno = EISDIR;
            return (-1);
        }
        if( w[V1_I_FLAGS] & UNIXV1_ISPECIAL )
        {
            errno = ENODEV;
            return (-1);
        }
        if( (unixv1_trunc(vol, w) < 0) || (unixv1_iput(vol, lk.inum, w) < 0) )
        {
            return (-1);
        }
        return (unixv1_openInode(vol, lk.inum, V1_FWRITE));
    }

    // a new i-node, one link, the user's, as the kernel's icreat makes it
    if( !(inum = unixv1_ialloc(vol)) )
    {
        return (-1);
    }
    memset(w, 0, (V1_INODEWORDS * sizeof(unsigned)));
    w[V1_I_FLAGS] = (UNIXV1_IUSED | (mode & V1_FILEMODE));
    w[V1_I_UID] = unixv1_g.uid;
    unixv1_setLinks(w, 1);
    vP->uniq++;
    vP->sysDirty = 1;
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
        // no entry, so the i-node goes free again
        e = errno;
        w[V1_I_FLAGS] = 0;
        unixv1_iput(vol, inum, w);
        errno = e;
        return (-1);
    }
    return (unixv1_openInode(vol, inum, V1_FWRITE));
}

// Reads up to count bytes of fd at its offset into buf.
// Returns the bytes read, 0 at the end, or -1 with errno EBADF, EINVAL or
// EIO.
int
unixv1_read(int fd, void *buf, int count)
{
struct v1File *fP;
struct v1Core *cP;
const unsigned *pP;
char *dstP;
unsigned size;
unsigned b;
int done;
int n;
int boff;

    if( !(fP = unixv1_fileOf(fd)) )
    {
        return (-1);
    }
    if( !(fP->access & V1_FREAD) )
    {
        errno = EBADF;
        return (-1);
    }
    if( count < 0 )
    {
        errno = EINVAL;
        return (-1);
    }
    cP = &unixv1_g.core[fP->core - 1];
    size = cP->w[V1_I_SIZE];
    if( fP->offset >= size )
    {
        return (0);
    }
    if( (unsigned)count > (size - fP->offset) )
    {
        count = (int)(size - fP->offset);
    }
    dstP = (char *)buf;
    done = 0;
    while( done < count )
    {
        boff = (int)(fP->offset % V1_BLOCKCHARS);
        n = (V1_BLOCKCHARS - boff);
        if( n > (count - done) )
        {
            n = (count - done);
        }
        if( unixv1_bmap(cP->vol, cP->w, (fP->offset / V1_BLOCKCHARS), 0, &b) < 0 )
        {
            return ((done > 0) ? done : -1);
        }
        if( b == 0 )
        {
            memset((dstP + done), 0, n);
        }
        else
        {
            if( !(pP = unixv1_blockRead(cP->vol, b)) )
            {
                return ((done > 0) ? done : -1);
            }
            memcpy((dstP + done), ((const char *)pP + boff), n);
        }
        done = (done + n);
        fP->offset = (fP->offset + n);
    }
    return (done);
}

// Writes count bytes of buf to fd at its offset.
// Returns the bytes written, fewer when the volume fills or the file
// reaches its largest, or -1 with errno EBADF, EINVAL, ENOSPC, EFBIG or
// EIO when none is.
int
unixv1_write(int fd, const void *buf, int count)
{
struct v1File *fP;
struct v1Core *cP;
unsigned *hP;
const char *srcP;
unsigned b;
int done;
int n;
int boff;

    if( !(fP = unixv1_fileOf(fd)) )
    {
        return (-1);
    }
    if( !(fP->access & V1_FWRITE) )
    {
        errno = EBADF;
        return (-1);
    }
    if( count < 0 )
    {
        errno = EINVAL;
        return (-1);
    }
    cP = &unixv1_g.core[fP->core - 1];
    srcP = (const char *)buf;
    done = 0;
    while( done < count )
    {
        boff = (int)(fP->offset % V1_BLOCKCHARS);
        n = (V1_BLOCKCHARS - boff);
        if( n > (count - done) )
        {
            n = (count - done);
        }
        // bmap may change the i-node even when it fails
        cP->dirty = 1;
        if( unixv1_bmap(cP->vol, cP->w, (fP->offset / V1_BLOCKCHARS), 1, &b) < 0 )
        {
            break;
        }
        if( !(hP = unixv1_blockHold(cP->vol, b, V1_C_DATA, (n == V1_BLOCKCHARS))) )
        {
            break;
        }
        memcpy(((char *)hP + boff), (srcP + done), n);
        done = (done + n);
        fP->offset = (fP->offset + n);
        if( fP->offset > cP->w[V1_I_SIZE] )
        {
            cP->w[V1_I_SIZE] = fP->offset;
        }
    }
    if( done == 0 )
    {
        return ((count == 0) ? 0 : -1);
    }
    unixv1_now(&cP->w[V1_I_MTIME]);
    return (done);
}

// Moves fd's offset to offset from the start (whence 0), from where it is
// (1) or from the end (2).
// Returns the new offset, or -1 with errno EBADF, or EINVAL for another
// whence or an offset before the start or past a file's largest.
long
unixv1_seek(int fd, long offset, int whence)
{
struct v1File *fP;
long pos;

    if( !(fP = unixv1_fileOf(fd)) )
    {
        return (-1L);
    }
    if( whence == 0 )
    {
        pos = offset;
    }
    else if( whence == 1 )
    {
        pos = ((long)fP->offset + offset);
    }
    else if( whence == 2 )
    {
        pos = ((long)unixv1_g.core[fP->core - 1].w[V1_I_SIZE] + offset);
    }
    else
    {
        errno = EINVAL;
        return (-1L);
    }
    if( (pos < 0L) || (pos > (long)V1_MAXSIZE) )
    {
        errno = EINVAL;
        return (-1L);
    }
    fP->offset = (unsigned)pos;
    return (pos);
}

// Closes fd, writing its i-node at the file's last close, or freeing the
// file when its last link has gone, then writing the held blocks.
// Returns 0, or -1 with errno EBADF or EIO.
int
unixv1_close(int fd)
{
unsigned w[V1_INODEWORDS];
struct v1File *fP;
struct v1Core *cP;
int status;
int freed;

    if( !(fP = unixv1_fileOf(fd)) )
    {
        return (-1);
    }
    cP = &unixv1_g.core[fP->core - 1];
    fP->core = 0;
    status = 0;
    cP->refs--;
    if( cP->refs == 0 )
    {
        // The slot is free, so these go to the i-node's block.
        memcpy(w, cP->w, (V1_INODEWORDS * sizeof(unsigned)));
        freed = ((w[V1_I_FLAGS] & UNIXV1_IUSED) && (unixv1_links(w) == 0));
        if( freed )
        {
            status = unixv1_release(cP->vol, cP->inum, w);
        }
        else if( cP->dirty )
        {
            status = unixv1_iwrite(cP->vol, cP->inum, w);
        }
    }
    if( unixv1_flush() < 0 )
    {
        status = -1;
    }
    return (status);
}

// Fills *stP from the words at iP of i-node inum.
void
unixv1_fillStat(unsigned inum, const unsigned *iP, struct unixv1_stat *stP)
{
int i;

    stP->st_ino = inum;
    stP->st_flags = iP[V1_I_FLAGS];
    for( i = 0; i < V1_NDSKPS; i++ )
    {
        stP->st_addr[i] = iP[V1_I_DSKPS + i];
    }
    stP->st_uid = iP[V1_I_UID];
    stP->st_nlink = unixv1_links(iP);
    stP->st_size = iP[V1_I_SIZE];
    stP->st_uniq = iP[V1_I_UNIQ];
    stP->st_mtime = (((unsigned long)iP[V1_I_MTIME] << 18) | iP[V1_I_MTIME + 1]);
    stP->st_ctime = (((unsigned long)iP[V1_I_CTIME] << 18) | iP[V1_I_CTIME + 1]);
}

// Fills *stP from the i-node of fd's file.
// Returns 0, or -1 with errno EBADF.
int
unixv1_fstat(int fd, struct unixv1_stat *stP)
{
struct v1File *fP;
struct v1Core *cP;

    if( !(fP = unixv1_fileOf(fd)) )
    {
        return (-1);
    }
    cP = &unixv1_g.core[fP->core - 1];
    unixv1_fillStat(cP->inum, cP->w, stP);
    return (0);
}

// Fills *stP from the i-node of path on volume vol.
// Returns 0, or -1 with errno EBADF for no volume, ENOENT, ENOTDIR or EIO.
int
unixv1_stat(int vol, const char *path, struct unixv1_stat *stP)
{
unsigned w[V1_INODEWORDS];
struct v1Look lk;

    if( !unixv1_volume(vol) || (unixv1_lookup(vol, path, &lk) < 0) )
    {
        return (-1);
    }
    if( lk.inum == 0 )
    {
        errno = ENOENT;
        return (-1);
    }
    if( unixv1_iget(vol, lk.inum, w) < 0 )
    {
        return (-1);
    }
    unixv1_fillStat(lk.inum, w, stP);
    return (0);
}
