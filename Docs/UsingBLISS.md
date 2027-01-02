# Using **bliss**, the BLISS-18 compiler for the PDP-1

This document describes the **bliss** compiler and how to use it.
It does not teach BLISS.

The language is described by DEC's *BLISS Language Reference Manual*, May 1987, order number AA-H275E-TK,
referenced as *the manual* in this document.
A copy is included in the *Tools/BLISS/Docs* directory.

This document covers what is different on a PDP-1, what bliss adds, and how a program uses the emulated devices.

This is version 1.1 and covers bliss v1.0\
Edit date 02-Jan-2027

## What is BLISS?

BLISS was a language created in 1969 at Carnegie Mellon University by William A. Wulf and colleagues
on a DEC PDP-10 computer.
It was intended to be a high-level language to use for low-level machine programming instead of using an assembler.
Using a high-level language was controversial at the time because they were not particularly efficient, this
was to counter that.
CMU later made a PDP-11 version that was a PDP-10 hosted cross-compiler.

DEC researcher Ronald F. Brender was evaluating implementation languages for DEC to use which resulted in
DEC adopting BLISS for their internal projects and eventually building BLISS-16, BLISS-32, BLISS-36, and BLISS-64,
using BLISS-32 extensively for tools and utilities for OpenVMS.

However, for a variety of reasons, including the rise of C, BLISS didn't become popular outside of DEC and eventually
dropped out of use.

By the time DEC adopted BLISS, the early machines like the PDP-1, -4, and -7 were no longer in production.
But in the pidp1-mods tradition, *just because it wasn't done didn't mean it couldn't have been done*, and if
PDP-1s were still important, it certainly would have happened.
Those that object to 'contaminating history' or some such blather totally miss what the PDP-1 and the hacker era
were about, constant 'what if' and experimentation.

This is a BLISS cross compiler for the PDP-1.
It runs under Linux, compiles the modules of a program into C, then runs **c1** on them to make a loadable rim image
that loads and runs on the PDP-1.
This is just the initial version, coming next is one that directly generates assembler.

In keeping with DEC's historical numbering of BLISS versions by the target's word size, it's named
**BLISS-18**.
It is Common BLISS with the features of BLISS-36 changed from a 36-bit word size to the PDP-1's 18-bit word size.

It has:
- Every control expression, operator, and declaration of Common BLISS, with structures, fields, `PRESET` and `BIND`.
- Macros of every kind, and the lexical functions.
- The character functions, `CH$`.
- Condition handling, by `ENABLE`, `SIGNAL`, `SIGNAL_STOP` and `SETUNWIND`.
- Linkages to am1 routines and sequence break handlers.
- Functions for the PDP-1 hardware, from program flags to any IOT
- Am1 instructions in a routine.
- Terminal I/O using the calls of DEC's TUTIO package.
- All of c1's library and C functions in the same program.

## What it needs

To build **bliss**, gcc and make.\
To compile a program, **c1** and **am1**.\
Bliss runs c1 from the search path, then c1 runs am1.

The compiled programs need what c1 requires, see *UsingC1.md*.

## Building **bliss**

A standard pidp1-mods installation is expected and needed.\
In the *Tools/BLISS* directory:

```
make
```

This makes **bliss**.
`make install` also puts **bliss** in the *bin* directory with the other tools and creates
a link in /usr/local/bin.

`make uninstall` removes it and the link.

Bliss uses the run-time library in *Lib* in the directory that bliss was built in.
Build bliss again after moving that directory.

- `make C1=path` explicitly locates **c1**.
- `make -f <this dir>/Makefile SRCDIR=<this dir>` when run in another directory builds there and leaves the source
  directory clean.

## A first program

```bliss
! hello.bli - the first program.
MODULE hello (MAIN = start) =
BEGIN
REQUIRE 'TUTIO';

ROUTINE start : NOVALUE =
    BEGIN
    TTY_PUT_QUO('hello, world');
    TTY_PUT_CRLF()
    END;
END
ELUDOM
```

```
bliss hello.bli
```

