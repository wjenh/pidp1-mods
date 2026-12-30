# Using packages with **c1**

This document describes packages, libraries in addition to C's that a **c1** program links by name.
It covers how a program names a package, where **c1** looks for one, what is compiled and linked, which
definition wins when two define the same name, and how to write and install a package of your own.

*UsingC1.md* describes the compiler, and its *Packages* section is the short form of this document.

This is version 1.6 and covers c1 version 1.11\
It is updated as needed, it is valid for later c1 versions.\
Edit date 30-Dec-2026

## What is a package?

A package is a directory of C source files with an include file that declares what the package contains.
It is not a compiled library, **c1** has no object files and no linker.
It compiles a program's files, its packages, and C's library files together into one am1 source each time
it runs.
A package is just source that **c1** adds to the compilation when the program asks for it.

- The package's `.c` files are in a directory named for the package, `Usr/lib/NAME/`.
- Its include file is `Usr/include/NAME.h`, which normally names the package, including it is
  usually enough to identify the package source.
- `Usr` is a directory along with c1's `Include` and `Lib`.
  In an installed pidp1-mods system `Usr` is `/opt/pidp1-mods/Tools/C1/Usr`.

As with C's library, only what the program actually uses is placed in the program.
A package the program names but never calls adds nothing.

**c1** comes with three packages that together make up its curses library, with `bsd`, which provides
compatibility shims for BSD programs, and with `unixv1`, which reads and writes Unix V1's file system on the IBM 1301 disk.
**c1** also comes with `terminfo`, which has the terminfo calls for the console's VT100, and also with `type30`,
which supports the light pen on the Type 30 display.

*The packages that come with c1* describes them.

## Using a package

A program names a package in any of three ways, and any one of them is sufficient:

- by including the package's include file when it has a `#pragma library(NAME)`, as every package include should
- by `#pragma library(NAME)` in any of the program's files
- by `-l NAME` or `-lNAME` on the command line

A program using curses needs only the include:

```
#include <curses.h>

int main(void)
{
    initscr();
    mvaddstr(10, 30, "Hello from the PDP-1");
    refresh();
    getch();
    endwin();
    return 0;
}
```

```
c1 hello.c
```

`curses.h` contains `#pragma library(curses)`, and the curses files name `cursescore`.
Both packages are compiled with the program with nothing needed on the command line.

Naming a package more than once does no harm.
Each package is compiled once, however often and however it is named.
A program that includes `<curses.h>` in five files and also gives `-lcurses` compiles curses once.

`-l` suits a package whose include file does not name it, or a program that declares the package's functions
itself and does not have its include file given.

## Where c1 looks

### Packages

A package is a directory, and **c1** looks for the directory NAME in this order:

1. each `-L dir` given, in the order given, up to 32 of them
2. `Usr/lib` in c1's `Usr` tree

The first directory that holds a directory NAME is the package, and the search stops there.
A package found under a `-L` directory replaces the one of the same name in `Usr/lib` entirely.
c1 never merges the two file by file.

The environment variable `C1_USR` names another `Usr` tree in place of the built-in one, for both
its `lib` and its `include`.
It replaces the entire tree, so c1 does not find the packages that come with it unless the new tree
also holds them.
To add a package of your own while keeping c1's, use `-L` and `-I` instead, as
*Keeping a package of your own outside c1* describes.

A package found nowhere is an error, reported at the `#pragma library` that named it or for its `-l`,
even under `-fsyntax-only`.

### Include files

Every include, a package's or C's, is searched for in this order:

1. each `-I dir` given, in the order given
2. c1's `Include`, which holds C's standard include files and `<pdp1/...>`
3. `Usr/include` in the `Usr` tree

Two consequences follow:

- c1 never reads a package include with the same name as a standard include, such as `limits.h`, since it
  finds the standard one first.
  Give every package include a name of its own, normally the package's name.
- `-L` adds nothing to the include search.
  A package kept outside c1's `Usr` tree needs a `-I` for its includes as well as a `-L` for its files.

