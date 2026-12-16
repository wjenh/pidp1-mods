/* unixv1p.h - the unixv1 package's private declarations, shared by its files.

   The file system's layout is V1's on a 1301 module, as the kernel's dsk.ac
   and s8.ac and the host's v0fs have it.
   Block 0 is the system block, and block 1 is unused.
   The i-node blocks start at 2, four 16-word i-nodes a block.
   The free map follows, a bit a block, set when free, 18 blocks a word,
   then the data.
   Every word of the disk is held unsigned, so no value is ever -0.

   The package's state is one struct, unixv1_g, holding the volumes, the
   open files and their in-core i-nodes, the track cache and the held writes.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _UNIXV1P_H
#define _UNIXV1P_H

#include <unixv1.h>

#define V1_BLOCKWORDS 64
#define V1_BLOCKCHARS 128
#define V1_TRACKBLOCKS 12
#define V1_TRACKWORDS (V1_BLOCKWORDS * V1_TRACKBLOCKS)
#define V1_TRACKCHARS (V1_BLOCKCHARS * V1_TRACKBLOCKS)
#define V1_HELD 4                   // the held writes' blocks
#define V1_MAXBLOCKS 120000         // a module's blocks, 250 cylinders of 480
#define V1_MAPBITS 18

// The system block's words.
#define V1_S_MAP 0                  // the map's first block
#define V1_S_MAPN 1                 // its blocks
#define V1_S_IBLK 2                 // the first i-node block
#define V1_S_NIBLK 3                // the i-node blocks
#define V1_S_LAST 4                 // the last block
#define V1_S_UNIQ 12                // the last unique number given

// The i-node's words.
#define V1_INODEWORDS 16
#define V1_INOPB 4
#define V1_I_FLAGS 0
#define V1_I_DSKPS 1
#define V1_NDSKPS 7
#define V1_I_UID 8
#define V1_I_NLKS 9                 // the links, -n in ones' complement
#define V1_I_SIZE 10                // in bytes
#define V1_I_UNIQ 11
#define V1_I_MTIME 12               // two words, the high first
#define V1_I_CTIME 14
#define V1_ROOT 4
#define V1_FIRSTINUM 33             // the kernel's icreat starts here, fixed files below
#define V1_MAXINODES 4095           // a dino's twelve bits of i-number
#define V1_MINIBLK 9
#define V1_MAXIBLK 1023
#define V1_MAXFILEBLOCKS (V1_NDSKPS * V1_BLOCKWORDS)
#define V1_MAXSIZE (V1_MAXFILEBLOCKS * V1_BLOCKCHARS)
#define V1_ROOTFLAGS 0400036        // as the kernel's mkfs, used, a directory, rw r-

// The directory entry's words.
#define V1_DIRWORDS 8
#define V1_DIRCHARS 16
#define V1_NAMEWORDS 4
#define V1_SPACES 0040040
#define V1_DOT 0056040
#define V1_DOTDOT 0056056

// The bits a mode can set, for creat and chmod, then for mkdir.
#define V1_FILEMODE 0317
#define V1_DIRMODE 017

// The held writes' classes, written in this order, the kernel's.
#define V1_C_DATA 0
#define V1_C_ZEROS 1
#define V1_C_IND 2
#define V1_C_MAP 3
#define V1_C_INODE 4
#define V1_C_DIR 5
#define V1_CLASSES 6

// A descriptor's access.
#define V1_FREAD 1
#define V1_FWRITE 2

// A mounted volume.
struct v1Vol
{
    int used;
    int fd;                         // the raw disk's descriptor
    unsigned rangeBlocks;           // the range's records
    unsigned mapBlock;              // the system block's layout
    unsigned mapBlocks;
    unsigned iBlock;
    unsigned iBlocks;
    unsigned last;
    unsigned nInodes;
    unsigned mapWords;              // the map's words, blocks 0 to last
    unsigned uniq;                  // the system block's unique number
    int sysDirty;                   // uniq changed since the system block was written
    unsigned allocWord;             // no free block lies in a map word below this
};

// An i-node held in core while a descriptor has its file open.
struct v1Core
{
    int refs;                       // the descriptors naming it, 0 when the slot is free
    int vol;
    unsigned inum;
    int dirty;                      // w changed since it was written
    unsigned w[V1_INODEWORDS];
};

// An open file.
struct v1File
{
    int core;                       // its v1Core plus one, 0 when the slot is free
    int access;                     // V1_FREAD, V1_FWRITE
    unsigned offset;                // in bytes
};

// A path looked up.
struct v1Look
{
    unsigned inum;                  // the file, 0 when not found
    unsigned parent;                // the directory holding the last name
    unsigned entry;                 // the entry's index there, when found
    unsigned name[V1_NAMEWORDS];    // the last name, packed, padded with spaces
    int named;                      // 0 for the root itself, "" or "/"
};

struct v1State
{
    struct v1Vol vol[UNIXV1_NVOL];
    struct v1Core core[UNIXV1_NFILE];
    struct v1File file[UNIXV1_NFILE];
    unsigned uid;                   // a new file's
    int registered;                 // the end's flush registered by atexit
    int trackValid;                 // track holds trackVol's track
    int trackVol;
    unsigned track;
    unsigned trackWords[V1_TRACKWORDS];
    int heldUsed[V1_HELD];
    int heldVol[V1_HELD];
    unsigned heldBlock[V1_HELD];
    int heldClass[V1_HELD];
    unsigned held[V1_HELD][V1_BLOCKWORDS];
};

extern struct v1State unixv1_g;

// In cache.c, the track cache and the held writes.
const unsigned *unixv1_blockRead(int vol, unsigned b);
unsigned *unixv1_blockHold(int vol, unsigned b, int cls, int fresh);
int unixv1_flush(void);
void unixv1_dropVol(int vol);

// In map.c, the free map and the i-node's blocks.
unsigned unixv1_alloc(int vol);
int unixv1_free(int vol, unsigned b);
int unixv1_bmap(int vol, unsigned *iP, unsigned k, int alloc, unsigned *bP);
int unixv1_trunc(int vol, unsigned *iP);

// In inode.c, i-nodes, links and times.
struct v1Vol *unixv1_volume(int vol);
int unixv1_coreFind(int vol, unsigned inum);
int unixv1_iget(int vol, unsigned inum, unsigned *iP);
int unixv1_iwrite(int vol, unsigned inum, const unsigned *iP);
int unixv1_iput(int vol, unsigned inum, const unsigned *iP);
unsigned unixv1_ialloc(int vol);
void unixv1_now(unsigned *tP);
int unixv1_links(const unsigned *iP);
void unixv1_setLinks(unsigned *iP, int n);
int unixv1_release(int vol, unsigned inum, unsigned *iP);

// In dir.c, paths and directories.
int unixv1_lookup(int vol, const char *path, struct v1Look *lkP);
int unixv1_dirEntry(int vol, unsigned *dP, unsigned e, unsigned *ent);
int unixv1_enter(int vol, unsigned dir, const unsigned *name, unsigned inum, unsigned uniq);
int unixv1_remove(int vol, unsigned dir, unsigned e);

// In volume.c, the volumes and the end's flush.
void unixv1_register(void);
int unixv1_syncVol(int vol);

// In file.c, a descriptor's file and its stat.
struct v1File *unixv1_fileOf(int fd);
int unixv1_openInode(int vol, unsigned inum, int access);
int unixv1_freeFile(void);
void unixv1_fillStat(unsigned inum, const unsigned *iP, struct unixv1_stat *stP);

#endif