This creates *hello.c*, *hello.am1* and *hello.rim* in the current directory.
Load *hello.rim* like any other tape, with *pdp1central*, *fastload*, or the reader.
With sense switch 6 on, the output appears on the Soroban typewriter.
With the switch off, the program waits for a telnet connection on port 2030.

It prints:

```
hello, world
```

`MAIN = start` identifies the routine where the program begins.
Only one module of a program has a `MAIN`.

The *Samples* directory has more programs, see *The samples*.

## Usage

```
bliss [-o prog] [-S] [-w] [-I dir] [-O0 | -O | -Os] [-console auto|punch|tty|dcs]
      [-banks n] [-homebank n] [-stackcheck] [-map] [-size] [-interp] [-fsyntax-only] [-dump-tree]
      [--version] [-variant n] [-direct | -nodirect] file.bli ... [file.c ...] [file.am1 ...]
```

Every *.bli* file of the program is given in one command.
A `.c` or `.am1` file is given to c1 with them.
A file named `-` is the standard input.

- **-o prog** names the output.
  Without it, the output is named after the first BLISS file.
  bliss replaces a *.c* file only if bliss wrote it.
- **-S** stops after writing the C.
- **-I dir** adds a directory to search for required files.
- **-variant n** sets the value of `%VARIANT`, which is otherwise 0.
- **-direct** turns the switch `DIRECT` on in each module that does not set it, see *Flags, switches, and IOTs as
  instructions*.
- **-nodirect** turns the switch off in every module, even one that turns it on.
- **-w** leaves out warnings.
- **-fsyntax-only** reports every error that bliss can find, and writes nothing.
- **-dump-tree** prints each routine as bliss read it, and stops.
- **-h** and **--help** print a summary of the options.
- **--version** prints the version and exits.
- **-O0**, **-O**, **-Os**, **-console**, **-banks**, **-homebank**, **-stackcheck**, **-map** and **-size**
  are c1's, see *UsingC1.md*.
- **-interp** is also c1's, and needs a c1 that was built for developers.
  c1 then runs the program on Linux.
  The program stops at a console read, an `ENABLE`, or anything in *The PDP-1* that is an instruction.

The exit status is 0, 1 when the program has errors, or 2 when the command is incorrect or a file cannot be read.

Bliss reports every error that it finds as `file:line: error: text`.
An error in a macro or a structure is reported at its line in the macro or structure, followed by the line that used
the macro or structure.

The environment variables `BLISS_LIB` and `BLISS_C1` override the locations built into bliss.

## BLISS-18

Where the manual marks something "BLISS-36 only", BLISS-18 has it with 36 read as 18.\
What the manual marks for BLISS-16 or BLISS-32 only is an error.

| Name | Value | Meaning |
|---|---|---|
| `%BPVAL` | 18 | the bits in a value |
| `%BPUNIT` | 18 | the bits in an addressable unit, which is a word |
| `%BPADDR` | 16 | the bits in an address |
| `%UPVAL` | 1 | the units in a value |

`.X<0, 6>` is the rightmost 6 bits of a word and `.X<12, 6>` is the leftmost 6.
**This is the reverse of the PDP-1 manuals, where bit 0 is the leftmost** just because that was
one of the dumbest decisions DEC ever made.

A name has up to 31 characters and is case insensitive.
BLISS has many reserved words and some are commonly-used names such as `FROM`, `TO`, `WORD`, `SHOW`, and `SET`.
Bliss reports a reserved word that is used as a name.

### 1's complement

The PDP-1 has 1's complement numbers, every other BLISS had 2's complement ones.
A number is from -131071 to 131071, and -1 is `%O'777776'`.
**All ones is not -1.**
All ones is minus zero, `%O'777777'`, and is written `NOT 0`.

| Subject | In BLISS-18 |
|---|---|
| `EQL`, `NEQ` | Compare all 18 bits, `NOT 0` is not equal to 0 |
| `LSS`, `GTR` and the rest | Compare signed numbers |
| `LSSU`, `GTRU` and the rest | Compare the 18 bits as an unsigned number |
| `+`, `-`, `*`, `/`, `MOD` | Never give minus zero |
| `+` and `-` that overflow | Wrap around, with no message |
| `*` that overflows | Keeps the low 17 bits of the product with its sign |
| `^` to the left | Brings in zeros and the sign is lost |
| `^` to the right | Copies the sign, so -10 ^ -2 is -2 |
| a test | Looks at the low bit alone, as in every BLISS |