## What is compiled and linked

c1 compiles every `.c` file in a named package's directory, in name order.
It ignores the other files there, such as any include files or notes, and any subdirectory.
Any include file present is assumed to be included by the C code there.

The order of the entire compilation is:

1. the program's files, in the order on the command line
2. the packages, in the order they were first named, each package's files in name order.
   A package that one of the files names is also added to the end of the list and compiled in the same order.
3. C's library

The command line's `-D`, `-U` and `-I` apply to a package's files exactly as to a program's files.
A `-D` is seen by the program and its packages, as `-DCURSES_340` does for curses.

Once everything is compiled, c1 places in the program only the functions and data that `main` or an
interrupt routine calls.
A package can be large but a program contains only what it calls.

`-map`'s run-time section gives each package that was called a line with its word count and the first
line of the program that called it.
For the example above compiled with `-DCURSES_340 -map`:

```
  package curses340      635 words  reached by main (hello.c:5), through initscr
  package cursescore     466 words  reached by main (hello.c:5), through initscr
```

A package's words count only the code actually used.
A function that the optimizer inlined into its caller is counted with the caller.
A package whose few small functions were all inlined has no line of its own.

## Which definition wins

When more than one place defines the same external name, function or variable:

| Defined in | Result |
|---|---|
| the program and a package | the program's is used, the package's is dropped, no message |
| a package and C's library | the package's is used, the library's is dropped, no message |
| the program and C's library | the program's is used, as always in c1 |
| two packages | an error, `multiple definition of 'NAME', in packages A and B` |
| two of the program's files | an error, as always |

The first two rows are deliberate.
They let a program supply its version of any one function of a package, and let a package supply its
version of a library function.
The price is that the replacement is silent.
A program that happens to define a function with the same name as one inside a package replaces the
package's function, and the package then calls the program's function instead.
For two packages, a variable defined with an initializer in both is an error.
A variable defined with no initializer in both is, as in classic C, one variable shared by both.

A package therefore names everything it makes external with a prefix of its own, as *Naming* describes.

## The packages that come with c1

c1's curses is three packages:

- `cursescore`, the screen, the calls and the keys, used by both of the others
- `curses`, output to a VT100 over a DCS2 telnet connection
- `curses340`, output to the Type 340 display, with keys still from the DCS2 telnet connection

`<curses.h>` names `curses`, or `curses340` when `CURSES_340` is defined, and each of those
names `cursescore`.
`<curses.h>` also names `terminfo`, the package that holds the terminfo calls for the console's VT100.
The `bsd` package's `<term.h>` also names `terminfo`, so a BSD program can use the terminfo calls without curses.
`CURSES_340` must be seen by every file that includes `<curses.h>`, so give it on the command line.
This is rogue's line from its Makefile in *FunStuff/C1Games/Rogue*, shortened here, where `nested.c`
comes first and every other source follows it:

```
c1 -console dcs -DCURSES_340 -DCURSES340_POOL=2500 -o rogue340 nested.c hit.c ... zap.c
```

*UsingC1.md*'s *The curses library* describes what curses does and the calls it has.

### `bsd`, for BSD programs

`bsd` lets a program written for 4.3BSD, FreeBSD or OpenBSD compile with its sources unchanged.
It adds the include files and calls that such a program expects and c1's library does not have, each as close
to BSD's as the PDP-1 allows.
The BSD games that come with c1 are built with it.
A game does usually need a configuration file with various #pragmas to configure what would have been
handled by the operating system, there is none for c1 programs.

A BSD program must be compiled with the package's include files ahead of c1's:

```
c1 -I /opt/pidp1-mods/Tools/C1/Usr/include/bsd -lbsd -o worm wormpragmas.c worm.c
```

- The `-I` is required.
  Most of the package's include files have the names of standard include files, such as `<stdio.h>`, `<stdlib.h>`
  and `<signal.h>`.
  Each one reads c1's include files of the same name and adds BSD's declarations, so it must be found before
  c1's `Include`.
