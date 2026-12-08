/* pdp1/devctl.h - each device's settings.
   devctl(fd, request, arg) returns 0, or a value the request asks for, or
   -1 with errno set.

   DCS2 ("dcs:PORT"; "dcs" is the console's line 0, which takes only
   DC_CONNECTED, DC_HANGUP and DC_WAIT):
     DC_CONNECTED   1 when a caller is connected now, else 0
     DC_HANGUP      hang the caller up; the line listens for the next
     DC_WAIT        after a lost caller (read gives 0, write EPIPE), listen
                    again and, unless the descriptor is non-blocking, wait
                    for the next caller
     DC_ECHO        arg 1: DCS2 echoes what the caller types; 0: it does not
     DC_TELNET      arg 1: telnet line ends and protocol; 0: none
     DC_FIODEC      arg 1: FIODEC chars, converted by DCS2; 0: ASCII
     DC_PORT        arg: listen on this port instead
   DC_TELNET, DC_FIODEC and DC_PORT reopen the channel, so a caller is
   dropped.

   The paper-tape reader ("ptr"):
     DC_TIMEOUT     arg: the milliseconds with no frame, once one has come,
                    after which a read gives the end of the tape (1000 at
                    open); 0 waits for ever, as the machine does

   The raw drum ("drum", "drum:F-L") and microtape ("microtape:U"):
     DC_SEEKBLOCK   arg: the position becomes block arg's first word, a block
                    being 0400 words (512 chars); on the drum the range's
                    block j is track F + j / 16's words (j % 16) * 0400 up.
                    The end, the device's last block + 1, is allowed
     DC_FSSTATUS    the last transfer's status as the block layer gave it,
                    unmapped: 0, or an FS_E code of Am1Includes'
                    FILESYSTEM/fs.ah (FS_EHALTED 4, a halt, may be repeated)
     DC_MOUNT       the tape only.
                    arg: a tape image's name, mounted on the drive by mmt
                    (a name not starting with / is under
                    /opt/pidp1-mods/Microtapes; a missing image is made a
                    blank tape); returns 0, or 1 when mounted write-locked.
                    arg 0 unmounts the drive
     DC_FORMAT      with #pragma device(fs), make the drum's tracks or the
                    tape an empty volume of the file system.
                    arg 0 refuses (EEXIST) tracks or a tape whose directory
                    blocks hold another program's data; nonzero formats
                    them anyway.
                    EBUSY while a file of the volume is open

   A file on a volume ("drum:F-L:NAME", "drum:F:NAME", "microtape:U:NAME");
   a volume is formatted only through a raw descriptor:
     DC_SEEKBLOCK   arg: the position becomes the file's block arg's first
                    char, a block being 512 chars; the end is allowed
     DC_FSSTATUS    the library's last status for the file, unmapped

   The line printer ("lpt", "lpt:PATH"):
     DC_LPTTYPE     62 or 64: the printer the program's #pragma device
                    names, lpt or lpt(64)
     DC_LPTSPACE    arg 0 to 7: print the line gathered so far, even an
                    empty one, and space the paper by the printer's spacing
                    format arg (pidp1.config's lptLineSpacing; by default
                    format 7 is a form feed on both, format 0 one line on
                    the Type 62 and overstrike on the Type 64)

   01-Dec-2026 claude - comments cleaned for the release.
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

int devctl(int fd, int request, ...);

#endif