These are the habits from 2's complement that fail:

- **A mask of -1.**
  The low bit of -1 is 0.
  Write `NOT 0` for all ones.
- **A test of -1.**
  -1 is false, since its low bit is 0.
  Use 1 for true.
- **-1 in a field.**
  `X<0, 8> = -1` stores `%O'376'`.
  A field that is fetched with sign extension is -1.
- **Negation by `NOT .X + 1`.**
  `NOT .X` alone is the negative.
- **The lowest bit that is 1, by `.X AND -.X`.**
  The result is always 0.

Bliss warns about each of these when it can detect them in the program.

```bliss
! signs.bli - 1's complement.
MODULE signs (MAIN = start) =
BEGIN
REQUIRE 'TUTIO';
OWN x, y;

ROUTINE start : NOVALUE =
    BEGIN
    x = 5;
    y = -5;
    TTY_PUT_INTEGER(.y, 8, 7);
    TTY_PUT_INTEGER(NOT .x, 10, 7);
    TTY_PUT_INTEGER(.x + .y, 8, 7);
    TTY_PUT_INTEGER(NOT 0, 8, 7);
    TTY_PUT_CRLF();
    x<0, 8> = .y;
    TTY_PUT_INTEGER(.x<0, 8, 0>, 10, 7);
    TTY_PUT_INTEGER(.x<0, 8, 1>, 10, 7);
    TTY_PUT_CRLF()
    END;
END
ELUDOM
```

It prints:

```
 777772     -5      0 777777
    250     -5
```

### What is left out

- Floating point
  `%E`, `%D`, `%G` and `%H` are errors, and there are no functions such as `ADDF`.
  A C function can do floating-point arithmetic for a program, see *C and am1 files*.
- `%ASCID`, `%ASCIC` and `%P`, which belong to other systems.
- `%SIXBIT` and `%RAD50_10`, which have `%FIODEC` and `%RAD50_18` in their place.
- `GLOBAL REGISTER`, `EXTERNAL REGISTER`, and a `REGISTER` with a number.
  A plain `REGISTER` is a `LOCAL`, since AC and IO cannot hold a variable
- The `OVERLAY` and `ORIGIN` attributes of a `PSECT`.
- Precompiled `LIBRARY` files.
  `LIBRARY` reads the same file that `REQUIRE` does.
- Listings.
  `%TITLE`, `%SBTTL` and `%PRINT` do nothing.
- Anything belonging to VMS or TOPS-20.

### What a program would notice

- `%BLISS18(...)` gives its text, and `%BLISS16`, `%BLISS32` and `%BLISS36` give nothing.
  A program that was written for all three of DEC's compilers needs a `%BLISS18` line.
- A loop that ends by itself has the value -1, as does a `SELECT` that selects nothing.
- A loop to a last value of 131071 or -131071 that is known only when the program runs does not end.
  A loop with a constant last value does end.
- A `CASE` or `SELECT` can have an empty action.
- `%NBITS` counts the bits of a 1's complement number, so -1 is 2.
- An error in the body of a structure is reported when the structure is used.
- `%INFORM` prints a line that begins with `note`.
- `LANGUAGE(COMMON)` in the module head makes bliss warn about what only BLISS-18 has.

## Files and modules

`REQUIRE 'name'` looks for `name`, then `name.req`, `name.r18` and `name.bli`.
It looks in the same location of the file that has the `REQUIRE`, then in each `-I` directory,
then in the bliss library.
Upper and lower case matter in the name of a file, but not in the library.

The library has two files for programs:

| File | What it has |
|---|---|
| `tutio.req` | terminal I/O |
| `condition.req` | the names of condition values |

**A program file named `tutio.bli` or `condition.bli` hides the library's file** when the `REQUIRE`
leaves out the `.req`.
Write `REQUIRE 'condition.req'` or give the program another name.