- `-lbsd` names the package for a program that includes none of the include files that name it.
  Giving it always does no harm.

#### The pragma file

A BSD program has no `#pragma device`, `#pragma heap` or `#pragma args`, and its sources do not need to
be changed to add them.
The pragmas go in a file of their own, compiled with the program and named first on the command line.
The worm game's two windows need more than the default heap:

```
/* wormpragmas.c - c1's pragmas for worm.c, whose source is not changed. */

#pragma heap(all)
```

The tetris game keeps its high scores in a host file.
Its pragma file is named `0pragmas.c`, so `*.c` lists it first:

```
/* 0pragmas.c - c1's pragmas for tetris, whose sources are not changed. */

#pragma device(ufs(binary))
```

```
c1 -I /opt/pidp1-mods/Tools/C1/Usr/include/bsd -lbsd -o tetris *.c
```

BSD has no text and binary modes, so a BSD program writes `int` values and structures with `fwrite` to a
file opened without `b`.
In c1's text mode each char loses its 9th bit, and the values read back wrong.
`ufs(binary)` opens every host file in binary mode, and the values read back unchanged.
A text file written on the host then fails to read, with `EIO`.
`ufs(binary)` therefore suits a program whose host files are all written by the program.

#### What it adds

| Include file | Adds |
|---|---|
| `<sys/types.h>` | BSD's types, such as `u_char`, `u_int`, `u_long` and `u_int8_t` to `u_int32_t`, and `bool` as a `char` for a program that has no `<stdbool.h>` |
| `<sys/cdefs.h>` | the compiler markers, such as `__P`, `__dead`, `__unused` and `__RCSID`, each defined to nothing, and `__DECONST` |
| `<sys/param.h>` | `MAXLOGNAME`, `MAXPATHLEN`, `PATH_MAX`, `NBBY`, `MIN`, `MAX`, `nitems`, `howmany` and `roundup` |
| `<sys/endian.h>` | `htobe16` to `le32toh` |
| `<sys/stat.h>` | `struct stat`, `stat`, `fstat`, `chmod`, `mkdir`, `umask` and the `S_IS` macros |
| `<sys/time.h>` | `struct timeval`, `gettimeofday`, `settimeofday`, `getitimer`, `setitimer`, and the `timer` and `timespec` macros |
| `<sys/ioctl.h>` | `ioctl` with `TIOCGWINSZ`, and `struct winsize` |
| `<stdio.h>` | `fgetln` |
| `<stdlib.h>` | `random`, `srandom`, `srandomdev`, `arc4random`, `arc4random_uniform`, `getopt`, `strtonum`, `getprogname`, and a `getenv` with values |
| `<string.h>`, `<strings.h>` | `bcopy`, `bzero`, `bcmp`, `index`, `rindex`, `strdup`, `strlcpy`, `strlcat`, `strcasecmp`, `strncasecmp`, `strsep`, `strcasestr`, `strnstr`, `memccpy` and `ffs` |
| `<unistd.h>` | `usleep`, `sleep`, `getopt`, the user and group ids, `getpid`, `getlogin`, `_exit` and `unlink` |
| `<fcntl.h>` | `creat` |
| `<signal.h>` | `sig_t`, `SIGCONT`, `SIGTTIN`, `SIGTTOU`, `sigset_t` and its calls, `sigprocmask` and `kill` |
| `<errno.h>` | `EPERM`, `EINTR` and `ENAMETOOLONG` |
| `<err.h>` | `err`, `errx`, `errc`, `warn`, `warnx`, `warnc` and their `v` forms |
| `<time.h>` | `struct timespec` and `clock_gettime` |
| `<poll.h>` | `poll` and `ppoll` |
| `<termios.h>` | `OXTABS` |
| `<termcap.h>` | `tgetent`, `tgetstr`, `tgetflag`, `tgetnum`, `tgoto` and `tputs` |
| `<term.h>` | the termcap calls and `<termios.h>`, and terminfo's `TERMINAL`, `cur_term`, `setupterm`, `restartterm`, `set_curterm`, `del_curterm`, `tigetflag`, `tigetnum`, `tigetstr`, `tparm`, `tiparm`, `tiparm_s`, `tiscan_s`, `putp`, and every capability name, such as `cursor_address` and `clear_screen` |
| `<pwd.h>` | `getpwuid`, `getpwnam`, `getpwent`, `setpwent` and `endpwent` |

