/* pdp1/devctl.h - each device's settings.
   devctl(fd, request, arg) returns 0, or a value the request asks for, or
   -1 with errno set.

   DCS2, "dcs:PORT".
   "dcs" is the console's line 0, which takes only DC_CONNECTED, DC_HANGUP
   and DC_WAIT.
     DC_CONNECTED   Returns 1 when a caller is connected, else 0.
     DC_HANGUP      Hangs the caller up.
                    The line listens for the next caller.
     DC_WAIT        Listens again after a lost caller, when read gives 0
                    and write EPIPE.
                    Unless the descriptor is non-blocking, it waits for
                    the next caller.
     DC_ECHO        With arg 1, DCS2 echoes what the caller types.
                    With arg 0, it does not.
     DC_TELNET      With arg 1, uses telnet line ends and protocol.
                    With arg 0, uses neither.
     DC_FIODEC      With arg 1, moves FIODEC chars, converted by DCS2.
                    With arg 0, moves ASCII.
     DC_PORT        Listens on port arg instead.
   DC_TELNET, DC_FIODEC and DC_PORT reopen the channel, so a caller is
   dropped.

   The paper-tape reader, "ptr".
     DC_TIMEOUT     Sets the milliseconds with no frame, once one has
                    come, after which a read gives the end of the tape.
                    It is 1000 at open.
                    0 waits forever, as the machine does.

   The raw drum, "drum" and "drum:F-L", and microtape, "microtape:U".
     DC_SEEKBLOCK   Moves the position to block arg's first word.
                    A block is 0400 words, 512 chars.
                    On the drum the range's block j is track F + j / 16's
                    words (j % 16) * 0400 up.
                    The end, the device's last block + 1, is allowed.
     DC_FSSTATUS    Returns the last transfer's status as the block layer
                    gave it, unmapped.
                    It is 0, or an FS_E code of Am1Includes'
                    FILESYSTEM/fs.ah.
                    FS_EHALTED, 4, is a halt and can be repeated.
     DC_MOUNT       Mounts the tape image named arg on the drive by mmt,
                    for the tape only.
                    A name not starting with / is under
                    /opt/pidp1-mods/Microtapes.
                    A missing image is made a blank tape.
                    Returns 0, or 1 when mounted write-locked.
                    arg 0 unmounts the drive.
     DC_FORMAT      Makes the drum's tracks, the disk's tracks or the
                    tape an empty volume of the file system, with
                    #pragma device(fs).
                    A disk volume is at most 15,844 blocks.
                    With arg 0 it refuses, with EEXIST, tracks or a tape
                    whose directory blocks hold another program's data.
                    A nonzero arg formats them anyway.
                    Fails with EBUSY while a file of the volume is open.

   A file on a volume, "drum:F-L:NAME", "drum:F:NAME", "microtape:U:NAME",
   "disk:M:F-L:NAME" or "disk:M:F:NAME".
   A volume is formatted only through a raw descriptor.
     DC_SEEKBLOCK   Moves the position to the file's block arg's first
                    char, a block being 512 chars.
                    The end is allowed.
     DC_FSSTATUS    Returns the library's last status for the file,
                    unmapped.

   The line printer, "lpt" and "lpt:PATH".
     DC_LPTTYPE     Returns 62 or 64, the printer the program's
                    #pragma device names, lpt or lpt(64).
     DC_LPTSPACE    Prints the line gathered so far, even an empty one,
                    and spaces the paper by the printer's spacing format
                    arg, 0 to 7, which pidp1.config's lptLineSpacing sets.
                    By default format 7 is a form feed on both printers.
                    Format 0 is one line on the Type 62 and overstrike on
                    the Type 64.

   The IBM 1301 disk, "disk:M" and "disk:M:F-L".
     DC_DKLAYOUT    Fills the struct dk_layout at arg with the module's
                    words a record, its records a track and the range's
                    tracks.
     DC_SEEKBLOCK   Moves the position to record arg's first char.
                    The range's record j is track F + j / R's record
                    j % R + 1, R being the records a track.
                    The end is allowed.
                    A record past an int's reach is reached by lseek.
     DC_FLUSH       Writes the track buffer back, for every disk
                    descriptor.
     DC_DKWCHECK    With arg 1, every write on any disk descriptor is
                    checked by the 7631's write check, which takes about
                    a revolution (34 ms) more.
                    A difference fails with EIO.
                    With arg 0, as at the start, writes are not checked.
     DC_DKSENSE     Fills the char[10] at arg with the status word of the
                    last command that ended unusually, a char each, 0 to
                    077.
                    It holds zeros if no command has ended so this run.
     DC_DKFORMAT    Formats cylinders first to last of the module, as the
                    struct dk_format at arg gives them.
                    A track is cylinder x 40 + head, and each cylinder
                    lies entirely in the range.
                    Each track is six-bit, with records of recwords words
                    and records records a track.
                    The format track is written first, then every track's
                    record addresses as dsk1301 makes them, and its
                    records 0.
                    It takes about 2 s a cylinder.
                    Fails with EACCES, nothing written, unless the
                    operator has set ibm1301format=on.
                    Fails with EINVAL for cylinders outside the range, or
                    a layout over a track's capacity, which allows
                    records x (3 x recwords + 38) up to 2838.
                    The module's layout is found again at its next
                    transfer.

   01-Dec-2026 claude - comments cleaned for the release.
   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_DEVCTL_H
#define _C1_PDP1_DEVCTL_H

#define DC_CONNECTED 1
#define DC_HANGUP 2
#define DC_WAIT 3
#define DC_ECHO 4
#define DC_TELNET 5
#define DC_FIODEC 6
#define DC_PORT 7
#define DC_TIMEOUT 8
#define DC_SEEKBLOCK 9
#define DC_FSSTATUS 10
#define DC_MOUNT 11
#define DC_FORMAT 12
#define DC_LPTTYPE 13
#define DC_LPTSPACE 14
#define DC_DKLAYOUT 15
#define DC_FLUSH 16
#define DC_DKWCHECK 17
#define DC_DKSENSE 18
#define DC_DKFORMAT 19

// The disk's layout, from DC_DKLAYOUT.
struct dk_layout
{
    int recwords;       // words a record
    int records;        // records a track
    int tracks;         // tracks in the range
};

// The cylinders and layout DC_DKFORMAT writes.
struct dk_format
{
    int first;          // the first cylinder, 0 to 249
    int last;           // the last
    int recwords;       // words a record
    int records;        // records a track
};

int devctl(int fd, int request, ...);

#endif