A `GLOBAL` name in one module is used in another by an `EXTERNAL`.
Give all the modules to bliss in one compile command.

```bliss
! main.bli - a program with two modules.
MODULE main (MAIN = start) =
BEGIN
REQUIRE 'TUTIO';
EXTERNAL ROUTINE total;
EXTERNAL calls;

ROUTINE start : NOVALUE =
    BEGIN
    total(1, 2);
    TTY_PUT_INTEGER(total(20, 22), 10, 0);
    TTY_PUT_INTEGER(.calls, 10, 3);
    TTY_PUT_CRLF()
    END;
END
ELUDOM

MODULE adder =
BEGIN
GLOBAL calls;

GLOBAL ROUTINE total(a, b) =
    BEGIN
    calls = .calls + 1;
    .a + .b
    END;
END
ELUDOM
```

It prints:

```
42  2
```

One file can have several modules, as this one does.
With the two files, *main.bli* and *adder.bli*, the command is `bliss main.bli adder.bli`.

A global name is the same name in C, in lower case.
`EXTERNAL ROUTINE PUTCHAR` is c1's `putchar`.
Every function in c1's library can be called.
`%NAME('Foo')` keeps its capitalization so a C name with mixed case can be used.

## Terminal I/O

`REQUIRE 'TUTIO'` gives a program these calls from DEC's package for BLISS-36.

| Call | What it does |
|---|---|
| `TTY_PUT_CHAR(ch)` | Writes a character |
| `TTY_PUT_QUO('text')` | Writes a quoted string |
| `TTY_PUT_CRLF()` | Ends the line |
| `TTY_PUT_ASCIZ(addr)` | Writes the string at an address, up to a character that is 0 |
| `TTY_PUT_MSG(addr, len)` | Writes `len` characters from an address |
| `TTY_PUT_INTEGER(value, radix, len)` | Writes a number |
| `TTY_GET_CHAR()` | Reads a character |
| `TTY_GET_LINE(addr, len)` | Reads a line into the `len` characters at an address and returns how many it stored |

The terminal is c1's console.
It is the Soroban typewriter with sense switch 6 on and a telnet connection to port 2030 with the switch off.
The `-console` option selects the typewriter, the telnet connection, or the punch when the program is compiled.

- `addr` is the address of a segment, such as `line`, and not a character pointer.
- **`TTY_PUT_INTEGER`** writes at least `len` characters, with spaces before the number.
  A longer number is written in full.
  Radix 10 has a sign.
  Any other radix from 2 to 16 is an unsigned 18 bits, so -1 in radix 8 is `777776`.
  A radix outside 2 to 16 is taken as 10.
- **`TTY_GET_CHAR`** returns 10, newline, at the end of a line.
- **`TTY_GET_LINE`** does not store the end of the line or count it, an empty line gives 0.
  It stores a 0 after the text if there is room so that `TTY_PUT_ASCIZ` can write the text.
  The rest of a line that is too long is dropped.
- `TTY_GET_CHAR` and `TTY_GET_LINE` return -1 at the end of the input.
- Input is a line at a time and a line can be corrected until RETURN is typed.

```bliss
! greet.bli - reads a name.
MODULE greet (MAIN = start) =
BEGIN
REQUIRE 'TUTIO';
LITERAL size = 30;
OWN name : VECTOR[CH$ALLOCATION(size)];

ROUTINE start : NOVALUE =
    BEGIN
    LOCAL length;
    TTY_PUT_QUO('What is your name? ');
    length = TTY_GET_LINE(name, size);
    IF .length LEQ 0 THEN RETURN;
    TTY_PUT_QUO('Hello ');
    TTY_PUT_MSG(name, .length);
    TTY_PUT_CRLF()
    END;
END
ELUDOM
```

When a telnet caller hangs up, the program ends at its next read or write.
If a program wants to continue, it should ignore the disconnect.

```
EXTERNAL ROUTINE %NAME('signal') : NOVALUE;
%NAME('signal')(1, 1);
```