The `err` family names the program as `argv[0]` has it, and `getprogname` returns that name.

#### How the calls behave on the PDP-1

- **The environment.**
  `getenv` returns the value given for a name set in order by `$NAME=value` at the `#pragma args` prompt, by
  `-env NAME=value`, or by a `#pragma env`, so a program's pragma file can set `TERM` or `USER`.
  For a name given no value, `getenv` returns `vt100` for `TERM`, `.` for `HOME`, `user` for
  `USER` and `LOGNAME`, and NULL for any other name.
  `getlogin` and the `<pwd.h>` calls give the user `user` whatever value `USER` is given.
  Without `bsd`, c1's `getenv` returns only the values given, see *Values for getenv* in `UsingC1.md`.
- **The terminal.**
  The console is a fixed 80 by 24 VT100.
  The termcap calls find its entry for any terminal name, and `TIOCGWINSZ` on the console gives 24 rows
  and 80 columns.
  `OXTABS` is accepted in `c_oflag`, and tabs are sent unchanged.
- **Terminfo.**
  The terminfo calls use the same VT100 entry under terminfo's names, so `tigetstr` and `tgetstr` give
  the same strings.
  The entry has no padding, no `bel`, no keys and no `acsc`.
  `setupterm` takes any terminal name and succeeds.
  Each capability name in `<term.h>` is a constant that holds the VT100's value, even before `setupterm`
  is called.
  A flag is 1 or 0, a number is -1 when the VT100 has none, and a string is `NULL` when the VT100 has
  none.
  `tigetflag`, `tigetnum` and `tigetstr` give the same values by the short name.
  A name that the VT100 has as another kind gives -1, -2 or `(char *)-1`, as ncurses does.
  Any other name reads as a capability that the VT100 lacks.
  `restartterm` returns 0 even when no curses screen is open, where ncurses returns `ERR`.
- **Parameters in a string.**
  `tparm` and `tiparm` put their parameters into a string by terminfo's `%` language.
  Each parameter is an `int`.
  A string that prints a parameter as a string, by `%s` or `%l`, gives `NULL`, as ncurses 6.6 does for a
  string that is none of the terminal's capabilities.
  `tiparm_s` passes string parameters.
  In `%:+d` the `+` is the sign flag, as terminfo(5) describes, where ncurses 6.6 takes it as the
  operator.
  The variables `a` to `z` are cleared at each call, and `A` to `Z` keep their values from one call to
  the next.
  `putp` sends a string with its `$<..>` delays left out, since nothing needs padding.
- **`<term.h>` and `<curses.h>`.**
  `<term.h>` does not bring in the names of `<curses.h>`, and neither does ncurses' `<term.h>`.
  Some BSD programs that include `<term.h>` define names that `<curses.h>` also has.
- **Waiting for input.**
  `poll` and `ppoll` show the console ready to read when a key is waiting, and always ready to write.
  Only a DCS2 console has a key waiting, so on the typewriter a console read is never ready.
  Any other open descriptor is always ready.
  `poll` takes its timeout in milliseconds, and `ppoll` rounds its timeout up to the next millisecond.
  `ppoll` ignores its signal mask.
- **Time.**
  `clock_gettime` gives the milliseconds since the program started for `CLOCK_MONOTONIC`.
  For `CLOCK_REALTIME` it gives the seconds of `time()` and the milliseconds within the second.
  `gettimeofday` gives the same time as `CLOCK_REALTIME`, in UTC, and `settimeofday` changes nothing.
  `setitimer` with `ITIMER_REAL` sets c1's alarm, the same alarm that `alarm` sets.
  The other timers do nothing.
  `usleep` rounds its delay up to the next millisecond.
- **Signals.**
  A c1 signal arrives only at a console read or a wait, as *UsingC1.md*'s *Signals, `setjmp` and
  `longjmp`* describes.
  `sigprocmask` keeps the mask and reports it, but blocks nothing.
  `SIGCONT`, `SIGTTIN` and `SIGTTOU` have numbers, and `signal` refuses each with `SIG_ERR`.
  There is no job control, so `kill` to the program's pid with `SIGTSTP`, `SIGSTOP`, `SIGTTIN`,
  `SIGTTOU` or `SIGCONT` does nothing and returns 0.
  A ^Z handler that stops the program by `kill` returns, and the program continues.
  Any other signal, or any other pid, fails with `EPERM`.
- **Files.**
  `stat` opens the file for reading, through the devices the program names.
  A file it opens is a regular file, its size is found by reading to its end, and its times are the
  time of the call.
  `fstat` of the console gives a character device.
  `chmod` succeeds for a file it opens and changes nothing, `mkdir` fails with `EACCES`, and `umask`
  keeps a mask that nothing uses.
  `unlink` is `remove`, since a c1 file has one name and no other links.
  `creat` is `open` with `O_WRONLY`, `O_CREAT` and `O_TRUNC`.
  A host file that `creat` opens is a text file unless the program has `#pragma ufs(binary)`.
- **Numbers.**
  There is no 64-bit type, a variable of `u_int64_t` is an error at its declaration.
  `strtonum` takes `long` bounds, 36 bits.
  `random` is `rand`, so the two share one sequence of values from 0 to 0377777.
  `arc4random` gives 34 bits.
  `PATH_MAX` is `FILENAME_MAX`, 85, because BSD's 1024 would take 512 words for one buffer.
  The `le` forms of `<sys/endian.h>` reverse the 9-bit chars of an `int` or a `long`.
- **Lines and the end.**
  `fgetln` keeps one buffer from the heap for every stream, so a line is valid until the next `fgetln`
  on any stream.
  `_exit` ends the program without the `atexit` functions and without writing a stream's buffer.

### `unixv1`, Unix V1's file system on the IBM 1301

`unixv1` reads and writes the files of a Unix V1 file system on an IBM 1301 module, the one the PDP-1
Unix V1 kernel mounts as `dskM`.
`#include <unixv1.h>` names the package, and the program names the disk by `#pragma device(disk)`.

```
#include <unixv1.h>
#pragma device(disk)

int main(void)
{
    int vol, fd;

    vol = unixv1_mount("disk:1");
    fd = unixv1_creat(vol, "/tmp/note", UNIXV1_IREAD | UNIXV1_IWRITE | UNIXV1_IOREAD);
    unixv1_write(fd, "hello\n", 6);
    unixv1_close(fd);
    return unixv1_umount(vol);
}
```

- `unixv1_mount` takes a raw disk name.
  `disk:M` is the entire module M, the kernel's `dskM`, and `disk:M:F-L` is a file system from track F.
  The module must have twelve records of 64 words a track, or the mount fails with `EIO`.
- The calls are `unixv1_mount`, `unixv1_umount`, `unixv1_sync`, `unixv1_mkfs`, `unixv1_setuid`,
  `unixv1_open`, `unixv1_creat`, `unixv1_read`, `unixv1_write`, `unixv1_seek`, `unixv1_close`,
  `unixv1_link`, `unixv1_unlink`, `unixv1_mkdir`, `unixv1_rmdir`, `unixv1_chmod`, `unixv1_chown`,
  `unixv1_stat` and `unixv1_fstat`.
  Each call except `unixv1_setuid` returns -1 with `errno` set on failure.
- Paths start at the volume's root, with or without a leading `/`, and a name keeps only its first eight
  chars, as V1's kernel does.
- The package acts as the super-user and checks no permissions.
- A V1 byte is half a word, a c1 char, so a file's bytes are its chars with nothing converted.
- Writes are held in a buffer, at most four blocks, and written at `unixv1_close`, `unixv1_sync`,
  `unixv1_umount`, and at the program's end.