Here 1 is `SIGHUP`, and the second 1 is `SIG_IGN`.
`%NAME` is needed since `SIGNAL` is a BLISS reserved word.

### Other files and devices

Use c1's library for everything else.
Declare each function `EXTERNAL ROUTINE` and pass a C string as a character pointer, which `CH$PTR` makes.

```bliss
! print.bli - writes a file on the punch.
MODULE print (MAIN = start, C1('device(ptp)')) =
BEGIN
EXTERNAL ROUTINE fopen, fputs, fclose;

ROUTINE start =
    BEGIN
    LOCAL file;
    file = fopen(CH$PTR(UPLIT(%ASCIZ 'ptp')), CH$PTR(UPLIT(%ASCIZ 'w')));
    IF .file EQL 0 THEN RETURN 1;
    fputs(CH$PTR(UPLIT(%ASCIZ %STRING('punched by BLISS', %CHAR(10)))), .file);
    fclose(.file);
    0
    END;
END
ELUDOM
```

`C1('device(ptp)')` in the module head names the devices that the program opens
as #pragma `device` does in C.
*UsingC1.md* has the device names.
An argument or a result that C declares as `long`, `float`, or `double` is two words and bliss cannot pass it.
Call such a function from a C function that you write.

## Characters and strings

A character has 9 bits, two per word.
The first is in the left half.

| Literal | Characters per word |
|---|---|
| `'text'`, `%ASCII 'text'` | 2 characters padded with zero only if needed |
| `%ASCIZ 'text'` | 2 characters with at least one 0 at the end |
| `%FIODEC 'text'` | 3 characters in 6-bit FIODEC code |
| `%RAD50_18 'text'` | 3 characters in radix 50 |
| `%C'x'` | 1 character as a number |

A character pointer is twice the word's address, plus 1 for the right half.
It is the same as C's `char *`.
The null pointer is 0 which `CH$FAIL` tests for.

`CH$ALLOCATION(n)` is how many words `n` characters need.

```bliss
! turn.bli - writes a string from its end to its beginning.
MODULE turn (MAIN = start) =
BEGIN
REQUIRE 'TUTIO';
EXTERNAL ROUTINE console_write;
LITERAL size = 6;
BIND text = CH$PTR(UPLIT('SPIDER'));
OWN turned : VECTOR[CH$ALLOCATION(size)];

ROUTINE start : NOVALUE =
    BEGIN
    LOCAL next;
    next = CH$PTR(turned);
    DECR i FROM size - 1 TO 0 DO
        CH$WCHAR_A(CH$RCHAR(CH$PLUS(text, .i)), next);
    TTY_PUT_MSG(turned, size);
    TTY_PUT_CHAR(%C' ');
    console_write(text, size);
    TTY_PUT_CRLF()
    END;
END
ELUDOM
```

It prints:

```
REDIPS SPIDER
```

c1's `console_write(pointer, n)` writes `n` characters from a character pointer.
`TTY_PUT_MSG` takes the address of a segment.

## The PDP-1

### Built-in functions

Each of these is declared by a `BUILTIN` before it is used, e.g. `BUILTIN SETFLAG, SENSE;`.

| Function | What it does |
|---|---|
| `IOT(code, io, ac; acOut)` | Executes an IOT with these values in IO and AC, and returns IO |
| `IOTSKIP(code, io, ac; ioOut, acOut)` | Executes an IOT that can skip and returns 1 if it skipped or 0 |
| `ROT(value, n)` | Rotates the 18 bits left, or right if `n` is negative |
| `LSH(value, n)` | Shifts with zeros brought in, left, or right if `n` is negative |
| `TESTWORD()` | Returns the test word switches |
| `SENSE(n)` | Returns 1 if sense switch `n` is on |
| `FLAG(n)` | Returns program flag `n` |
| `SETFLAG(n)`, `CLEARFLAG(n)` | Set and clear program flag `n`, 7 is all flags |
| `SBS_ON()`, `SBS_OFF()`, `SBS_CLEAR()` | Turn sequence breaks on and off and drop any pending ones |
| `SBS_REQUEST(n)`, `SBS_ENABLE(n)`, `SBS_DISABLE(n)` | Request, enable, and disable a break on channel `n` |
| `DPY(x, y, level)`, `DPYI(x, y, level)` | Draw a point on the Type 30, with and without a wait |
| `ACTUALCOUNT()`, `ACTUALPARAMETER(i)`, `ARGPTR()` | Return the actuals of a routine with the linkage `F10` |