- `UNIXV1_NVOL` volumes, 4 by default, can be mounted simultaneously, and `UNIXV1_NFILE` files, 8 by
  default, can be open.
  Give either on the command line, as in `-DUNIXV1_NFILE=12`, so the package's files see it.

`<unixv1.h>` describes each call.

### `type30`, the light pen on the Type 30

`type30` finds and tracks the light pen on the Type 30 display.
`#include <type30/type30utils.h>` names the package.
Every coordinate is the Type 30's, with 0, 0 at the center of the screen.

- `findPen` sweeps rows of dots down the screen until the pen sees one and then returns that dot's coordinates.
  It sets the pen's aperture to `PEN_APERTURE200`.
- `trackPen` draws an invisible square of nine dots around the given coordinates.
  When the pen sees a dot, `trackPen` changes the coordinates to that dot's position and returns 1.
  It returns 0 if the pen sees nothing.
- `trackingParameters` sets the pen's aperture and the spacing of the dots for `trackPen`.
  A value of 0 keeps the current setting.
- `targetCross` draws a cross at the given coordinates with the Type 33 symbol generator, as a visible
  target for the pen.

`<type30/type30utils.h>` declares each call.

## Writing a package

A package is ordinary C for c1, nothing more.
A package's file can do anything a program's file can.
It can include any standard or `<pdp1/...>` include file, use `__asm`, use `#pragma bank`, or include another
package's include file and so use that package.

A package cannot see into c1's library.
It is compiled with the program's defines, not with the internal defines c1 gives its library.
It therefore cannot use `#ifdef` to learn the optimizer level, `-heapcheck`, or which devices the
program named.
It uses only what the include files in `Include` declare, the same as what a program can use.

### Layout

For a package named `queue`:

```
Usr/include/queue.h       the include file the program includes
Usr/lib/queue/queue.c     the package's files, one or several
```

A package's name is 1 to 64 letters, digits and underscores, the same in the directory's name, in
`#pragma library(...)` and in `-l`.
Case matters, as it does for the directory.

### The package primary include file

This declares the package's interface and names the package, a program needs only to include it:

```
/* queue.h - a fixed-size queue of ints, the queue package. */

#ifndef _QUEUE_H
#define _QUEUE_H

#pragma library(queue)

#define QUEUE_SIZE 64

typedef struct
{
    int head;
    int tail;
    int count;
    int items[QUEUE_SIZE];
} queue_t;

void queue_init(queue_t *qP);
int queue_put(queue_t *qP, int value);
int queue_get(queue_t *qP, int *valueP);

#endif
```

The pragma can be anywhere in the include file, including inside an `#ifdef`, as `<curses.h>` does to choose
between `curses` and `curses340`.
A package's files can also include its include file, and the package naming itself is still allowed.

### The files

```
/* queue.c - the queue package. */

#include <queue.h>

// Empties the queue.
void queue_init(queue_t *qP)
{
    qP->head = 0;
    qP->tail = 0;
    qP->count = 0;
}

// Adds value at the tail.
// Returns 0 when the queue is full, else 1.
int queue_put(queue_t *qP, int value)
{
    if( qP->count == QUEUE_SIZE )
    {
        return 0;
    }
    qP->items[qP->tail] = value;
    qP->tail = (qP->tail + 1) % QUEUE_SIZE;
    qP->count++;
    return 1;
}

// Takes the value at the head into *valueP.
// Returns 0 when the queue is empty, else 1.
int queue_get(queue_t *qP, int *valueP)
{
    if( qP->count == 0 )
    {
        return 0;
    }
    *valueP = qP->items[qP->head];
    qP->head = (qP->head + 1) % QUEUE_SIZE;
    qP->count--;
    return 1;
}
```

A package can be split across as many files as is convenient, up to 64.
Since only what is used is linked, splitting does not change what a program contains.

### Naming

A program's definition silently replaces a package's, and two packages defining one name is an error.
A package therefore follows these rules:

- Prefix every external name, function or variable, with the package's name, `queue_` here.
- Make a helper used by only one file `static`.
- A helper shared by several of the package's files cannot be `static`.
  Give it the prefix also, and declare it in a private include file, not in the one programs include.
- Do not start names with `__`.
  Those belong to c1 and its library, and a package's definition replaces the library's.

### A private include file

Declarations shared by a package's files but not meant for programs go in a include file inside the
package's directory, included by a quoted name.
c1 compiles only the `.c` files in the package directory, never a `.h` file.
The curses does this with `Usr/lib/cursescore/cursescore.h`, which the files of `curses` and `curses340`
include as `"../cursescore/cursescore.h"`.

### A package that uses another

A package uses another by including its pirmary include file, which names it.
The curses output packages each name `cursescore` this way, and a program naming `curses` gets
`cursescore` as well.

### Devices

The program names the devices it uses, with `#pragma device`, and a package does not.
c1 checks a program's devices once the program's files have been read, before any package is
compiled, and sets up c1's library for the devices the program named.
A package that opens files, or reads a device through the library, needs the program to name that
device, so its include file should say which devices it needs.
The curses, for example, needs the console on a DCS2 telnet connection.

## Installing a package

To make a package available to every program, copy it into c1's `Usr` tree:

```
Usr/include/NAME.h
Usr/lib/NAME/*.c
```

Nothing needs to be rebuilt, since **c1** reads the package's source each time a program names it.

Reinstalling c1 rebuilds `/opt/pidp1-mods/Tools/C1` from the release, so keep the original of a
package somewhere else and copy it in again after an update.

### Keeping a package of your own outside c1

A package does not have to be installed.
Lay it out the same way anywhere, a `lib` and an `include` next to each other, and point **c1** at it:

```
~/mylib/include/queue.h
~/mylib/lib/queue/queue.c
```

```
c1 -I ~/mylib/include -L ~/mylib/lib prog.c
```

`-L` finds the package's files and `-I` its include files, and both are needed.
c1's packages are still found, since `-L` and `-I` are searched first and `Usr` after them.

This is also the way to try a changed copy of one of c1's packages without touching the installed
one, since a package found by `-L` replaces the one of the same name in `Usr/lib`.

## Messages

| Message | Meaning |
|---|---|
| `no package 'NAME' in a -L directory or in .../Usr/lib` | the package's directory is in none of the places searched, at a `#pragma library` or for `-lNAME` |
| `#pragma library needs a package's name in parentheses` | the pragma is not `#pragma library(NAME)` with a valid name |
| `unexpected text after #pragma library(...)` | something follows the closing parenthesis |
| `-l takes a package's name, letters, digits and underscores, not ...` | an `-l` with an invalid name |
| `multiple definition of 'NAME', in packages A and B` | two packages define the same external name |
| `cannot read the package directory ...` | the directory exists but cannot be read |
| `too many files in the package directory ...` | more than 64 `.c` files |
| `more than 32 packages named` | the limit on packages in one program |
| `more than 32 -L directories` | the limit on `-L` |

An error in a package's file is reported with that file's path and line, like any other.

## Rules summary

- A package is `Usr/lib/NAME/*.c` with its include file `Usr/include/NAME.h`, and the include file has
  `#pragma library(NAME)`.
- A program names a package by including its include file, by `#pragma library(NAME)`, or by `-l NAME`.
  Each package is compiled once and only what the program uses is kept.
- `-L dir` is searched before `Usr/lib`, and `-I dir` before c1's include files and `Usr/include`.
  A package outside `Usr` needs both.
- Defining `C1_USR` replaces the entire `Usr` tree, c1's packages included.
- The program's definitions replace those in packages, and those in packages replace those in C's library, silently.
  Two packages defining one name is an error.
- Good practice is to prefix every external name in a package with the package's name and never start one with `__`.
- Never name a package include file the same as a standard include file, since c1 would never read it.
- The program names the devices, and a package's include file says which it uses.
- `-D`, `-U` and `-I` on the command line also apply to package files.