- An IOT's code is the octal number that am1 would have after `iot`, written `%O'2032'` for `iot 2032`.
  It is a constant.
- **Use `IOTSKIP` for every IOT that can skip.**
  The skip would otherwise miss an instruction that c1 wrote.
- What is after the `;` in an actual list is where a result is stored.
  The `;` and what is after it can be left out.
- The brightness of a point is 4 if it is not given.

### Flags, switches, and IOTs as instructions

The switch `DIRECT` makes bliss write these as the instructions that an am1 programmer would use.
The switch is set in the module head, by `MODULE m (DIRECT) =`, or in a block, by `SWITCHES DIRECT;` and
`SWITCHES NODIRECT;`.
The switch is off unless the program or `-direct` turns it on.

| BLISS | Instructions |
|---|---|
| `SETFLAG(n)`, `CLEARFLAG(n)` | `stf n`, `clf n` |
| `FLAG(n)`, `SENSE(n)` | `szf` and `szs`, with the value |
| `TESTWORD()` | `lat` |
| `IOT(...)`, `IOTSKIP(...)` | the IOT in place, not as a function |

A flag or sense switch whose number is not a constant is a call to a C function.
Without the switch all of these are calls to C functions.

C1 can't keep a value in AC or IO across an instruction that bliss writes.
A loop that counts with a single `isp` keeps the `isp` with these instructions in its body with one exception.
C1 assumes every IOT is one that can skip,
so the `isp` is lost when the body ends with an `IOT` whose value is not used.
Each iteration then takes 25 microseconds more, or 50 if the loop does not step by 1.
`MACHOP('nop')` after the `IOT` keeps the `isp`, which is much faster.

### Increments and stores in part of a word

Each of these changes the word in memory with one instruction, and needs no switch.

| BLISS | Instructions |
|---|---|
| `X = .X + 1` | `idx x` |
| `X<0, 12> = .A` | `lac a`, `dap x` |
| `X<12, 6> = .A` | `lac a`, `rar 6s`, `dip x` |

c1 makes the `dap` and the `dip` at every level except `-O0`.
At `-O0` a store in a field takes about 7 words.
`MACHOP('lac %a', 'dap %x')` is a `dap` at every level.

### Any instruction

`MACHOP('...', ...)` runs am1 instructions, its value is what is in AC.
`MACHSKIP('...', ...)` does the same except its value is 1 if the last instruction skipped.
Both are declared by a `BUILTIN` and need no switch.

```bliss
! machop.bli - am1 instructions in a routine.
MODULE machop (MAIN = start) =
BEGIN
REQUIRE 'TUTIO';
BUILTIN MACHOP, MACHSKIP;
OWN low;

! Returns a value with its low three bits also in the high three.
ROUTINE shifted(value) =
    BEGIN
    MACHOP('cli', 'lac %value', 'rcr 3s', 'dio %low');
    .low OR .value
    END;

ROUTINE is_zero(value) =
    MACHSKIP('lac %value', 'sza');

ROUTINE start : NOVALUE =
    BEGIN
    TTY_PUT_INTEGER(shifted(5), 8, 0);
    TTY_PUT_INTEGER(is_zero(0), 8, 2);
    TTY_PUT_INTEGER(is_zero(5), 8, 2);
    TTY_PUT_CRLF()
    END;
END
ELUDOM
```

It prints:

```
500005 1 0
```

- `%name` is a segment, a local, a formal, or a `BIND` to one of them.
  A `LITERAL` gives its number.
  `%%` is a percent sign.
- The text is am1, so its numbers are octal.
- **The count of a shift or a rotate is written `3s`, not `3`.**
  In am1 `rcr 3` is a different instruction, which shifts two places.
- bliss warns when an `add`, `sub`, `jsp`, `jda` or `xct` has no `szo` after it,
  since c1 needs the overflow flag clear.
  The instructions `szo i spa sma` clear the flag.
- bliss warns when the last instruction of a `MACHOP` can skip.

### Banks

c1 decides where to put data and routines in banks by itself.
However, a program section can explicitly name a bank:

```
PSECT OWN = tables(BANK(2)), CODE = drivers(BANK(1));
```

The `OWN` segments and the routines after it go in banks 2 and 1.
`BANK(AUTO)` lets c1 choose again.
The attributes `READ`, `WRITE`, `EXECUTE`, and similar do nothing.

`MACHOP` and `MACHSKIP` name a segment in an instruction so the segment and the routine must be in the same bank.
c1 refuses a program where it can't put them together.

### Breaks

`LINKAGE on_break = INTERRUPT;` declares a linkage for the handler of a one-channel SBS break,
and `INTERRUPT(n)` for one of channel `n` for SBS16.
A routine with that linkage is `NOVALUE` and has no formals.

- A segment that a handler changes must be `VOLATILE`.
- `SBS_ON()` turns breaks on.
- A handler cannot have an `ENABLE` or a `SIGNAL`.

*ticks.bli* in the *Samples* directory is an example that counts the clock's breaks.

### Other settings for c1

`C1('text')` in the module head gives c1 the pragma `text`, #pragma text.
`MODULE m (MAIN = start, C1('console(none)')) =` is a program with no console, for example.

## Condition handling

This is in chapter 17 of the manual.
A routine with an `ENABLE` has a handler which is called when that routine or one that it called uses `SIGNAL`.

- `REQUIRE 'condition.req'` gives the names of the parts of a condition value, which is one word.

  | Bits | Meaning |
  |---|---|
  | 0 to 2 | the severity |
  | 3 to 16 | the code |
  | 17 | 1 for a condition that the program defines |

  `STS$VALUE(CODE = 1, SEVERITY = STS$K_ERROR)` makes a condition value.
- An actual of `ENABLE` must be `VOLATILE`.
- A handler is called with `SS$UNW` as the condition when its routine is ended by an unwind.
- A signal that no handler processes stops the program.
  If the program uses the console it prints a line first, such as `condition 001002 not handled`.
  A program that does not use the console halts with the condition value in AC.

A program can make a division by zero a signal using c1's function `signal`.
Here 8 is `SIGFPE`:

```bliss
! divide.bli - a division by zero as a signal.
MODULE divide (MAIN = start) =
BEGIN
REQUIRE 'TUTIO';
REQUIRE 'condition.req';
EXTERNAL ROUTINE %NAME('signal') : NOVALUE;
LITERAL
    sigfpe = 8,
    zero_divide = STS$VALUE(CODE = 1);
FORWARD ROUTINE divided : NOVALUE;

! c1 calls this on a division by zero, and it must be set again each time.
ROUTINE divided(number) : NOVALUE =
    BEGIN
    %NAME('signal')(sigfpe, divided);
    SIGNAL(zero_divide)
    END;

! Ends the routine with the ENABLE which then returns 99.
ROUTINE handler(signal_vector, mechanism, enable_vector) =
    BEGIN
    MAP signal_vector : REF VECTOR, mechanism : REF VECTOR;
    IF .signal_vector[1] EQL SS$UNW THEN mechanism[1] = 99 ELSE SETUNWIND();
    0
    END;

ROUTINE quotient(a, b) =
    BEGIN
    ENABLE handler;
    .a / .b
    END;

ROUTINE start : NOVALUE =
    BEGIN
    %NAME('signal')(sigfpe, divided);
    TTY_PUT_INTEGER(quotient(60, 5), 10, 0);
    TTY_PUT_INTEGER(quotient(60, 0), 10, 3);
    TTY_PUT_CRLF()
    END;
END
ELUDOM
```

It prints:

```
12 99
```

An `ENABLE` takes about 20 words and about 260 microseconds for each call of its routine.
The library for signals is about 150 words and is linked only into a program that uses signals.

## C and am1 files

### C functions

A C function in a file on the command line is called like any `EXTERNAL ROUTINE`.
Its arguments and its result must each be one word.
An address is passed as an `int *`, and a character pointer as a `char *`.

```bliss
! area.bli - floating point by a C function.
MODULE area (MAIN = start) =
BEGIN
REQUIRE 'TUTIO';
EXTERNAL ROUTINE circle;

ROUTINE start : NOVALUE =
    BEGIN
    TTY_PUT_INTEGER(circle(10), 10, 0);
    TTY_PUT_CRLF()
    END;
END
ELUDOM
```

```c
// circle.c - the area of a circle, to the nearest integer.
int circle(int radius)
{
    return (int)(3.14159f * radius * radius + 0.5f);
}
```

`bliss area.bli circle.c` compiles them.
It prints:

```
314
```

### am1 routines

A routine in an am1 file has a linkage that says how it is called and what AC and IO have.
`REGISTER = 0` is AC and `REGISTER = 1` is IO.
The actuals are before the `;` and the results are after it.

| Linkage | Call | Actuals |
|---|---|---|
| `JSP(REGISTER = 1)` | `jsp` | one in IO, since AC has the return address |
| `JDA(REGISTER = 0, REGISTER = 1)` | `jda` | AC, which the routine finds in its entry word, and IO |

The value of the call is what the routine leaves in AC.

```bliss
! swap.bli - an am1 routine with two results.
MODULE swap (MAIN = start) =
BEGIN
REQUIRE 'TUTIO';
LINKAGE
    both = JDA(REGISTER = 0, REGISTER = 1; REGISTER = 0, REGISTER = 1);
EXTERNAL ROUTINE
    exchange : both;

ROUTINE start : NOVALUE =
    BEGIN
    LOCAL a, b;
    exchange(1, 2; a, b);
    TTY_PUT_INTEGER(.a, 10, 0);
    TTY_PUT_INTEGER(.b, 10, 2);
    TTY_PUT_CRLF()
    END;
END
ELUDOM
```

```am1
// exchange.am1 - exchanges AC and IO.
// Entry: AC, IO = two values.
// Exit:  AC, IO = the same two values, exchanged.
// Called via jda.
exchange, 0
    dap exx
    dio ext
    lio exchange
    lac ext
exx, jmp .
ext, 0
```

`bliss swap.bli exchange.am1` compiles them.
It prints:

```
2 1
```

- c1 writes an am1 file with the name of the program.
  Give your am1 file another name, or use `-o`.
- A routine that is written in BLISS cannot have one of these linkages.
- The file has no title, `start`, or origin, see *UsingC1.md*, *Routines in an am1 file*.

## Errors when a program runs

c1's run-time errors are the program's errors.
A division by zero prints `fault 1 at` and an address, and halts with 1 in AC.
`-stackcheck` makes a recursion that is too deep stop with `fault 2`.
*UsingC1.md*, *Runtime errors*, has the list.

The *.am1* file shows the C line above each group of instructions and the C has the line number of the BLISS source
next to the instructions of `DIRECT` and `MACHOP`.
Search the *.am1* file to find what is at an address, with the help of c1's `-map`.

These are not checked when a program runs:
- a subscript outside of its segment
- a number that overflows
- a call with too few actuals, although bliss warns about one that it can see

## The samples

These are in *Tools/BLISS/Samples*.
`make` there compiles them all.

| Program | What it shows |
|---|---|
| `hello.bli` | the first program |
| `primes.bli` | a sieve in a `BITVECTOR`, and a loop that has a value |
| `queens.bli` | recursion, and `VECTOR`s |
| `words.bli` | the `CH$` functions, and a table with a `STRUCTURE` and `FIELD`s |
| `macros.bli` | tables that iterative and keyword macros make |
| `desk.bli` | a desk calculator, with `SIGNAL` and `ENABLE` for its errors |
| `bits.bli`, `ones.am1` | stores in parts of a word, `MACHOP`, and a routine in am1 |
| `ticks.bli` | a handler of the clock's sequence breaks |
| `star.bli` | a drawing on the Type 30 display |
