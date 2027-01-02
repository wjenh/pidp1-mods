# Using **c1**, the C compiler for the PDP-1

This document describes the **c1** C compiler and how to use it.
It is not a guide to C: it covers what is specific to C on the PDP-1, the command line, how the
compiler differs from C99, what its data types mean on an 18-bit 1's complement machine, and how a
program uses the emulated devices.

This is version 2.4 and covers c1 v2.4\
It is updated as needed, it is valid for later c1 versions.\
Edit date 2-Jan-2027

## What is **c1**?

A C cross compiler for the PDP-1.
It runs under Linux, compiles a C program into **am1** source, then runs **am1** on it to make a
loadable rim image that loads and runs on the PDP-1.

It compiles C89 with most of C99's additions and it understands the PDP-1 architecture.
It can transparently deal with all banks of memory, drum overlays, and the PDP-1 devices,
which a program opens as files or via library functions.
It provides direct support for the Type 30 and Type 340 displays.

Features supported include:
- C89, with C99's `for` declarations, `_Bool`, `inline`, `restrict`, designated initializers, compound
  literals and declarations mixed with statements
- `int` of 18 bits, `char` of 9, `long` of 36, `float` of 36, and `double` of 54.
  Floating point operations are done in software.
- The C89 library and most of the C99 library, linking only as much as the program uses.
- Recursion, function pointers, variable arguments, `setjmp` and `longjmp`, and signals.
- Programs of up to 16 banks, 64K words, automatically placed by the compiler, and drum overlays
  also placed by the compiler.
  The automatic placement can be overridden by directives in the program.
- A heap for `malloc` and its variants automatically managed in whatever banks are free.
- Stdin/stdout/stderr on the typewriter or on a telnet port with line editing, a command line, and ^C.
- Devices are accessed as files: the typewriter, paper tape, DCS2 telnet lines, the drum, microtape, a file
  system on the drum or a tape, the line printers, the plotter, and the Linux host's native files.
- The Type 30 and Type 340 displays, the Type 33 symbol generator, the light pen, the BBN and
  ChronoLog clocks.
- Packages in addition to C's library, including a curses library for full-screen programs on a telnet terminal or the
  Type 340.
- Sequence breaks and interrupt routines using the standard one-channel system or the 16-channel system.
- am1 assembler inside a C function, `__asm`.
- An optimizer with levels for speed and for space.

## What it needs

To build and run **c1**, gcc, flex, bison, make, and **am1** v5.16 or later.
`-size` reads the overlays' sizes as am1 v5.16 reports them.
c1 runs **am1** from the search path.
**am1** finds its includes as usual in `/opt/pidp1-mods/Am1Includes`.

The compiled programs use 2 PDP-1D instructions, lai and lia, which the distributed
configuration enables by default.
The devices a program uses are configured via the pidp1.config file as for any other use.

## Building **c1**

In this directory:

```
make
```

This makes **c1**.
It uses the headers (`Include/`), the library (`Lib/`), the runtime sources (`Runtime/`) and the
packages (`Usr/`) in its install directory.
The locations are built into c1 by the make.

- `make AM1=path` explicitly locates **am1** and `make AM1INCLUDE=path` the root of its includes.
- `make -f <this dir>/Makefile SRCDIR=<this dir>` when run in another directory builds there and leaves
  the source directory clean.

The compiled-in locations can also be overridden when c1 runs by environment variables, see *Usage*.

## Usage

```
c1 [-o prog] [-I dir] [-D name[=value]] [-U name] [-include file] [-S]
   [-L dir] [-l name] [-env NAME=value] [-v] [-w]
   [-O0 | -O | -Os] [-restartable] [-console auto|punch|tty|dcs]
   [-banks n] [-homebank n] [-map] [-size] [-stackcheck] [-fpcheck]
   [-heapcheck] [-fsyntax-only] file.c ... [file.am1 ...]
```

c1 with no arguments prints this and exits.

c1 with -v, regardless of any other flags, prints its version and exits with status 0.

If multiple `.c` files make one program, c1 compiles them all at the same time with the library and runtime files,
into one am1 source.
There are no object files or linker, everything is built at one time.
An argument ending in `.am1` is an am1 file, assembled with the program, see *Routines in an am1 file*.

The output is named by `-o`, or if it is not given, after the first file, and written in the current directory:

- *prog.am1*, the program as am1 source, with each C line as a comment above its code
- *prog.rim*, the tape image to load
- *prog.ovl*, the drum image of the overlays, only when the program has overlays

The options:

- **-o prog** names the output, a `.am1` or `.rim` ending is dropped.
  It also names the program for `argv[0]` and the `#pragma args` prompt.
- **-I dir**, **-D name[=value]**, **-U name** go to the preprocessor, as for gcc.
- **-include file** reads the file ahead of each of the program's source files, as if each began
  with `#include "file"`.
  c1 looks for the file first in the current directory.
  A package's files and the library's do not look in it.
  It is useful for including a file of pragmas for a program whose sources are not to be changed, as in
  `-include pragmas.h`.
  It also suits a header such as `sys/cdefs.h` that sources expect without including it, as many older programs do.
  Up to 16 can be given.
- **-l name** links the package *name*, as `#pragma library(name)` does, see *Packages*.
- **-L dir** adds a directory searched for packages before c1's library, see *Packages*.
- **-env NAME=value** gives `getenv` the value for NAME, overriding any `#pragma env` for NAME, see
  *Values for getenv*.
  It can be given as many times as needed.
- **-S** generates *prog.am1* without running **am1**.
- **-fsyntax-only** checks the program, writing nothing.
- **-O0**, **-O**, **-Os** choose the optimizer's level (see *Optimization*).
  The last one given wins.
  - With none given, c1 makes every change that costs neither time nor words.
  - **-O** adds the changes that buy time with words.
  - **-Os** adds the changes that save words at some cost in time.
  - **-O0** turns the optimizer off, easiest to read against the C but generally much larger.
- **-restartable** keeps a copy of the initialized statics and resets them at each start so the program
  can be run again at 0100 without reloading.
  Without it, a restarted program's initialized statics are not reinitialized,
  they are left as the program last set them.
  The uninitialized ones are zeroed at every start, as C requires.
  Using this costs as many additional words as the initialized data takes.
  A program that changes only a few initialized statics can reset them itself in a function
  `#pragma atstart` names, see *Functions called at every start*.
- **-console auto|punch|tty|dcs** sets the console when compiling, see *The console*.
  `auto`, the default, lets sense switch 6 choose between the typewriter and a telnet port when the program starts.
  A program with `#pragma console(none)` cannot be given this.
- **-banks n** is how many 4K banks the PDP-1 has, 1 to 16, default 16.
  c1 places the program within them and gives an error for one that doesn't fit.
  With `#pragma banks(n)` also given, the smaller count is used, see *Banks*.
- **-homebank n** starts the program in bank n and keeps it out of bank 0, see *A program in a bank of its own*.
  0 is the same as not giving it.
  With `#pragma homebank(n)` also given, the command line's bank is used, 0 included.
- **-map** prints where everything was placed on stdout, see *The map*.
- **-size** prints the program's size on stdout in words as Unix `size` prints it, see *The map*.
  It works with `-S` also, but not with `-fsyntax-only`.
- **-w** suppresses every warning from c1, the preprocessor, `#warning` and am1.
  Errors are still given and the program built is the same as without it.
- **-stackcheck** checks the recursion stack for space at every recursive call, stopping the program with
  fault 2 when it is full.
  Without it, a full stack is not checked and an overflow overwrites whatever follows the stack.
- **-fpcheck** stops the program at a floating overflow, division by zero, or conversion out of range,
  faults 3, 4 and 5.
  Without it, each gives the largest value of the type with the proper sign.
  With it, the same condition in a constant expression is an error, not a warning.
- **-heapcheck** stops the program with fault 7 at a `free` or `realloc` of a pointer that is not a live
  block of the heap.
  A program that does not use the heap is unaffected by this.

The environment variables `C1_INCLUDE` (the headers), `C1_LIB` (the library),
`C1_RUNTIME` (the runtime sources), `C1_USR` (the packages), `C1_AM1` (the assembler)
and `C1_AM1INCLUDE` (am1's own includes) override the compiled-in locations.
An empty one is the same as an unset one.

The exit status is 0 when every file compiles and assembles with no error, 1 otherwise.
Errors and warnings name the file and line, in gcc's form.

The preprocessor is `gcc -E`, with only `-I`'s directories, then c1's include directory, then the
package includes from `Usr/include` on the include path, and none of the host's predefined names.
A program sees c1's `<stdio.h>`, never Linux's.

c1 defines `__PDP1__`, `__c1__` and `__CHAR_BIT__` (9), and the usual `__FILE__`, `__LINE__`, `__DATE__`
and `__TIME__`.

A release build of c1 has the 23 options above.

A developer build (`make DEVELOPER=1`) also has switches to turn off each optimizer pass, produce dumps of the
compiler's tree and intermediate code, and enable an interpreter that runs a program on the host.
They are for compiler development and are not described here.

## Running a program

Load the `.rim` like any other tape, with *pdp1central*, *fastload*, or the reader.
It starts at 0100, or at 0100 of the home bank in a program that specified one,
see *A program in a bank of its own*.

A program with overlays needs its `.ovl` file written to the drum, as for any am1 program with overlays.
Any of *pdp1central*, *ovlload*, *fastload*, or *ad1*'s `load` will do so.
c1 removes an old `.ovl` before it builds, so a stale version is never loaded with a new tape.

A program ends when `main` returns or the program calls `exit`.
Any `atexit` functions run, open files are flushed and closed, a DCS2 line it opened is closed,
a Type 340 it started is stopped, and the PDP-1 halts.
`main`'s return value or `exit`'s argument is kept in the runtime's word `__status`.
At the halt, AC holds that status.
When the status is not 0, IO holds `errno`, the last error the program saw, otherwise IO is 0,
as it also is in a program that never uses `errno`.
Pressing Continue halts again with the same AC and IO.

A program that fails at run time prints `fault N at AAAAAA` on the console and halts,
see *Runtime errors*.

## A classic first program

```
#include <stdio.h>

int
main(void)
{
    printf("hello, world\n");
    return 0;
}
```

```
./c1 hello.c
```

This creates *hello.am1* and *hello.rim*.
Load *hello.rim* with sense switch 6 on and the output appears on the Soroban typewriter.
With the switch off it waits for a telnet connection on port 2030.
Note that some telnet clients, MobaXterm for one, will not wait for the port to be open.
Start the program before trying to connect.

The *Samples* directory has additional examples.

## The data types

The PDP-1 has an 18-bit word, uses 1's complement arithmetic, has one accumulator (AC) and one IO register (IO),
no index registers, and no byte addressing.
The types follow from these characteristics.
`sizeof` counts 9-bit chars, two to a word.

| Type | sizeof | Words | Range or meaning |
|---|---|---|---|
| `char`, `unsigned char` | 1 | half | 0 to 0777; plain `char` is unsigned |
| `signed char` | 1 | half | -0377 to 0377, 1's complement in 9 bits |
| `_Bool` | 1 | half | 0 or 1 |
| `short`, `int` | 2 | 1 | -0377777 to 0377777 (-131071 to 131071) |
| `unsigned short`, `unsigned` | 2 | 1 | 0 to 0777777 (262143) |
| `long` | 4 | 2 | -(2^35 - 1) to 2^35 - 1 |
| `unsigned long` | 4 | 2 | 0 to 2^36 - 1 |
| `float` | 4 | 2 | about 7 digits, to about 10^77 |
| `double`, `long double` | 6 | 3 | about 10 digits, to about 10^616 |
| any pointer | 2 | 1 | a word address, or for a char pointer a byte address |
| `__word` | 2 | 1 | 18 raw bits, no arithmetic meaning |

`CHAR_BIT` is 9.
`size_t` is `unsigned`, `ptrdiff_t` and `intptr_t` are `int`, `off_t`, `time_t` and `clock_t` are `long`.
`<limits.h>`, `<float.h>` and `<stdint.h>` give every limit, in octal.

What this means for a program:

- **Nothing is 8, 16, 32 or 64 bits.**
  Code that assumes `sizeof(int)` is 4, that a `char` holds only 0 to 255, or that a `long` is 32 bits
  will compile but will probably not work correctly.
  `<stdint.h>` has the least and fast types.
  `int_least8_t` is a `signed char`, `int_least16_t` an `int`,
  `int_least32_t` a `long`, but no exact-width ones such as `int32_t` or `int64_t`
  since C99 requires those to be 2's complement, and in any case those sizes aren't correct for the PDP-1.
  There is no 64-bit type; `intmax_t` is `long`.
- **1's complement.**
  A negative number is the bitwise complement of its magnitude, so -1 is 0777776, not 0777777.
  Code that relies on 2's complement bit patterns, e.g. `x & -x` for the lowest set bit,
  `-1` as all ones, `~x + 1` as `-x`, gives different answers.
  `int`'s range is symmetric.
  There is no extra negative value as with 2's complement.
- **Minus zero.**
  All ones, 0777777, is -0 in an `int`.
  c1 keeps its bits for `&`, `|`, `^`, `~` and the shifts, so `~0` is all ones and `(-1 >> 1) & 7` is 7,
  but treats it as 0 wherever its value is used.
  It tests false, compares equal to 0, converts to an unsigned 0, and prints as 0.
  The arithmetic operators never produce a -0, and `-0` written in a program is converted to +0.
  Code that uses no bitwise operator on a signed value never sees -0.
- **`~` of a signed value made unsigned.**
  C converts a signed value to an unsigned type by its value.
  On a 1's complement machine `~F` made unsigned is therefore `F`'s complement plus 1.
  With `x` unsigned and `F` a signed flag such as `0200` or `01000L`, `x &= ~F` keeps
  `F`'s lowest bit and clears the bits below it.
  c1 warns at such use when `F` is a constant.
  Write the flag unsigned, `0200u` or `01000UL`, or put `#pragma complement(bits)` in any of the
  program's files.
  Under the pragma a signed `~` converted to unsigned keeps its bits, so the mask clears only `F`, as it
  does on a 2's complement machine.
  The pragma covers the program's files, not any library or package files.
  `unsigned m = ~0` is 0 by C's conversion rules, since 1's complement `~0` is -0, and c1 also warns at that line.
  With the pragma `m` is all ones.
  No other conversion changes under the pragma, and `(unsigned)-1` is 0777777 with or without it.
  c1's headers write their flags unsigned and need no pragma.
- **Signed overflow** wraps as the PDP-1 wrapped it, end around.
  The optimizer never assumes it cannot happen and always checks.
- **Shifts.**
  `>>` of a negative `int` keeps the sign and truncates toward zero, as 1's complement
  shifts do: -7 >> 1 is -3, and -1 >> 1 is -0.
  An `unsigned` or a `__word` shift is logical.
  A shift by a count of the type's width or more gives 0, or for a negative `int`, its sign.
- **Division** truncates toward zero and the remainder takes the dividend's sign as C99 requires:
  -7 / 2 is -3, -7 % 2 is -1.
  A division by zero is fault 1, or `SIGFPE` when the program has a handler.
- **Unsigned** values use all 18 bits.
  The PDP-1's `add`, `mul`, `div`, and shifts treat the top bit as a sign, so an `unsigned`
  operation on large values takes a few instructions more.
  On values known to be below 2^17 it is as fast as an `int` operation.
  An octal or hex constant from 0400000 to 0777777 is an `unsigned`, a decimal one is a `long`.
  An `int` compared with such a constant can give an unexpected result,
  see *Comparing a signed value with an octal constant*.
  However, this behavior is as the C standard requires.
- **`long`** is two words, high word first, 1's complement over 36 bits.
  Its loads, stores, and bitwise operators are inline but its arithmetic, comparisons and shifts are
  runtime calls.
  A `long` division takes most of a millisecond and about 2 ms for a divisor of more than 17 bits.
  Under `-O0` and `-Os` such a divisor takes about 20 ms, since the faster division is 59 words longer.
  Above `-O0`, a program that divides a `long` only by `int`s and constants up to 131071 does not get
  the code for longer divisors, saving 86 to 200 words.
  Use `int` where 18 bits are sufficient.
- **`char`.**
  A `char` array packs two to a word, the first char in the high half, so strings are packed
  the same way **am1**'s `ascii` directive packs them.
  A `char` variable takes a whole word, its value in the low half.
  In a struct, adjacent `char` members pair up in one word.
  A lone `char` member before an `int` is a whole word.
  Reaching a packed char takes a runtime call, inlined under `-O`, so a char is smaller but slower
  than an `int`.
  **An array of flags is faster as `int`, smaller as `char` or `_Bool`.**
- **Pointers** are one word.
  A pointer to anything but `char`, `_Bool` or `void`, and a function pointer, is a word address,
  0 to 0177777.
  A `char *`, `_Bool *` or `void *` is a byte address, twice the word address plus 1 for the low half.
  Converting between the two kinds shifts the value, so `(int)p` gives different numbers for an `int *`
  and a `char *`, and a `char *` to an odd char converted to `int *` loses the other half.
  An `int` cast to a pointer keeps its value and `(int)` gives the saved value back,
  so `(char *)-1` can be used as a marker.
  A `long` cast to a pointer gives its low word.
  `<` and `>` take a pointer made from a negative number as less than any address.
  `malloc` always returns an even byte address which is valid for any type.
- **Floating point** is done in software.
  Every operation is a call into a runtime package included only when the program uses a floating type.
  It is slow and costs at least 615 words of bank 0 and about 1,250 with every arithmetic operation.
  `printf`'s `%f` and the math functions add more.
  - Every result is rounded to nearest, ties away from zero.
    `float` arithmetic is done at `double`'s precision and rounded to `float`'s when a value is stored,
    converted, passed or returned.
    `FLT_EVAL_METHOD` is defined as 1.
  - There is no infinity, no NaN, and no -0.0; no value is subnormal.
    An overflow gives the type's largest value with its sign, a division by zero the largest value
    with the dividend's sign (0 / 0 is 0), and a result too small to represent is 0, silently.
  - A conversion to an integer type out of its range gives that type's largest value with the correct sign.
  - An overflow sets `<fenv.h>`'s `FE_OVERFLOW`, a division by zero `FE_DIVBYZERO`, and an out-of-range
    conversion or 0 / 0 `FE_INVALID`.
    Each also raises `SIGFPE` when the program has a handler, or stops the program if compiled with
    `-fpcheck`.
    A result too small to represent sets no flag.
  - `float` is two words, the sign, a 9-bit exponent, and a 27-bit mantissa, its leading 1 not stored.
    `double` is three words, an exponent word, then the sign and a 35-bit mantissa.
    `long double` is `double`.
  - Constants are converted by c1 with the same rounding as the runtime's `strtod`, so a constant and
    `atof` of the same text give the same value.
- **`__word`** is c1's type for device words, 18 bits with no arithmetic meaning, never normalized.
  It takes the bitwise operators, `<<` and `>>` as logical shifts, `==`, `!=`, a truth test and assignment,
  and converts to and from the integer types.
  An arithmetic operator on it is an error.

### Comparing a signed value with an octal constant

This program prints `not equal`, although both numbers print as 707070.

```
#include <stdio.h>

#define FLAG 0707070

int
main(void)
{
int i;

    i = FLAG;
    printf("i %o, flag %o\n", i, FLAG);
    if( i == FLAG )
    {
        printf("equal\n");
    }
    else
    {
        printf("not equal\n");
    }
    return 0;
}
```

c1 follows the C standard, and the result comes from these steps.

1. 0707070 is larger than an `int` can hold, so C makes the constant an `unsigned`.
2. `i = FLAG` keeps the bits.
   As an `int` those bits are the negative number -070707.
3. `i == FLAG` compares an `int` with an `unsigned`, so C converts `i` to `unsigned`.
4. C converts the *number*, not the bits.
   The standard requires adding 2^18, 01000000 in octal, to a negative number.
   -070707 becomes 0707071, which is not equal to 0707070.

As a 1's complement machine, the PDP-1 stores a negative number as 0777777 minus its magnitude,
one less than C's 01000000 minus its magnitude.
A negative `int` converted to `unsigned` is therefore always its bits plus 1.
On a 2's complement machine the bits do not change, so the same program prints `equal`.

A cast to `unsigned` does not help, because the cast is the same conversion.
Casting doesn't simply mean just take the bits as they are, it is always a conversion as just noted.

| Comparison, after `i = FLAG` | Result | Reason |
|---|---|---|
| `i == FLAG` | false | C converts `i` to 0707071 |
| `(unsigned)i == FLAG` | false | the cast converts `i` to 0707071 |
| `i == (int)FLAG` | true | a conversion to `int` keeps the bits |
| `(__word)i == FLAG` | true | a `__word` is compared by its bits |
| `u == FLAG`, with `unsigned u = FLAG` | true | nothing is converted |

Declare a variable that holds flags or a bit pattern `unsigned`.
When the variable must be an `int`, cast the constant to `int`, or cast the variable to `__word`.

c1 warns at an `==` or `!=` that compares a signed value with an unsigned constant of 0400000 or more, with
or without a cast of the value to `unsigned`.
A `long` compared with an `unsigned long` constant of 2^35 or more behaves the same way and also gives the
warning.
Cast that constant to `long`.

Assignment to an `unsigned` and the operators `<`, `>`, `<=`, `>=`, `&`, `|` and `^`
convert a signed value the same way, with no warning.

After `u = i` the value of `u` is 0707071, and `i ^ FLAG` is 1, not 0.
`(unsigned)-1` is 0777777, the largest `unsigned`, as C programs expect.

## Binary data and how it maps to host files

A program's data in memory is words of 18 bits and a char is 9 bits.
How that reaches a host file depends on the device and on `b` in the `fopen` mode, `O_BINARY` for `open`.
The rule to remember is simple: **anything that is not text must use a file opened with `b`.**

**Host files** are accessed via the `ufs` device, see *The host's files*.\
If a Linux program will read or write them:
- **Text mode** (no `b`): each char is one host byte, 8 bits.\
  The 9th bit is lost on a write and 0 on a read.\
  This is the mode for text, and for reading or writing a host format byte-for-byte.\
  `'\n'` is the host's newline in both directions, nothing is translated.\
  An `int` written with `fwrite` in this mode loses two of its bits and a `long` or `double` is garbled.
- **Binary mode** (`"rb"`, `"wb"`, etc.): the file holds PDP-1 words, each one 4 host bytes,
  a 32-bit unsigned integer in the host's own byte order, little-endian on the Pi and on x86-64,
  the PDP-1 word in its low 18 bits with bits 18 to 31 zero.\
  Every char keeps its full 9 bits.
  Of the two chars in a word, the even one, the first, is in the word's high
  9 bits, the odd one in its low 9.\
  `fwrite(&x, sizeof x, 1, f)` of an `int` writes one host 32-bit integer, a `long` two, high word
  first, a `double` three, and a `char` array of n chars (n + 1) / 2.
  - Offsets for `fseek`, `ftell`, and `lseek` count chars in both modes.
    In binary mode a host file of 4K bytes is 2K chars long.
  - A binary file written with an odd number of chars reads back one 0 char longer, as C allows,
    and an append starts at the next whole word.\
    Note that this means there can be embedded nulls!
  - A word with any of bits 18 to 31 set, or a partial word at the end of the file, makes the read fail
    with `EIO`.\
    That catches most ordinary host files opened with `"rb"` by mistake.
  - Binary mode needs IOT 40, Unix filesystem support.

On the host side, a binary file is an array of 32-bit words.
An example of reading one in host C:
```
/* Host C, not c1: a word, and its value as the PDP-1 sees it. */
#include <stdint.h>

unsigned evenChar(uint32_t w) { return (w >> 9) & 0777; }
unsigned oddChar(uint32_t w)  { return w & 0777; }

int32_t intValue(uint32_t w)                    /* an int; -0 gives 0 */
{
    return (w & 0400000) ? -(int32_t)(~w & 0777777) : (int32_t)w;
}

int64_t longValue(uint32_t hi, uint32_t lo)     /* a long, high word first */
{
    uint64_t v = ((uint64_t)hi << 18) | lo;

    return (v & (1ULL << 35)) ? -(int64_t)(~v & 0777777777777ULL) : (int64_t)v;
}
```

An `unsigned` is the word as it is, and an `unsigned long` is `((uint64_t)hi << 18) | lo`.
A host program writing a file for a PDP-1 program to read in binary mode does the reverse, keeping
bits 18 to 31 zero.
A struct is its member words in order and its `char` members packed in pairs as above.
A `float` or `double` is best passed as text, through `printf` and `scanf`, unless the host program
decodes the formats above.

**Files on a drum or microtape volume**, see *The file system*, count their length in words, two chars
each, whatever the mode:

- In **text mode** `'\n'` is stored as CR and CR is read as `'\n'`, which is how the file-system tools
  such as `fstool` and am1 programs keep text.
  A text file of odd length ends in a zero half word.
- In **binary mode** the chars and words are stored as they are, every bit kept.

**Raw drum and microtape** move whole words, two chars each, with nothing changed.

**Paper tape** in binary mode is one char a frame.
A frame has 8 'physical' punched holes.
Keep chars below 0400.
In text mode the reader skips blank frames, so leader and trailer are ignored.

**DCS2 lines, the typewriter, and the printer** are text devices, ASCII on DCS2 or FIODEC on request,
FIODEC on the typewriter, ASCII or FIODEC on the printer.
Conversion is handled by the library and/or the device.

## The differences from C99

### What it accepts

C89, with these from C99:
- a declaration in a `for`'s first clause
- `_Bool` with `<stdbool.h>`
- `inline`
- `restrict`
- designated initializers
- compound literals
- declarations mixed with statements
- a trailing comma in an `enum`
- `//` comments
- `<stdint.h>`, `<inttypes.h>`, `<fenv.h>`, C99's `<math.h>`
- `snprintf`, `va_copy`, `isblank` and `printf`'s and `scanf`'s `hh`, `z`, `j` and `t`

### What it leaves out

- `long long`, and so `llround` and `llrint`
- variable-length arrays
- flexible array members
- `static` and type qualifiers inside an array parameter's brackets
- `__func__`
- hexadecimal floating constants
- `printf`'s and `scanf`'s `%a`
- `_Complex` and `<complex.h>`
- `<tgmath.h>`
- wide characters, `wchar_t` and the multibyte functions, `MB_CUR_MAX` is defined as 1
- the exact-width integer types, e.g., `int32_t`
- infinities and NaNs.
  `INFINITY` gives the largest `float`, with a warning.
  There is no `NAN`.
- gcc's range designator, `[1 ... 5] = 0`

### What behaves differently

- `main` falling off its end returns whatever AC holds, not 0.
  End it with `return(n);` or `exit(n)`.
- A call of an undeclared function is an error, not an implicit declaration.
- Implicit `int` and old-style K&R definitions are accepted, each implicit `int` with a warning.
- A non-`void` function whose end can be reached without a return warns, `main` excepted.
- `inline` is only a hint, c1 decides for itself which calls to inline.
- `restrict` is accepted and checked but it affects nothing.
- `setjmp` can appear only where C99 allows it, the test of an `if`, `switch` or loop alone,
  with `!`, or compared with a constant, or as a statement of its own.
  c1 refuses it anywhere else.\
  The locals of the function that called `setjmp` keep what they held at the `longjmp`, `volatile` or not.
- A two-character constant, `'ab'`, packs the first char in the high half-word with a warning.
- A designated initializer naming a subobject twice keeps the last value with a warning.
- Signals are raised only by the program itself, e.g. a division by zero, a floating error, `abort`, `raise`,
  and by ^C at a console read or write, never by a device.
- `getenv` returns only the values given by `#pragma env`, `-env`, or the program's command line, see
  *Values for getenv*.
- `system` runs nothing, returning 0 for NULL, -1 for a command.
- The locale is "C" only.
- `gmtime` and `localtime` are the same.
  The clock is the host's local time with no timezone as given by the Chronolog clock.
- *A `printf` precision on `%s` and integers.*\
  A precision such as `%.3s` or `%08.3d` is compiled in only when one of the
  program's string literals has one so a program without one doesn't have memory wasted by its support.
  However, a program without a literal format using one will not use a precision on `%s`, `%c`
  or an integer in a format built at run time.
  It ignores the precision when the program uses a floating type, and otherwise writes the
  conversion as text.
- *`printf`'s `+`, space and `#` flags on the integers.*\
  The flags on `%d`, `%i`, `%o`, `%x` and `%X` are compiled in only when one of the
  program's string literals has one, as above.
  A program without one does not honor one of these flags on an integer in a format built at
  run time.
  It ignores the flag when the program uses a floating type, and otherwise writes the
  conversion as text.
- *Which strings bring in `printf`'s optional code.*\
  A precision on `%s`, `%c` and the integers, the `+`, space and `#` flags on the
  integers, and C99's `hh`, `z`, `j`, `t`, `%p` and `%n` are compiled in only when one of
  the program's literal formats has one of them.
  When every call of `printf`, `fprintf`, `sprintf`, `snprintf`, `vprintf`, `vfprintf`,
  `vsprintf` or `vsnprintf` has a string literal as its format, c1 reads only those literals.
  For a function that passes its format argument directly to one of these calls, such as
  `err` or `printw`, c1 also reads the literals given to it.
  A null pointer as the format, as in `err(1, NULL)`, is allowed.
  Text such as "100% done" that the program writes by `%s` is just the text.
  When a format is kept anywhere else, such as in a variable or a table, or one of these
  functions is called through a pointer, c1 reads every string literal of the program.
  Text that reads as a conversion then brings in the optional code.
  `#pragma formats(all)` makes c1 always read every string literal of the program.

## c1's extensions

Note that the prefix is two underscores.
- `__word`, the raw 18-bit type, see *The data types*.
- `__asm("...")`, am1 lines inside a function, see *am1 inside a function*.
- `#pragma address(bank, address)`, an `__asm` outside a function, see *am1 at a given address*.
- am1 files on the command line whose routines an `__asm` block calls, see *Routines in an am1 file*.
- `__fiodec("...")`, a FIODEC string for the typewriter and `<pdp1/fiodec.h>`, see *FIODEC*.
- `__dpy(x, y)` and `__dpyi(x, y)`, the Type 30 display, see *The displays*.
- `<pdp1/rotate.h>`
  - `__ral(x, n)` and `__rar(x, n)` rotate 18 bits,
  - `__rcl(x, n)` and `__rcr(x, n)` a `long`'s 36 bits,
  - `__ral9(c, n)` and `__rar9(c, n)` a char's 9.
  - gcc's `__builtin_stdc_rotate_left(x, n)` and `__builtin_stdc_rotate_right(x, n)` also work
    using the width of x's unsigned type.
  - A rotate by a constant is inline, one or two instructions for 18 or 36 bits.
- `<pdp1/switches.h>`, the front panel's switches and the program flags
  - `getTestSwitches()` returns the 18 test switches as an `unsigned int`.
  - `getSenseSwitch(n)` returns 1 when sense switch n, 1 to 6, is on, and 0 when it is off.
  - `getProgramFlag(n)` returns 1 when program flag n, 1 to 6, is set, and 0 when it is clear.
  - `setProgramFlag(n)` and `clearProgramFlag(n)` set and clear flag n, or all six flags when n is 7.
- The `<pdp1/...>` headers for the console, the clocks, the devices, the displays, sequence breaks and
  the heap, each described below.

### Pragmas

c1 uses pragmas to add information specific to the PDP-1 and its environment:

| Pragma | What it does |
|---|---|
| `#pragma device(name, ...)` | names the device drivers the program needs, see *The devices as files* |
| `#pragma library(name)` | links the package *name*, see *Packages* |
| `#pragma console(none)` | declares that the program uses no console, so none is linked, see *A program with no console* |
| `#pragma tmpdir "PATH"` | where `tmpfile` and `tmpnam` put their files on the host |
| `#pragma env("NAME", "value")` | gives `getenv` the value for NAME, see *Values for getenv* |
| `#pragma args` or `args("prompt")` | reads a command line for `main` at every start |
| `#pragma atstart(f, ...)` | calls the named functions at every start, before `main`, see *Functions called at every start* |
| `#pragma bank(n)`, `bank(auto)` | puts the functions and data defined after it in bank n, or back to c1's choice |
| `#pragma banks(n)` | limits the program to banks 0 to n-1, see *Banks* |
| `#pragma homebank(n)` | starts the program in bank n and keeps it out of bank 0, see *A program in a bank of its own* |
| `#pragma address(bank, address)` | puts the `__asm` on the next line at that address, see *am1 at a given address* |
| `#pragma stack(N)`, `stack(N, B)`, either with `, signals` | the recursion stack's words, the bank it starts in, and whether the signal handlers' saved words are in them |
| `#pragma heap(N)`, `heap(N, B)`, `heap(all)` | the heap's words, the bank it starts in, or every free word |
| `#pragma interrupt(f)` | makes `void f(void)` the sequence-break handler |
| `#pragma sbs16` | enables the 16-channel break system, see *The 16-channel break system* |
| `#pragma interrupt(f, n)` | makes `void f(void)` the handler for channel n of the 16-channel break system |
| `#pragma window(name, bank, first, last)` | declares an overlay window |
| `#pragma overlay(name, window)` ... `#pragma endoverlay` | puts the functions between into an overlay |
| `#pragma drumreserve(...)` | keeps drum tracks from being used by overlays, as am1's `%%drumreserve` does |
| `#pragma resident(f)` | keeps f memory resident and out of the overlays c1 makes |
| `#pragma nested(f)` | lets overlay code call f, which is in an overlay itself, see *Nested calls* |
| `#pragma drumtext(s.m, name, ..., min(N))` | keeps the strings of the named pointers on the drum, see *Strings kept on the drum* |
| `#pragma complement(bits)` | converts a signed `~` to unsigned by its bits, see *The data types* |
| `#pragma formats(all)` | makes c1 read every string literal for `printf`'s optional code, see *The differences from C99* |

Each pragma can be in any of the program's files and can be repeated.

### Functions called at every start

`#pragma atstart(f, g)` makes the runtime call `f` and then `g` at every start.\
The calls come after the library is set up and before the `#pragma args` prompt and `main`, so the
functions can call any library function.
The functions of multiple atstart pragmas are called in the order the pragmas are given, file by file
in command line order.

Each function takes no parameters and any value it returns is ignored.

A name identifies the `static` function of that name in the pragma's file when there is one, and the
external function otherwise.
A program restarted at 0100 without reloading can use such a function to reset only the statics it
changes, `-restartable` keeps a copy of every initialized static and can use significant amounts of memory.
c1 gives an error for a function the program doesn't declare, a function with parameters, the name `main`,
a function named twice, and a function in an overlay or named by `#pragma nested`.

### Values for getenv

The PDP-1 has no environment, the program is given its values for `getenv` in one of three ways:

- `#pragma env("NAME", "value")` in any of the program's files
- `-env NAME=value` on c1's command line
- `$NAME=value` typed at the prompt of a program that uses `#pragma args`

When a name is given in more than one way, the value used is the first seen in the order:
typed at the prompt,
from `-env`, then from the pragma.
`getenv` compares the name exactly and returns NULL for a name that has no value.
Every call for a name returns the same pointer, the program **must not** change the string.\
There is no `setenv`, `putenv`, `unsetenv` or `environ`.

#### In the source

Each `#pragma env` gives one name and its value.

```c
#pragma env("TERM", "vt100")
#pragma env("USER", "player")
#pragma env("EMPTY", "")
```

With these pragmas `getenv("TERM")` returns `"vt100"`, and `getenv("EMPTY")` returns `""`, not NULL.
`getenv("term")` returns NULL since case is significant.\
The name and the value are each one C string literal with C escapes allowed.
The value can be empty, the name cannot be empty or contain `=`.
The pragmas from every file of the program are collected and c1 gives an error for a name given
more than once, even if it has the same value.

#### When compiling

`-env` changes a value without editing the source:

```
c1 -env TERM=vt52 -env "NOTE=two words" prog.c
```

The name ends at the first `=` and c1 gives an error when there is no `=` or no name.
The value is used exactly as the shell passes it, a backslash in it is not an escape, and it can be empty.
A name given more than once has the last value.

c1 warns when the program has the pragma or is given `-env` but never calls `getenv`.

#### When the program starts

In a program with `#pragma args`, a word `$NAME=value` on the command line sets a value for that run:

```
> prog $USER=bill $NOTE="two words" file.txt
```

`getenv("USER")` returns `"bill"`, `getenv("NOTE")` returns `"two words"`, and `main` gets `argc` 2, the
program's name and `file.txt`.

- The settings can be anywhere on the line and `main` never sees them.
  A line with only settings starts the program with `argc` 1.
- The value can be quoted and can be empty.
  A name given more than once has the last value.
- Any other word goes to `main` unchanged as an argv value.
  This includes `$5`, `$HOME`, `$=x`, and a word whose `$` is quoted or follows a backslash, such as
  `'$A=b'` or `\$A=b`.
- The typewriter has no `$`, use `@NAME=value` on it.
  The typewriter prints `@` as a centered dot.
  On a telnet console a word that starts with `@` goes to `main` as an argv value.
- The settings are not saved over multiple runs and must be given each time.
- A function that `#pragma atstart` names is called before the line is read, `getenv` there returns only the
  values set when compiling.
- For the punch no line is read, only the values set when compiling are present.

This adds about 100 words or about 140 with `-O` because it inlines some of the code.
A program that never calls `getenv` or that defines its own getenv fucntion
does not enable the command line env processing, `$NAME=value` goes to `main` as an argv value.

## Memory

### Banks

The program's rim executable loads only the banks it uses.
- A program that fits in bank 0 stays there.
- One whose code fits there once its large arrays, 4K words or more, are moved out keeps its code in
  bank 0 and puts only those arrays in higher banks.
- A larger program is spread over the banks.\
  Each function is kept in a bank, not split, from bank 1 up, its large arrays after its code.\
  The functions that call the runtime most often are then moved into the
  free words left in bank 0 with their data and the functions that also gain with them so those calls
  are direct, avoiding an indirect cycle.

`#pragma bank(n)` puts the functions and data defined after it into bank n, `#pragma bank(auto)`
returns to c1's automatic placement.
`-banks n` tells c1 how much memory the PDP-1 has, a full 16 banks, 64K words, by default.\
`#pragma banks(n)` does the same thing in the program's source, 1 to 16 banks.
A program written for a PDP-1 with less memory states the limit in its source and enforces it during compilation.
`#pragma banks(2)` limits the program to banks 0 and 1, including its heap.
The pragma can be in any of the program's files and repeated with the same count.
A different count, or the pragma in a package's file, is an error.
With both `-banks` and the pragma given, the smaller count is used, the command line can lower the program's limit
but never raise it.\
A program that does not fit is refused, giving the number of words it needs.\
The only general use for this would be to create a program to run on a real PDP-1, of which
the only working one is at the Computer History Museum in California.

Nothing about bank usage changes how a program is written.
Every pointer is a full address, valid from any bank.
A call or a variable in another bank costs a word and an indirect cycle, 5 microseconds more.

Keep in mind for any direct assembler code you add that c1 enables extended memory access via *eem*.

### A program in a bank of its own

A program that loads other programs into bank 0 or otherwise wants to reserve bank 0 has to run in another bank.
`#pragma homebank(n)` or `-homebank n` puts the start-up code and the runtime in bank n, the home bank.
The program's functions and data also go there when they fit.
Its rim tape loads nothing into bank 0, bank 0 is not used unless the program turns on
sequence breaks or puts data there explicitly itself.

```c
#pragma homebank(n)
```

- The program starts at 0100 of its home bank.
  To start it again from the panel, set the extension switches to the home bank and the address switches to
  0100, then press Start.
  The EXTEND switch can be on or off.
- A program that doesn't fit in its home bank is spread over the other banks, from bank 1 up, never bank 0.
  `#pragma bank(m)` puts functions and data in bank m, as in any other program.
  Overlays, the `fs` driver and `-spread` need a bank in addition to the home bank and bank 0.
- The heap, the recursion stack and the text `#pragma drumtext` keeps on the drum can also be in other banks.
  A `heap(all)` heap takes every free word of every bank but bank 0.
  A program that loads others over more than bank 0 has to keep those banks clear itself.
  To do this, limit the program with `#pragma banks(n)`, or name the heap's bank with `#pragma heap(N, B)`.
- c1 refuses a `stack`, `heap` or `window` pragma that names bank 0, a `window` pragma that names the home
  bank, and any bank that `-banks` or `#pragma banks` does not allow.
- The pragma can be repeated with the same bank.
  A different bank, or the pragma in a package's file, is an error.
- A restart works as it does in bank 0.
  The initialized statics keep the values the program last gave them unless the program is built with
  `-restartable`.
- 0 is accepted and changes nothing.

A pointer can access every bank, the program can read and write the bank it loads into through one:

```c
read(drum, (void *)(unsigned *)0, 8192);        // an entire drum track in bank 0
read(drum, (void *)(unsigned *)010000, 8192);   // the same in bank 1
```

The `(unsigned *)` cast is required for any address but 0.
A `void *` is a byte address, two to a word, and c1 uses an integer cast directly to one as that byte address.
`(void *)010000` is word 04000 of bank 0, not the start of bank 1, and c1 gives no warning.
Casting the integer to `unsigned *` first makes it a word address.
The cast to `void *` then converts the word address to the correct byte address.

#### Putting something in bank 0

`#pragma bank(0)` puts the functions and data that follow it in bank 0 until `#pragma bank(auto)`, and
`#pragma address(0, n)` puts an `__asm` there.
c1 adds only what those functions need in the same bank, their local variables, constants and byte
routines.

```c
#pragma homebank(5)

#pragma bank(0)
static int buffer[4000];
#pragma bank(auto)
```

- This will overwrite anything in those locations in bank 0.
- They are on the tape or cleared when the program starts, as in any bank.
  With `-restartable` the copy of their initial values is in bank 0 also, so loading over it loses the copy.
- With a sequence break handler, c1 keeps data out of the bank 0 locations that breaks use, see *Sequence
  breaks in a home bank*.

#### Entering the loaded program

c1's code runs with extend mode on, but a bank 0 program usually expects it off,
as Start leaves it with EXTEND off.
Only an instruction in bank 0 can turn extend mode off and stay in bank 0, turn it off explicitly:

```c
*(unsigned *)07775 = 0720074;           // lem
*(unsigned *)07776 = 0617777;           // jmp i 7777
*(unsigned *)07777 = start;             // where the program starts
__asm("jmp i [7775]");
```

A program that expects extend mode on is entered directly by `__asm("jmp i %start")` with `start` its full
address.

#### Sequence breaks in a home bank

The PDP-1 always processes breaks in bank 0 so a handler is called from it.
The handler can call functions in other banks.
If one of them is in bank 0, load nothing into bank 0 while breaks are on.
`sbs_on()` writes five words into bank 0 for it, location 3 and 07751 to 07754.
A break also stores into locations 0 to 2.

- Call `sbs_on()` again after loading into bank 0, before the next break.
  Until then a break runs whatever was loaded.
- A loaded program that uses those locations,or uses sequence breaks of its own
  can't run while the home bank's breaks are on.
- The handler can change the interrupt return address by storing a different address in location 1, the
  interrupted program counter.
  The break then returns to that address.
  Add 0200000 to the address to return with extend mode on, which c1's code needs.

With `#pragma sbs16` each channel that has a handler uses its own interrupt locations.
- A break on channel n stores into locations 4n to 4n + 2 and the interrupted program counter is in 4n + 1.
- `sbs_on()` writes location 4n + 3 for each of these channels.
  It also writes 07751 to 07753 and one more location after 07753 for each of these channels.
  A program with two handlers uses 07751 to 07755.
- `sbs_on()` in the main program also turns SBS16 on again in case a loaded program turned it off.
  It enables the program's channels except any that `sbs_disable()` disabled and disables all of the others.

### Recursion and the stack

A function can call itself directly, through others, or through a function pointer.
Locals are in fixed words, not on a stack.
A call inside a cycle of recursive calls saves the callee's words on a stack and restores them on return.
A program with no recursion does not use the stack and a call that is not part of a cycle costs no more
in a program that has one.

- The stack is the free words at the top of the last bank the program fills, at least 256 words.
  `#pragma stack(N)` asks for N words, and `#pragma stack(N, B)` puts them in bank B.
- When bank B has fewer than N free words, the stack continues into the empty banks above it.
  With no bank given, the stack does this when no single bank has N free words.
  N can be as large as 61440, the size of banks 1 to 15, less any words the program needs in those banks.
  Without the pragma the stack never uses more than one bank.
- The banks a stack continues into must be completely empty.
  The stack cannot continue past a bank that holds code, data, or an overlay window, or past the home bank.
  The heap and the overlay windows cannot use the words the stack uses.
- A stack that does not fit is refused when compiling and the message shows how many words were free.
- `-map` shows the first and last address of the stack under its first bank, and
  `continued: the recursion stack` under each bank after it.
- A program that calls `signal` also saves a handler's words on the stack while the handler runs, so
  c1 adds them to N.
  Where no handler can run while a recursive call is active, c1 determines this and takes the larger
  of the two instead.
  `#pragma stack(N, signals)` or `stack(N, B, signals)` states that the N words also hold the saved words.
  It is useful for a program whose recursion is deep when no signal will occur.
  c1 refuses the pragma when the saved words alone are more than N, and `-stackcheck` stops a program
  whose N is too small with fault 2.
- A full stack is not checked unless you compile with `-stackcheck`, then it stops the program with
  fault 2 for a stack overflow.
- Each active call of a recursive function has its own copy of a local whose address is taken, so a
  pointer to it stays valid while that call runs.
- A tail recursion, e.g. `return f(n - 1);` as the last statement in f needs no stack at all once optimized.
  It is converted into a loop.

### The heap

A program that calls `malloc`, `calloc` or `realloc` gets a heap of 1024 words in the lowest bank with
space after the program, continuing into the banks above when it needs more.
`#pragma heap(N)` asks for N words, `#pragma heap(N, B)` starts them in bank B, and `#pragma heap(all)`
allows use of every free word remaining in memory.\
With `#pragma heap(all)` c1 warns when the free words avalable is fewer than 1024, the size of the heap a
program gets with no pragma.
The program still builds, but `malloc` can return NULL earlier than expected.

- A block of n chars takes (n + 1) / 2 words and a header word.
- `malloc` fails by returning NULL with `errno` set to `ENOMEM`.
- `<pdp1/heap.h>`'s `heap_free()` gives the number of words of free blocks.
- A restarted program's heap is empty.
- A sequence-break handler **cannot** use the heap.

### Overlays

A program too large for every allowed bank automatically gets drum overlays made by c1.
Functions that are never active at the same time take turns in a window of memory
loaded from the drum when called.\
`main`, the functions a break or signal handler reaches, and every function whose address is taken
stay resident as do ones designated by `#pragma resident(f)`.\
A function also stays resident when its `__asm` block names an am1 file's label or a variable whose bank
c1 chooses and that label or variable is not in the bank of the function's window.
The function then takes memory in that bank instead of on the drum.\
c1 puts its own windows in banks 4 to 15 when one of them has space; on a PDP-1D with memory crosspoint
enabled a drum read never delays the code running in banks 0 to 3.\
To put the windows in other banks, declare the overlays as shown below.

The program can control overlays by declaring them itself:
```
#pragma window(w1, 2, 01000, 07777)     // bank 2, words 01000 to 07777

#pragma overlay(report, w1)
void printReport(void) { ... }
#pragma endoverlay

#pragma overlay(setup, w1)
void readSetup(void) { ... }
#pragma endoverlay
```
A window is never in bank 0.

`#pragma window` takes `twopass` as a fifth operand, and `#pragma overlay` takes `persistent`,
`reloadable` or both after the window, all with am1's meaning.\
`#pragma drumreserve(...)` keeps tracks for the program's own use, they will not be used for overlays.

c1 enforces the overlay manager's rules when compiling.\
An overlay's functions can call resident functions and their own overlay's functions, but no other overlay's
unless `#pragma nested` allows it, see *Nested calls*,
and an overlay function's address cannot be taken.
A loop that can load two overlays sharing a window gives a warning since every iteration could cause
an overlay read from the drum.

*UsingOverlays.md* describes the manager and how to load the `.ovl`.

#### Nested calls

Normally an overlay's code cannot call into another overlay so whatever an overlay calls normally stays resident.\
`#pragma nested(f)` lifts that rule for f.\
Overlay code can then call f directly, through resident functions, or through a function pointer, while
f itself is in an overlay.
When c1 makes the overlays it gives f an overlay of its own.
In declared overlays f stays in the one declared.
The pragma applies to every function named f, a static one in each file included.\
The pragmas can be in a file of their own:
```
#pragma nested(put_scores)
#pragma nested(killed_by)
```
Each call of f reads f's overlay from the drum when that overlay is not already loaded.
When f's overlay must go in the window of an overlay that is still running, the running overlay is read
again from the drum when f returns.
c1 warns of this once, at the pragma, and names the overlays that f's overlay can load over.
`-map` lists each call that can load over a running overlay with its chain of calls.
The pragma pays a penalty for functions called rarely, such as a game's end or a new level's setup, and costs time
for functions called on every move.

The rules:
- f cannot be recursive or in a cycle of calls.
- c1 warns that the pragma does nothing for an f that stays resident anyway because f is `main`, a
  break or signal handler reaches f, its address is taken, or `#pragma resident` names it.
  c1 gives the same warning for an f that stays resident because of what its `__asm` block names, see
  *Overlays*.
- An overlay with `__asm` in it can be read again from the drum only when its `#pragma overlay` gives
  `reloadable`.
  Otherwise c1 refuses a call that could load another overlay over it.
- `longjmp` out of nested calls works and reloads the overlay it returns into.

With nested calls the overlay manager is about 95 words larger, plus 2 words for each overlay call that
can be in progress simultaneously.
`-map` gives that depth and lists each nested entry.

### Strings kept on the drum

A program whose string literals do not fit in memory can keep them on the drum.
`#pragma drumtext` identifies the pointers that hold the strings and each read of one of those pointers
fetches its string from the drum into a buffer in memory.
Only the strings stored in the pointers named are moved to the drum.
A game's room descriptions are a typical use:
```
struct room
{
    char *name;
    char *desc;
    int exits[4];
};

#pragma drumtext(room.name, room.desc)
```
`room.name` names the `name` member of every `struct room` in the program.
The struct is identified by its tag, or by a typedef name when no struct has that tag.
`#pragma drumtext(msgs)` names a static `char *` object or a one-dimensional array of them.
A bare name identifies every static object of that name, an external one, each file's static one
and each static local.
`min(N)` among the names keeps a literal of fewer than N chars in memory as an ordinary string for
that pragma's names, so a short name costs no drum read:
```
#pragma drumtext(room.name, room.desc, min(32))
```
The members can be `const char *`.
The pragma can be in a file of its own and the struct can be defined in another file.

Each read of a named pointer returns the address of one of two buffers in memory.
- The address stays valid until the second read of a named pointer after it, including reads made by a
  signal handler.
  A string needed longer should b copied with `strcpy`.
- Two named pointers read together point into different buffers, so their strings are compared
  with `strcmp`, not `==`.
  A test against NULL works as usual.
- A read whose drum transfer fails 4 times or a drum holding another build's strings, gives an empty
  string, and the program continues.

What a named pointer can hold is limited and every read of one fetches its string.
A named pointer can be initialized with a string literal or a null pointer, assigned a string
literal, a null pointer, or the value of another named pointer.
A struct copy or `memcpy` copies the stored values and the copy reads as the original does.
A struct written to a file by `fwrite` holds the stored values.
Only the same build of the program can read it back.

c1 gives an error for each of these:
- Any other value stored in a named pointer.
- The address of a named pointer taken,
  `offsetof` and `sizeof` are allowed.
- A named array used other than by subscript or `sizeof`.
- A read of a named pointer in a function a sequence-break handler calls.
- A union's member, an array member, or an array of more than one dimension.
- A literal longer than 4,093 chars.
- A pointer named by two pragmas.

The strings are packed into read-only overlays on the drum and loaded with the program's `.ovl` as code
overlays are.
The two buffers are one window of twice the longest string's words at the top of the lowest bank from
1 up with space.
Under `-banks 1` the window is in bank 0 and ends at 07750.
A program without the pragma is unchanged.
With it the code costs about 160 words plus the window and 4 words of the overlay table for each
overlay.

Each read of a string on the drum waits for the drum to rotate to it, 17.4 ms on average and 34.8 ms
at most, plus 8.5 µs a word.
Reading a pointer whose string is already in memory costs no drum read.

`-map` shows the window, each string overlay's track and drum addresses, and for each named pointer
how many strings went to the drum and how many stayed in memory, with their size.
`-size` counts the strings in the **overlays** column and the window in **bss**.
`-interp` cannot run a program that reads a string from the drum.

### The map

`-map` prints on stdout each bank's functions, data, and strings with their addresses and word count, bank
0's free words, the overlays and their windows, the recursion stack, the heap and the am1 files on the
command line, then the runtime.
The runtime has a line for each runtime file, C library file, library part and package linked, with its
word count and the first line of the program that uses it:

```
  devio.am1        68 words  reached by main (rotate.c:129), a device, through open
  fd.c            680 words  reached by main (rotate.c:129), through open
  time.c          241 words  reached by main (rotate.c:193), through clock
  the program's own: 546 words, of 2074
```

A library function that the optimizer inlined is counted with the program function that calls it.
**the program's own** is the program's functions and all the data, including library data.

`-size` prints one line under a heading, similar to the  Unix `size` command, counted in words:

```
   text    data     bss  overlays    dec    oct  filename
  24526   10174   25815     16706  77221 226645  rogue
```

- **text** is the code of the program, the library, the runtime, and the am1 files.
- **data** is the initialized statics, the strings, the constants am1 places after the code, and the
  copy `-restartable` keeps.
- **bss** is the uninitialized statics, the functions' local words, the recursion stack, the heap and the
  overlay windows.
- **overlays** is the total overlay words on the drum, both code and data.
- **dec** and **oct** give the total in decimal and in octal, the words in memory plus the overlays.
  The words in memory are text, data and bss.
- **filename** is the program's name as `-o` gave it.

## The console
`printf`, `puts`, `putchar`, `getchar`, `gets`, `fgets`, `scanf`, and the other `stdin`, `stdout` and
`stderr` functions use the console, chosen when the program starts:
- **Sense switch 6 on:** the typewriter.
- **Sense switch 6 off:** DCS2 line 0, a telnet server on port 2030.
  The program waits at its first output or input until you connect:
  ```
  telnet <host> 2030
  ```
  If you disconnect, input reads as end of file and output is dropped.

`c1 -console tty`, `-console dcs`, or `-console punch`, the paper-tape punch, output only,
chooses the device when compiling.\
`<pdp1/console.h>` lets the program change it as it runs, `console_tty()`, `console_dcs()`,
`console_punch()`, `console_auto()` which reverts to sense switch 6's choice and is read again immediately,
and `console_which()` to identify the current assignment.

A full-screen program on a DCS2 console reads keystrokes one at a time.
This is hidden by the line-oriented input methods.
The typewriter and the punch do not support character input.
However, it can use these single-character calls:
- `console_getc()` waits for the client's next char and returns it as sent, 0 to 0377, unedited and not
  echoed.
  It returns 003 when sense switch 3 is turned on while it waits, and `EOF` when the port disconnects.
- `console_ready()` is nonzero when `console_getc` would not block, a char waiting, the port closed, or
  sense switch 3 on.
  It never waits for a char, however the first operation on the line waits for a connection.
- `console_intr()` acts on a ^C that `console_getc` returned as `getchar` acts on one, raising `SIGINT`,
  or under `SIG_DFL` ending the program as `exit(130)` does.
  It returns when `SIGINT` is ignored or its handler returns.
- `console_write(s, n)` sends the n chars `s[0]` to `s[n-1]` on the current console, a NUL included.
  It sends the same chars that n calls of `putchar` would send, faster on DCS2.
  It returns n, or 0 when n is 0 or less.
  When the DCS2 client disconnects during a connection, `console_write` raises `SIGHUP` as `putchar` does.
  It then returns the count of chars taken, up to and including the one whose send found the line lost.
  On a port already lost it takes all n chars and drops them.\
  Under `-O` the library's `puts`, `printf` and `fputs` to the console send their text by `console_write`.

Otherwise, **input is a line at a time**, as on a Unix terminal.
The program sees the line when you press RETURN, up to 127 chars.
Backspace erases a char.\
On DCS2 the program echoes what you type and DEL erases a character.\
A key pressed before the program starts is never read.\
For the typewriter a character the FIODEC character set has no code for, such as a colon or a semicolon, is dropped.

**^C**\
At a console read, a DCS2 client's ^C or sense switch 3 turned on for either console interrupts
the read and raises `SIGINT`.
With no handler the program ends as `exit(130)` does, its files flushed and closed, `atexit`'s functions
run, the connection closed for DCS2.

A handler that returns causes the read to start again on an empty line.
With `SIG_IGN` the ^C is dropped and ignored.

Sense switch 3 fires when it is turned on, so a switch already on when the program starts must be
turned off and on again.

A program that never calls `console_getc` also sees a ^C while it writes to the console,
so a long listing can be stopped.
The write checks for a ^C at each newline, and once for each `console_write` call.
The ^C is echoed on DCS2 and raises `SIGINT` as at a read.
With no handler the program ends as `exit(130)` does, and a handler that returns, or `SIG_IGN`, lets
the write continue.
A char other than ^C typed during the write is kept for the next read, which gets it first.
Only one char is kept.
Chars typed after it, a ^C included, wait for that read.
On the typewriter sense switch 3 turned on during the write stops the write the same way.
A ^C while the program only computes is not seen.
Telnet clients must send ^C as an immediate character, character mode, which DCS2's telnet negotiation asks for.

**Character mode, `<termios.h>`**\
`tcgetattr` and `tcsetattr` read and change the console's settings as on Unix, for descriptors 0, 1
and 2.
Any other descriptor gives -1 with `errno` set to `ENOTTY`, or to `EBADF` when the descriptor is not open.
The default is the line editing above.
Clearing `ICANON` in `c_lflag` gives character mode.
`getchar` then returns each key as it is typed, and `read(0, buf, n)` returns what has arrived, as
`VMIN` and `VTIME` direct.
Clearing `ECHO` stops the echo.
```
struct termios t, saved;
tcgetattr(0, &saved);
t = saved;
t.c_lflag &= ~(ICANON | ECHO);
tcsetattr(0, TCSANOW, &t);
/* ... keys one at a time ... */
tcsetattr(0, TCSANOW, &saved);
```
The settings that act are `ICANON`, `ECHO`, `ECHOE`, `ECHOK`, `ECHONL`, `ISIG`, `NOFLSH`, `IEXTEN`,
`ICRNL`, `IGNCR`, `ISTRIP`, and `c_cc`'s `VINTR`, `VQUIT`, `VSUSP`, `VERASE`, `VKILL`, `VWERASE`,
`VEOF`, `VEOL`, `VMIN` and `VTIME`.
`VQUIT`, `VSUSP`, `VKILL`, `VWERASE`, `VEOF` and `VEOL` are off until the program sets them.
A Return reads as `'\n'`, or as `'\r'` with `ICRNL` cleared.
`TCSAFLUSH` and `tcflush` drop the keys not yet read.
The rest, among them `c_oflag`, `c_cflag` and the speeds, are kept and returned but change nothing.
The speed reported is `B9600`.
On the typewriter, which prints every key itself, the echo flags change only what the program would add.
Character mode costs about 600 words, and a program that never calls `tcsetattr` pays nothing.

**The command line**\
With `#pragma args` or `#pragma args("prompt")` in the program, the runtime asks for a
line at every start and splits it into words for `main(int argc, char **argv)`, recognizing the shell's
quotes, `'...'`, `"..."`, and backslash.

The bare form's prompt is `> ` followed by the program's name and a blank, `> args ` for *args.rim*.
`argv[0]` is the program's name.
There is no redirection.

In a program that calls `getenv`, `$NAME=value` sets a value for `getenv` and is not passed to `main`,
see *Values for getenv*.

Without the pragma, `main` gets `argc` 1 and the program's name.
On the punch nothing is read and `argc` is 1.

### A program with no console

A program that calls `read` or `write` links the console even when it never uses it, since descriptors
0, 1 and 2 are the console and c1 cannot tell which descriptor a call is given.
Use this pragma in a program that uses no console:

```
#pragma console(none)
```

This saves about 750 words in a program that reads a device and has no use of the console.
The pragma goes in any of the program's files, but not in a package's files.

- Descriptors 0, 1 and 2 are not open.
  `read`, `write` and `close` of one return -1 with `errno` set to `EBADF`.
  The first file opened is still descriptor 3.
- A use of the console is an error at the first call that uses it from `main`.
  This covers `printf`, `puts`, `putchar`, `getchar`, `gets`, `scanf`, `<pdp1/console.h>`,
  `<termios.h>`, `#pragma args` and the curses packages.
  It also covers `fgets` in a program that opens no file, it could read only the console.
- Output to `stdout` or `stderr` by a stream call, such as `fprintf(stderr, ...)`, `perror` and the text
  of a false `assert`, compiles but fails when it runs, with `errno` set to `EBADF`.
  `freopen` can put `stdout` or `stderr` on a device, and `fprintf` to it then works.
  `printf` and `puts` are still errors.
- `dcs` and `dcs:2030` are the console's port, so opening either fails with `ENODEV`.
  Other DCS2 ports work, and so does `tty` when `#pragma device` names it explicitly.
- A runtime error's message goes to the punch, see *Runtime errors*.

## The devices as files

Include `<stdio.h>`, `<fcntl.h>`, and `<unistd.h>` as needed.\
A program opens a device as a file, by name, with `open` or `fopen` and uses
the usual calls on it: `read`, `write`, `lseek`, `close`, `fcntl`,
and the corresponding stream functions `fgetc`, `fgets`, `fputs`, `fprintf`,
`fread`, `fwrite`, `fseek`, `ftell`, `fflush`, `setvbuf`, etc.\
Errors set `errno`, `<errno.h>` lists each and when it is set, `perror` and `strerror` describe them.

### Naming the drivers: `#pragma device`

A file name can be built at run time so c1 cannot tell from the strings which devices a program uses.
The program names them:

```
#pragma device(dcs, microtape, fs)
```

The names are:

| Name | The driver |
|---|---|
| `tty` | the typewriter |
| `ptr`, `ptp` | the paper-tape reader and punch |
| `dcs` | DCS2 telnet lines |
| `drum` | the Type 23 drum, raw |
| `microtape` | the microtape drives, raw |
| `disk` | the IBM 1301 disk, raw |
| `fs` | the file system on whichever of `drum`, `microtape` and `disk` is also named |
| `lpt`, `lpt(64)` | the Type 62 line printer or the Type 64, as configured in pidp1.config |
| `ufs` | the Linux host's files |
| `plotter` | accepted but not needed, the plotter is linked when used |

`fs` and `ufs` take counts:
- `fs(N)` lets N volumes be mounted simultaneously, two by default, and `fs(N, F)` also lets F volume files be
  open simultaneously, 1 to 5, five by default.
  Each open file uses 0417 words, a smaller F saves memory.
- `ufs(N)` lets N host files be open, 1 to 5, five by default, each with a buffer of 128 words.\
  `ufs(buffered)` buffers writes as well as reads, as does `ufs(N, buffered)`.\
  `ufs(binary)` opens every host file in binary mode, as if its `fopen` mode had a `b` or its `open`
  flags held `O_BINARY`.
  It is for a program whose sources cannot be changed to ask for binary mode, such as a BSD program,
  see *UsingC1Packages.md*.
  The options combine in any order, e.g. `ufs(2, buffered, binary)`.\
  `read` of a host file can return fewer chars than was requested before the end of the file when it reaches
  the end of the buffer.
  Call `read` again for the rest.
  Only a return of 0 means the end of the file.

Only the named drivers are compiled in and a program using only the console includes none of them.
An `open` of a name whose driver is not named fails with `ENODEV`.
c1 warns at a call of `open`, `fopen` or `freopen` in a program with no `#pragma device` and at
`remove`, `rename`, `tmpfile` or `tmpnam` with no file system.

### Names

Numbers in a name are always decimal.

| Name | The device |
|---|---|
| `tty` | the typewriter, in and out |
| `ptr`, `ptp` | the paper-tape reader in, the punch out |
| `dcs:PORT` | a DCS2 channel, a telnet server listening on PORT |
| `dcs` | the console's line 0, port 2030 |
| `microtape:U` | drive U raw: its 576 blocks of 256 words, no file system |
| `microtape:U:NAME` | file NAME in drive U's file system |
| `drum`, `drum:F-L` | the drum raw: all of it, or tracks F to L |
| `drum:F-L:NAME` | file NAME in the file system on tracks F to L |
| `drum:F:NAME` | file NAME in the file system whose first track is F, the size from its directory records |
| `disk:M`, `disk:M:F-L` | the IBM 1301's module M, 0 to 9, raw, all of it or tracks F to L, 0 to 9999 |
| `disk:M:F-L:NAME` | file NAME in the file system on module M's tracks F to L |
| `disk:M:F:NAME` | file NAME in the file system whose first track on module M is F, the size from its directory records |
| `lpt`, `lpt:PATH` | the line printer, its host output file as configured, or PATH |
| `ufs:PATH` | the host's file PATH |
| `console` | to `freopen` only: a standard stream's own console |

With `ufs` named as a device, any name that is not qualified by a device is a host file, so `"results.txt"` is
the same as `"ufs:results.txt"`, a host file called `ptr` must be written `ufs:ptr`.

Descriptors 0, 1 and 2 are the console, whichever one is chosen.
In a program with `#pragma console(none)` they are not open.
At most `FOPEN_MAX` (8) descriptors are open at once, the console's three included.
Every descriptor the program opens is closed at every end, `main` returning, `exit`, and a fault.

### Modes, options and settings

The `fopen` mode is C's (`r`, `w`, `a`, `+`, `b`), and can also be followed by device options after a comma:
```
fp = fopen("dcs:2031", "r+,notelnet,echo");
fp = fopen("drum:24:LOG", "w,blocks=20");
```

DCS2 takes `telnet`, `notelnet`, `echo`, `noecho`, `fiodec` and `ascii`; the printer `fiodec` and `ascii`;
a new file on a volume `blocks=N`.
Any other option is `EINVAL`.

`open` takes `O_RDONLY`, `O_WRONLY`, `O_RDWR`, `O_CREAT`, `O_TRUNC`, `O_APPEND`, `O_NONBLOCK`, `O_TEXT`
and `O_BINARY`.

Everything else is `<pdp1/devctl.h>`'s `devctl(fd, request, arg)`, which returns 0 or the value asked
for, or -1 with `errno` set.

The header lists each request, and the device sections below give the main ones.

Four standard calls also apply:
- `fcntl(fd, F_SETFL, O_NONBLOCK)` makes a descriptor non-blocking,
  `read` returns -1 with `EAGAIN` when there is nothing to read.
- `setvbuf` sets `_IOFBF`, `_IOLBF` or `_IONBF` on a stream.
  It matters on a volume file and on a host file under `ufs(buffered)`, the only buffered writes.
- `ungetc` pushes back one char.
- `fdopen(fd, mode)` makes a stream of a descriptor that `open` returned.
  The mode is `r`, `w` or `a`, followed by any of `+` and `b`.
  Any other letter, or a device option, is `EINVAL`.
  `fdopen` only checks the mode.
  The stream keeps the access and the text or binary mode that `open` gave the descriptor.
  A descriptor that is not open is `EBADF`.
  `fclose` of the stream closes the descriptor.

### The typewriter

`tty` is the typewriter, opened regardless of what the console is.
Output is converted from ASCII to FIODEC with case shifts, and input back to ASCII.
Opening it clears program flag 1 so a char printed before is not read as a key.

### Paper tape

`ptr` reads by `rpa`, `ptp` punches by `ppa`.
In binary mode every frame is a char.
In text mode the reader skips blank frames.
The reader gives no signal when its tape runs out, once the first frame has been read a read
gives end of file when no frame is read for one second.\
`devctl(fd, DC_TIMEOUT, ms)` changes the wait, 0 waiting forever.

### DCS2

`dcs:PORT` takes the lowest free channel from 1 up and listens on PORT with ASCII, telnet on, DCS2's echo off.
`open` and the first `read` or `write` waits for a connection unless the descriptor is non-blocking.
A text-mode read takes CR, CR LF, CR NUL or LF as one `'\n'`; `'\n'` is written as it is, telnet sending
it as CR LF.

After a remote connection disconnects, a read gets whatever DCS2 still holds of the last chars received
then returns 0 (end of file).
A `write` returns -1 with `EPIPE`.

The requests:
- `DC_CONNECTED`: 1 when a client is connected now.
- `DC_HANGUP`: close the port; listen for the next connection.
- `DC_WAIT`: after a lost connection, listen again and, unless non-blocking, wait for the next.
- `DC_ECHO`, `DC_TELNET`, `DC_FIODEC`: arg 1 or 0 turns each on or off.
- `DC_PORT`: listen on another port.

`DC_TELNET`, `DC_FIODEC` and `DC_PORT` reopen the channel, dropping a current connection.\
A program serving several connections should open a port for each and poll them with non-blocking reads.

### The drum and microtape, raw

`drum`, `drum:F-L` and `microtape:U` are raw with no directory and no file system.
A raw range needs both tracks, so `drum:F` alone is `EINVAL`.
- Transfers move whole words.
  An offset or a buffer address that is an odd number of chars is `EINVAL`.
- A tape transfers whole blocks only.
  A count that is not blocks of 512 chars or a position not at a block's start is `EINVAL`.
- The entire drum is 131072 words, 262144 chars, and a tape is 147456 words, 294912 chars,
  so positions are `long` or `off_t`.
- `devctl(fd, DC_SEEKBLOCK, n)` seeks to block n.
- `devctl(fd, DC_MOUNT, "name")` mounts a tape image on the drive.
  A name without a leading `/` is under `/opt/pidp1-mods/Microtapes`.
  A missing image is created as a blank tape.
  Null or 0 unmounts whatever is mounted.
- A read past the end gives 0, a write `ENOSPC`.
- A microtape transfer turns sequence breaks off while the tape seeks, up to about 30 seconds for a
  search.
- The drum tracks of the program's overlays cannot be opened (`EACCES`).

### The IBM 1301 disk, raw

With `disk` named, `disk:M` and `disk:M:F-L` are module M of the IBM 1301, all of it or tracks F to L,
raw with no file system.
*UsingIBM1301Disk.md* describes the disk and how a module is configured.
- Transfers move whole words, as on the drum.
  An odd count, position or buffer address is `EINVAL`.
- A module is 10000 tracks of 880 words, 17.6 million chars, so a position past an `int`'s range needs
  `lseek` with a `long`.
- A read at the end of the range gives 0, a write `ENOSPC`.
- A module that is not installed or is set inoperative is `ENXIO` at the open, as is a module past 9 or
  a track past 9999.
  A malformed name, such as `disk:0:5`, is `EINVAL`.
- c1 reads the module's layout of records at the module's first open.
  The layout can be any six-bit format that is the same on every track.
  A record that is not a whole number of words is `EIO`.
- One track buffer of 957 words serves every disk descriptor.
  The buffer is written back when another track is needed, at `close`, at `fflush` of a stream over the
  disk, and at every end of the program, so a halt loses at most that one track.
- Whole records read or written at a record's start go directly between the disk and the program's
  array, with no copy, when the array lies within one bank.
- Nothing keeps a program off another system's tracks.
  Name only the tracks the program uses.
- Sequence breaks are off during each disk command.

The requests:
- `DC_DKLAYOUT` fills a `struct dk_layout` with the words a record, the records a track and the
  range's tracks.
- `DC_SEEKBLOCK` seeks to record n of the range, since a block is a record on the disk.
- `DC_FLUSH` writes the track buffer back.
- `DC_DKWCHECK` with 1 checks every write by the disk's write check, which adds about 34 ms to each
  write.
  A difference gives `EIO`.
  The check is off at the start.
- `DC_DKSENSE` fills a `char[10]` with the status of the last command that ended unusually.
- `DC_DKFORMAT` formats whole cylinders of the range with the layout in a `struct dk_format`, taking
  about 2 seconds a cylinder.
  The request fails with `EACCES`, writing nothing, unless the operator has set `ibm1301format=on` in
  pidp1.config.

### The file system

With `fs` and `drum`, `microtape` or `disk` named, `drum:F-L:NAME`, `drum:F:NAME`, `microtape:U:NAME`,
`disk:M:F-L:NAME` and `disk:M:F:NAME` are files in the file system defined by **Am1Includes**'
FILESYSTEM, the same one am1 programs and **fstool** use, see *UsingFstool.md*.
- `drum:F:NAME` names a drum volume by its first track alone.
  It is mounted at the size its directory gives, as **fstool** does.
  `drum:F-L:NAME` must give the volume's actual size or the mount is refused (`ENXIO`).
- `disk:M:F:NAME` likewise finds a disk volume's size in its directory.
  A disk volume holds at most 15844 blocks, so a larger range leaves the rest unused.
  Two volumes whose tracks overlap on one module are refused (`EBUSY`).
  `DC_FORMAT` on a raw `disk:M:F-L` makes a volume there.
- Names are 1 to 9 chars, a volume holds 31 files, and a file at most 0777 blocks of 256 words.
- A volume is mounted at the first open of a file on it and stays mounted while any are open.
- A file never grows past the blocks it was created with.
  A new file gets the volume's largest gap, or `blocks=N`, and is trimmed to its actual length when closed.
  Until then it holds that entire gap, a second new file on the volume gets `ENOSPC` unless one of them was
  given `blocks=N`.
- `"w"` on an existing file writes a new one which replaces the old at close.
  A halt leaves the old file intact.\
  `"a"` and `"r+"` write within the file's blocks, error `EFBIG` if written past them.
- `remove`, `rename`, `tmpfile` and `tmpnam` work on a volume.
  `rename` keeps a file on its volume and refuses an existing name.
- A volume is made by `devctl(fd, DC_FORMAT, force)` on a raw descriptor of the tracks or the drive.
  Without force, a volume whose directory blocks hold another program's data is refused (`EEXIST`).
- `devctl(fd, DC_SEEKBLOCK, n)` seeks to a file's block n, and `DC_FSSTATUS` gives the file system's
  last status for a program that must tell if there was a halt from a bad block.

The file system's code goes in a bank of its own so a program using `fs` needs at least two banks.

### The line printer

`lpt` is the Type 62 printer, or the Type 64 with `#pragma device(lpt(64))`.
The selection must match what is configured in the pidp1.config file.
It is written only and opened by one descriptor at a time.

- `'\n'` prints the line and spaces one, `'\f'` prints it with a form feed, `'\r'` returns to the line's
  start so the next chars overstrike, `'\t'` spaces to the next multiple of 8, and a char past column
  120 prints the line first and starts a new one.
- `fiodec` as an option takes each char as a FIODEC code.
- `lpt:PATH` sends the printout to the host file PATH.
  A name without a leading `/` is in the emulator's working directory instead of the configured one.
- `devctl(fd, DC_LPTSPACE, n)` prints the line with spacing format n, 0 to 7, and `DC_LPTTYPE` gives 62
  or 64.

*UsingTheType62LinePrinter.md* and *UsingTheType64LinePrinter.md* describe the printers.

### The host's files

With `ufs` given, a program reads and writes files from the Linux host the emulator runs on.
A name is relative to the emulator's working directory unless it is an absolute path,
`~` is the home directory, and a name is at most 85 chars.
```
#include <stdio.h>
#pragma device(ufs)

int main(void)
{
    FILE *fp;

    fp = fopen("notes.txt", "w");
    if( fp == NULL )
    {
        perror("notes.txt");
        return 1;
    }
    fprintf(fp, "written by the PDP-1\n");
    fclose(fp);
    return 0;
}
```

- Text and binary modes are as *Binary data and how it maps to host files* describes.
  `#pragma device(ufs(binary))` makes every host file binary, whatever its mode says.
- Reads are buffered.
  Writes go to the host at each call unless the program gives `ufs(buffered)`, much faster for many small writes.
- A file `O_CREAT` creates takes `open`'s third argument as its permissions.
  `fopen` sets 0666.
  The host's umask applies as expected.
- `remove` deletes a host file.
  `rename` of a host file is `EINVAL`, since the ufs IOT has no rename.
- `tmpfile` and `tmpnam` use the host when `#pragma tmpdir` names a host directory or when no volume
  is mounted.
- A host file stays open across a halt and a continue.
  Starting the program again closes it.

### What a halt loses

A buffer's unwritten chars, a volume file's current block and, under `ufs(buffered)`, a host file's
chars not yet sent are only in core until `fflush`, `fclose`, or the program's end flushes them.
A continued halt keeps them.
A halt and a new start or an emulator shutdown loses them, since the start clears the descriptors and
buffers.
A program that must survive a halt must call `fflush`, or set `_IOLBF` or `_IONBF` with `setvbuf` on the
streams that matter.

### The plotter

The CalComp plotter is `<pdp1/plotter.h>`'s functions, not a file, only linked when the program uses them:
- `plot_pen(down)`
- `plot_step(dx, dy)`, one step, straight or diagonal
- `plot_move(dx, dy)`
- `plot_to(x, y)`, a line
- `plot_x()`
- `plot_y()`
- `plot_wait()`

The position counts steps from where the pen was when the program began,
x to the right and y up.
Each command waits only for the one before it to complete,
so the program continues to compute after issuing a command.
`plot_wait` waits for the last command to complete.
A program on an emulator without the plotter waits forever at its first command.
*UsingThePlotter.md* describes the plotter.

## FIODEC

The typewriter's character set is FIODEC, 6 bits with case shifts, while C's strings are ASCII.
The library converts automatically for the console and the `tty` file.
A program doesn't need to take any special action.

For a program that wants to use FIODEC:
- `__fiodec("text")` is a block of packed FIODEC, three codes a word, with the case shifts and a stop
  code, as `const __word *`.
  A char with no FIODEC code is a compile error.
- in `<pdp1/fiodec.h>`:
  - `fiodec_pack` packs a C string to FIODEC
  - `fiodec_unpack` does the reverse
  - `fiodec_len` gives the length in characters
  - `fiodec_puts` writes to the console without translation

## The displays

**The Type 30:**
- `__dpy(x, y)` plots a point and waits for it to complete, returning 1 if there was a light pen hit on it.
- `__dpyi(x, y)` plots and continues at once, with no pen hit detection.

A third argument, 0 to 7, sets the intensity.\
`<pdp1/type30.h>` has the coordinate range and `<pdp1/lightpen.h>` `pen_aperture(d)` sets the pen's aperture
for both displays.
The Type 30 must be redrawn continually.

**The Type 33 symbol generator** draws 5 by 7 dot characters on the Type 30, by `<pdp1/type30.h>`'s
functions:
- `t33_format(format)` sets the size, `T33_SIZE(0)` to `T33_SIZE(3)`, ored with `T33_AUTOSPACE` for a
  gap after each character.
- `t33_at(x, y, level)` places the next character's lower left corner in the Type 30's coordinates, at
  a level of 0 (normal) to 3 (brightest), or 4, drawn but not seen.
  It needs the emulator's `sdb` setting on, its default, and a `__dpyi` immediately before it loses its
  point.
- `t33_space()` moves one character space to the right.
- `t33_putc(c)` draws an ASCII character, 040 to 0177, and skips any other, `'\n'` included.
  `t33_puts(s)` draws each character of a string.
  Their glyphs are **Am1Includes**' SYMGEN/ascchars.ac, linked only when one of the two is called.
- `t33_glyph(left, right)` draws a character from its two words, as the Type 33 gpl and gpr IOTs expect them.
  `T33_SUBSCRIPT` in the left word lowers it two dot pitches.

Each character steps the current location one character right plus the gap defined by `T33_AUTOSPACE`.
Each line of text usually starts with its own `t33_at` unless text is being concatenated.
Each drawing call returns the light pen's hit, 1 when the pen saw a character the call drew, 0
otherwise, and a hit also sets program flag 3, as `__dpy` does.
The pen sees a character at its bottom center or bottom right dot.
Like any Type 30 display, the text must be redrawn to remain visible.

**The Type 340:**\
A display list is an array of `int`, each element one 340 word built from
`<pdp1/type340.h>`'s `T340_` macros.
The Type 340 executes a display list autonomously and asynchronously.

```
#include <pdp1/type340.h>

static int box[] =
{
    T340_SCALE(0) | T340_INTENSITY(5) | T340_NEXT(T340_POINT),
    T340_Y(400) | T340_NEXT(T340_POINT),
    T340_X(400) | T340_NEXT(T340_VECTOR),
    T340_DELTAX(100) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(100) | T340_UP | T340_VISIBLE,
    T340_DELTAX(100) | T340_LEFT | T340_VISIBLE,
    T340_DELTAY(100) | T340_DOWN | T340_VISIBLE | T340_END,
    T340_HALT
};

int main(void)
{
    for( ;; )
    {
        t340_start(box);
        t340_wait();
    }
}
```

- `t340_start(list)` runs a list in any bank
- `t340_stop()` stops it
- `t340_wait()` waits for a 340 condition flag(s)
- `t340_flags()` and `t340_clear()` read and clear them
- `t340_resume()` continues after a pen hit
- `t340_where()` gives the address where the 340 halted
- With `T340_LPON` in a list, a pen hit stops the 340 and `t340_pen(&x, &y)` gives the coordinates.
- `t340_text(list, s)` packs a string into character words that are then displayed.
- Every list ends with `T340_HALT` or a jump back to an earlier location for automatic refresh.
- The screen coordinates range from 0 to 1023 on each axis, (0, 0) at the lower left.
- A program that started the 340 has it automatically stopped when it halts.

`__type340("...")` packs Type 340 text at compile time, as am1's *type340* directive does.
Its escapes are am1's, `\U`, `\L`, `\A`, `\e`, `\b`, `\s`, `\u`, `\n`, `\l`, `\r` and octal, not C's.
The shifts follow the text, as in am1, and `\U` or `\L` forces one.
An explicit shift goes first, so the text shows the same whatever shift an earlier text left the 340 in.
The end code goes last.
In a display list's initializer the words go in where `__type340` stands, one element each.

```
static int msg[] =
{
    T340_SCALE(1) | T340_INTENSITY(5) | T340_CHARSETS(2) | T340_NEXT(T340_POINT),
    T340_Y(500) | T340_NEXT(T340_POINT),
    T340_X(200) | T340_NEXT(T340_CHARACTER),
    __type340("Hello, World"),
    T340_HALT
};
```

The word before the text must select character mode, and the word after the text is read in parameter mode.
Lower case needs `T340_CHARSETS(2)`.
`sizeof(__type340("..."))/sizeof(int)` is the number of words.
Anywhere else `__type340("...")` is a `const int *` to its words.

**IMPORTANT** - if any of the subroutine modes are used, the instructions **MUST** be in bank 0 or 1.
Those instructions have the target address as a 13 bit field in the instruction, addresses 0-8191,
0-017777 octal.

*UsingType340Display.md* describes the operations in more detail.

## Packages

A package is a library in addition to C's intrinsic library, a directory of `.c` files under
c1's `Usr/lib`, with its includes in `Usr/include`.
A program uses one by adding `-l name` on the command line or by `#pragma library(name)` in any of its files,
and a package's include file can also name it.
Including that is sufficient if the include has the pragma in it.
- `-L dir` names a directory searched for packages before `Usr/lib`.
  `C1_USR` overrides the location of `Usr`.
- Each package named is compiled once regardless of how often it is given, after the program's files.
  As with the C library, only what the program uses is linked.
- A program's definition of a name replaces a package of the same name.
  Two packages defining one name are an error, as is a package not found.

c1 comes with an implementation of curses as three packages,
`cursescore` containing the screen, the calls, and the keystroke processing, `curses` for VT100 output,
and `curses340` for output on the Type 340 display.

`#include <curses.h>` adds the ones the program needs.
`<curses.h>` also adds `terminfo`, the package that has the terminfo calls.

c1 also comes with `bsd`, a package that lets a BSD program compile with its sources unchanged,
`unixv1`, which reads and writes a Unix V1 file system on the IBM 1301 disk,
and `type30`, which finds and tracks the light pen on the Type 30, see *UsingC1Packages.md*.

### The curses library

The curses implementation is for full-screen programs.
It is written to the *ncurses* interface so a program written for ncurses compiles unchanged.
*Every ncurses call*, below, lists the calls that work, the calls that are accepted and do nothing,
and the calls that are not implemented and will give a copile error.

The screen and the keys:
- The screen is a fixed 80 by 24 VT100 on a DCS2 console, its telnet client's terminal.
  `initscr` on the typewriter or the punch writes a message and ends the program with status 1.
- `stdscr` is the screen itself.
  `curscr` is a name only, `wrefresh(curscr)` clears the terminal and sends the entire screen again.
- `newwin` makes a window with cells of its own, taken from the heap.
  A 23 by 79 window takes about 1,000 words, so a program with a window that large needs a
  `#pragma heap`.
  `subwin` and `derwin` make a window that shares the cells of its parent.
- A window's refresh copies its changes onto the screen at the window's position.
  The `stdscr` cells under the window are overwritten, `touchwin(stdscr)` cannot restore them.
  A window that shares the cells of `stdscr` sends every change on the screen at its refresh.
- `wnoutrefresh` copies a window's changes onto the screen, and `doupdate` sends the screen's changes
  to the terminal.
- `delwin` returns `ERR` for `stdscr` and for a window that still has subwindows.
- `box` and `wborder` draw a character given as 0 using `|` for a side, `-` for the top or bottom, and `+`
  for a corner.
- `scrollok` accepts `FALSE` and returns `ERR` for `TRUE`.
  `baudrate` returns 9600, and `mvcur` moves the terminal's cursor immediately.
- A cell holds a char of 7 bits and two attributes, `A_BOLD` and `A_REVERSE`.
  `A_STANDOUT` is `A_REVERSE`, as a VT100 shows standout.
  `winch` returns the char with its attributes, and `A_CHARTEXT` masks it to the char alone.
  The other attributes, such as `A_UNDERLINE` and `A_DIM`, each have a bit above the cell's 9 bits,
  and a cell drops them.
- `waddch` draws BS, CR, LF and TAB as curses does, any other control char as ^X in two cells, and wraps
  at the right margin.
- `waddch` never scrolls.
  A char stored at the bottom-right corner is kept but never sent, since the VT100 would scroll, and
  `waddch` returns `ERR` there.
  The same holds at a window's bottom-right corner, and a window wraps at its own right margin.
- A row is copied by one call.
  `winchnstr` gives up to n cells from the cursor to the right margin, all of them for a negative n,
  then a 0, and returns the count.
  `waddchnstr` stores up to n cells, all for a negative n, stopping at a 0 or the right margin, each as
  it is, with no control char treated specially, no attribute added, and no wrap.
  Neither moves the cursor.
- Keys are read a character at a time, unedited, and `echo`, the default, displays each one read.
  Under `keypad`, arrow key sequences arriving within `ESCDELAY` ms (100 by default) are
  `KEY_UP`, `KEY_DOWN`, `KEY_LEFT` and `KEY_RIGHT`, BS and DEL are `KEY_BACKSPACE`, and an ESC alone
  is 033.
- A ^C, a client's 003, or sense switch 3, raises `SIGINT` as `getchar` does unless `raw` has made it
  data.
  `nocbreak` changes nothing else.
- Curses sets the console's settings as on Unix.
  `initscr` turns the echo off, `cbreak` and `raw` give character mode, and `endwin` restores the
  settings.
  `getchar` and `read` also follow these settings.
- `wgetch` refreshes the screen first when it has changed.
  A lost connection reads as `ERR`.
- On the VT100, `initscr` sets an `atexit` function that puts the terminal back into normal mode,
  its attributes off and the cursor on the last row, so a program that ends by `exit`,
  `main`'s return or a ^C leaves it clean, `endwin` or not.

`<curses.h>` declares each call.

#### Curses on the Type 340

A program compiled with `-DCURSES_340` draws its screen on the Type 340, its keys still come from the DCS2
client's telnet session.
The macro must be seen by every file that includes `<curses.h>`, which is why it should be given on the
command line.
- The screen is the 342's characters at scale 1, 80 by 24 in a 960 by 432 area centered on the display.
  `A_BOLD` is drawn brighter, `A_REVERSE` brighter and underlined, the cursor as an underline, and @,
  which the 342 has no code for, as its blob.
- The 340 redraws the screen by itself from a pool of `CURSES340_POOL` words in bank 1, 1000 unless
  the program defines it, again the same in every file (`-DCURSES340_POOL=2500`).
  A screen too large for the pool is drawn by the program while `wgetch` waits for a key.
- `curses340_stop()` stops the 340 and the screen fades. `curses340_start()` starts it again.
- A file that sets `#pragma bank` before including `<curses.h>` finds it set to `bank(auto)` after.

#### The calls

- `<curses.h>` has every name of ncurses 6.6's `<curses.h>` that works with plain chars.
- `<curses.h>` has none of the wide-char calls, the `_sp` calls, or the panel, menu and form libraries.
- `NCURSES_VERSION` is `"6.6"`, and `__C1_CURSES` is defined for a program that needs to know this is curses,
  not ncurses.
A call that a program does not use adds nothing to the program.

Each call is in one of three groups:
- A call that is functional does what ncurses does, within the 80 by 24 screen and the cell's 9 bits.
- An accepted call returns `OK`, or the answer ncurses would give, and does nothing.
- A refused call returns `ERR`, `NULL`, `FALSE` or 0 and does nothing.

Each call below also has the `w`, `mv` and `mvw` forms that ncurses gives it, such as `addch`, `mvaddch`
and `mvwaddch` for `waddch`.

| Calls that work | Names |
|---|---|
| Writing | `waddch`, `waddnstr`, `waddchnstr`, `wechochar`, `wprintw` and the rest of the `printw` family, `box`, `wborder`, `whline`, `wvline` |
| Inserting and deleting | `winsch`, `winsstr`, `winsnstr`, `wdelch`, `winsertln`, `wdeleteln`, `winsdelln` |
| Clearing | `werase`, `wclear`, `wclrtoeol`, `wclrtobot`, `clearok` |
| Reading the screen | `winch`, `winchnstr`, `winstr`, `winnstr` |
| Attributes | `wattrset`, `wattr_on`, `wattr_off`, `wattr_get`, `wattr_set`, `wchgat`, `termattrs` |
| Keys | `wgetch`, `wgetstr`, `wgetnstr`, `ungetch`, `flushinp`, `wscanw` and the rest of the `scanw` family, `keypad`, `nodelay`, `wtimeout`, `halfdelay`, `wgetdelay`, `set_escdelay`, `get_escdelay`, `keyname`, `unctrl`, `has_key`, `erasechar`, `killchar` |
| Modes | `initscr`, `endwin`, `isendwin`, `exit_curses`, `newterm`, `new_prescr`, `set_term`, `delscreen`, `cbreak`, `nocbreak`, `raw`, `noraw`, `echo`, `noecho`, `nl`, `nonl`, `def_prog_mode`, `reset_prog_mode`, `def_shell_mode`, `reset_shell_mode`, `savetty`, `resetty` |
| Windows | `newwin`, `subwin`, `derwin`, `dupwin`, `delwin`, `mvwin`, `mvderwin`, `overlay`, `overwrite`, `copywin`, `wgetparent`, `use_window`, `use_screen`, and the `get` macros such as `getmaxyx` and `getbegx` |
| Refreshing | `wrefresh`, `wnoutrefresh`, `doupdate`, `redrawwin`, `wredrawln`, `touchwin`, `touchline`, `wtouchln`, `untouchwin`, `is_linetouched`, `is_wintouched`, `wsyncup`, `wsyncdown`, `wcursyncup`, `syncok`, `mvcur` |
| Scrolling | `wscrl`, `scroll`, `wsetscrreg`, `wgetscrreg`, and `scrollok`, which accepts only `FALSE` |
| The terminal | `baudrate`, `beep`, `flash`, `curs_set`, `napms`, `delay_output`, `termname`, `longname`, `curses_version`, every `is_` query, and `has_ic` and `has_il`, which return `FALSE` |

The accepted calls are `idlok`, `idcok`, `immedok`, `leaveok`, `notimeout`, `meta`, `intrflush`,
`typeahead`, `qiflush`, `noqiflush`, `use_env`, `use_tioctl`, `filter`, `nofilter`,
`use_extended_names`, `curses_trace`, `trace` and `mouseinterval`, and `color_set` and `wcolor_set`
for color pair 0.
The `is_` queries report the settings these calls make.

The refused calls:
- Color.
  `has_colors` and `can_change_color` return `FALSE`, and `reset_color_pairs` does nothing.
  Every other color call except `color_set` and `wcolor_set` returns `ERR`.
  `COLORS`, `COLOR_PAIRS` and `COLOR_PAIR(n)` are 0.
- Pads.
  `newpad` and `subpad` return `NULL`, and `prefresh`, `pnoutrefresh` and `pechochar` return `ERR`.
- The mouse.
  `has_mouse`, `wenclose`, `mouse_trafo` and `wmouse_trafo` return `FALSE`, `mousemask` returns 0, and
  `getmouse` and `ungetmouse` return `ERR`.
- The screen's size.
  `resizeterm`, `resize_term` and `wresize` return `ERR`, `is_term_resized` returns `FALSE`, and `wgetch`
  never returns `KEY_RESIZE`.
- Soft labels.
  Every `slk_` call returns `ERR`, except `slk_label`, which returns `NULL`, and `slk_attr`, which returns 0.
- `ripoffline`, `putwin`, `scr_dump`, `scr_restore`, `scr_init` and `scr_set` return `ERR`, and `getwin`
  returns `NULL`.
- `define_key` and `keyok` return `ERR`, `key_defined` returns 0, and `keybound` returns `NULL`.
- `vidattr`, `vidputs`, `mcprint` and `use_legacy_coding` return `ERR`.
- `wbkgd` returns `OK` only for a plain blank or 0, `wbkgdset` does nothing, and `getbkgd` returns a
  plain blank.
- `set_tabsize` returns `OK` only for 8, the value of `TABSIZE`.

#### Where a call differs from ncurses
- `wscrl`, `scroll` and `scrl` scroll a window's scrolling region whether `scrollok` is set or not.
- A window's scrolling region and its `wtimeout` delay take one of 16 slots when the window first sets
  either one.
  With all 16 slots in use `wsetscrreg` returns `ERR`, and `wgetch` does not wait for a key in a window
  that calls `wtimeout`.
  A window that `delwin` frees keeps its slot until a new window takes the same memory.
- `mvwin` returns `ERR` for a subwindow, since a subwindow shows its parent's cells.
  `mvderwin` moves the subwindow's position on the screen along with its view of the parent.
- `ungetch` holds 2 keys.
- Half-delay mode ends at the first read after `nocbreak` or `raw`.
  `cbreak` does not end it.
- `def_shell_mode` called under `cbreak` or `raw` saves that mode as the settings that the mode calls
  start from.
  A later `nocbreak` then leaves `getchar` and `read` reading a char at a time, where ncurses reads a line.
- `is_linetouched` returns `FALSE` for a line outside the window, where ncurses returns `ERR`.
- `wchgat`, `whline` and `wvline` mark a line changed only where a cell changes.
- `keyname` puts `M-` before a key with the eighth bit set.
- `has_key` returns `TRUE` for the keys that `wgetch` returns under `keypad`, whatever the window.
- `flash` reverses the VT100's screen for 100 ms, and beeps on the Type 340.
- `curs_set` returns `ERR` on the VT100, and the cursor stays visible.
  On the Type 340 a visibility of 0 hides the cursor, and 1 or 2 shows it.
- `termname` returns `vt100` on the Type 340 as well.
- On the Type 340 a program calls `initscr` before `newterm`, since `initscr` gives the package its pool.
- On the Type 340 a wait by `wtimeout` or `halfdelay` does not draw a screen too large for the pool.
- The `ACS_` line-drawing names are plain chars, `+` for a corner or a tee and `-` and `|` for the lines,
  since the cell has no room for the VT100's line-drawing set.
  `acs_map` holds the same chars.
- A call that `<curses.h>` defines as a macro, such as `mvaddch`, `getbegx` or `bkgd`, has no function,
  so a program cannot take its address.

#### Terminfo

`<curses.h>` declares the same terminfo calls as ncurses' `<curses.h>`, `setupterm`, `tigetflag`, `tigetnum`,
`tigetstr`, `tparm`, `tiparm`, `tiparm_s`, `tiscan_s` and `putp`.
Each answers for the console's VT100, whatever the terminal name.
The `bsd` package's `<term.h>` has the rest of terminfo, see *UsingC1Packages.md*.

## Clocks and time

- `<time.h>`:
  - `time()` reads the ChronoLog clock, which gives the host's local time to the second.
  - `localtime()`, `gmtime()`, `mktime()`, `strftime()`, `asctime()`, `ctime()` and `difftime()` use it.
  - `clock()`, using the BBN clock, gives milliseconds since the program started, with
    `CLOCKS_PER_SEC` defined as 1000, and tracks the PDP-1's simulated time, halts included.
- `<pdp1/clock.h>`:
  - `clk_ms()` is the BBN clock's counter, 0 to 59999 ms, wrapping each minute
  - `clk_delay(ms)` waits
  - `clk_start(ms)` starts a countdown of up to 8191 ms
  - `clk_done()` is true when the countdown reaches 0

## Sequence breaks

`#pragma interrupt(f)` makes `void f(void)` the program's one sequence-break handler.
The handler must determine the break cause itself and must expect a break it doesn't directly handle.
    `<pdp1/sbs.h>` contains `sbs_on()`, `sbs_off()`, `sbs_clear()`, and `sbs_request()`.

c1 saves and restores the break state itself.
A function called both from the handler and from the main program is compiled twice so a break inside
one copy leaves the other's state intact.
Inside the handler c1 refuses:
 - console and device input and output
 - `signal`
 - `raise`
 - `setjmp`
 - a call through a function pointer
 - a function in an overlay
 - heap operations
 - library data the main program also uses
 - `sbs_clear()`, because the same break could then interrupt the handler

A `longjmp` in the handler stops the program with fault 9.
Declare `volatile` the variables the handler and the main program share.

Breaks are off when the program starts and are turned off at its end.
`sbs_off()` in the handler leaves breaks off after the handler returns.
`sbs_on()` later in the same handler cancels the `sbs_off()`.
In a program with a home bank, `sbs_on()` also writes words into bank 0, see *Sequence breaks in a home bank*.

### The 16-channel break system

The 16-channel break system, SBS16, has channels 0 to 15 and each channel can have a handler.
`#pragma sbs16` lets the program use SBS16 and `#pragma interrupt(f, n)` makes `void f(void)` the handler
for channel n.

This program counts the clock's 32 ms breaks on channel 3 and the breaks it requests on channel 0:
```c
#include <stdio.h>
#include <pdp1/clock.h>
#include <pdp1/sbs.h>

#pragma sbs16
#pragma interrupt(request, 0)
#pragma interrupt(tick, 3)

volatile int requests;
volatile int ticks;

void request(void)
{
    requests++;
}

void tick(void)
{
    ticks++;
}

int main(void)
{
    sbs_on();
    __asm("law 2403\n"         // cls, the 32 ms break on channel 3
          "iot 2032");
    clk_delay(1000);
    sbs_request_on(0);
    __asm("cla\n"              // cls, the clock's breaks off
          "iot 2032");
    sbs_off();
    printf("%d ticks, %d requests\n", ticks, requests);
    return 0;
}
```

`<pdp1/sbs.h>` has these calls for a channel:

| Call | What it does |
|---|---|
| `sbs_enable(n)` | Enables breaks on channel n |
| `sbs_disable(n)` | Disables breaks on channel n, a device's request on it is then lost |
| `sbs_request_on(n)` | Requests a forced break on channel n, even when the channel is disabled |
| `sbs_request()` | Requests a forced break on channel 0 |

The channel is a constant and it must have a handler.\
With `#pragma sbs16` every `#pragma interrupt` must give a channel.\
Without `#pragma sbs16` a channel is an error.\
One function can be the handler for several channels.

- When the program starts, c1 enables SBS16 in the emulator and enables each channel that has a handler.
  The program still calls `sbs_on()` to turn breaks on.
- When the program ends, c1 restores the SBS16 setting it found at the start.
- c1 uses the clock's IOT 2332 to turn SBS16 on and off, see `UsingTimesharingClock.md`.
  The emulator needs the clock device, `IOT_32.so`, dated 25-Dec-2026 or later.
  With an older `IOT_32.so` SBS16 stays off and this is not reported.
- Reloading `pidp1.config` while the program runs changes SBS16 to the setting in the file.
- Channel 0 has the highest priority.
  When several channels are waiting, the lowest channel number is serviced first.
- No channel can interrupt a running handler, not even a channel with a higher priority.
  A waiting break is taken when the handler returns.
- Everything c1 refuses inside a handler is refused in every channel's handler.
- A raw drum, microtape, or IBM 1301 transfer requests a break on the device's channel when the transfer ends.
  Breaks that arrive on other channels during the transfer are held.
- The file system's calls drop every waiting break, on all channels.

These devices use the following channels:

| Device | Channel |
|---|---|
| Type 340 display | 0 |
| microtape | 2, or `microtapesbs` in `pidp1.config` |
| drum | 5 |
| IBM 1301 disk | 2, or `ibm1301sbs` in `pidp1.config` |
| plotter | `plottersbs` in `pidp1.config`, off by default |

A program sets the clock's channels with the clock's `cls` IOT, as the example does.

#### When SBS16 is already on

A program without `#pragma sbs16` expects SBS16 to be off.
When SBS16 is on, a device's break on a channel that is not enabled is lost and nothing reports the loss.
A program that turns SBS16 on and does not turn it off leaves it on for the next program, even with
`sbs16=off` in `pidp1.config`.
A power cycle or a reload of `pidp1.config` restores the setting in the file.

To make a one-channel program work whatever the setting is, put one of these before `sbs_on()`:
```c
__asm("cla; iot 2332");     // turns SBS16 off, for breaks from every device
```
```c
__asm("cac; asc");          // leaves SBS16 on, for breaks on channel 0 only
```

## Signals, `setjmp` and `longjmp`

- `<signal.h>` has `signal()` and `raise()`, with Linux's numbers:
  - SIGHUP 1
  - SIGINT 2
  - SIGQUIT 3
  - SIGILL 4
  - SIGABRT 6
  - SIGFPE 8
  - SIGSEGV 11
  - SIGALRM 14
  - SIGTERM 15
  - SIGSTOP 19
  - SIGTSTP 20
- `SIGFPE` is raised by an integer division by zero and by each floating condition
- `SIGABRT` by `abort`
- `SIGINT` by ^C at a console read, or at a console write in a program that never calls `console_getc`
- `SIGHUP` by the console read or write that finds the DCS2 client has hung up.
  A lost client on a `dcs:PORT` stream raises no signal.
  A read gives 0 and a write `EPIPE`.
- `SIGALRM` by the alarm, at a wait
- `SIGQUIT` and `SIGTSTP` by ^\ and ^Z only in a program that turns on `VQUIT` and `VSUSP`, see
  *Character mode*.
  Otherwise those keys are data.
- any of them by `raise`.
  Nothing else raises `SIGILL`, `SIGSEGV`, `SIGTERM` or `SIGSTOP`, since there is no memory protection
  and no job control.
- `alarm(seconds)` in `<unistd.h>` sets the program's single alarm to occur that many seconds from
  now, or clears it when seconds is 0.
  It returns the seconds left of the alarm it replaces, rounded up, or 0.
  The BSD package's `setitimer` sets the same alarm for `ITIMER_REAL`, in milliseconds, with an interval.
- The alarm arrives only while the program waits, at a console read waiting for a key, `clk_delay`,
  curses' `napms` and `getch`, or the BSD package's `sleep`.
  An alarm that occurs while the program computes arrives at its next wait.
- The wait continues when the handler returns.
  A line being typed keeps its characters, and `clk_delay` still waits its full time.
- While a handler runs, an alarm that occurs waits until the handler returns.
- A handler that reads the console while a read waits takes characters from the line being typed.
- A handler is called with the signal's number, the signal set back to `SIG_DFL` first.
  When it returns, the operation gives the value it would give without one, e.g. 0 for an integer division,
  and `abort` still stops.
- A handler can use the library, `printf` and files included, and can leave by `longjmp` or `exit`.
  It cannot call `raise` or be in an overlay.
  A call through a function pointer in a handler's scope can reach the functions in the table the
  pointer is read from, when that table is `const` with a constant initializer.
  Otherwise the call can reach every function whose address the program takes and whose type matches
  the call's.
  None of those functions can be in an overlay.
- `signal(SIGSTOP, ...)` fails with `EINVAL`, since `SIGSTOP` cannot be caught or ignored.
- With no handler:
  - `SIGFPE` is fault 1 or the floating defaults above
  - `SIGINT` ends the program as `exit(130)`
  - `SIGHUP` ends the program as `exit(129)`.
    A program that continues after a hang-up sets `SIG_IGN`.
  - `SIGALRM` ends the program as `exit(142)`
  - `SIGILL`, `SIGSEGV`, `SIGTERM`, `SIGQUIT`, `SIGSTOP` or `SIGTSTP` is fault 8, a stop that CONTINUE
    does not resume.

`<setjmp.h>`'s `longjmp` works from any depth of calls, recursion and overlay calls included,
and out of a signal handler.

## Runtime errors

A runtime error prints `fault N at AAAAAA` on the console, the code and the octal address of the
failing instruction or call, and halts.
A program that links no console punches the message instead.
It closes the program's files and ports first, but runs no `atexit` function.
At the halt, AC holds the code N and IO holds `errno`, or 0 in a program that never uses `errno`.

| Code | Cause | Enabled by |
|---|---|---|
| 1 | an integer division by zero ||
| 2 | a full recursion stack | -stackcheck |
| 3 | a floating overflow | -fpcheck |
| 4 | a floating division by zero | -fpcheck |
| 5 | a floating conversion out of range | -fpcheck |
| 6 | abort, or a false assert ||
| 7 | a bad free or realloc | -heapcheck |
| 8 | a raise of SIGILL, SIGSEGV, SIGTERM, SIGQUIT, SIGSTOP or SIGTSTP with no handler ||
| 9 | a longjmp in a sequence-break handler ||

A false `assert` first prints `Assertion failed: EXPR, file F, line N`.

## am1 inside a function: `__asm`

`__asm("...")` inserts am1 lines into a function where it is used.
Outside a function it needs an address, see *am1 at a given address*.
Its argument is one string, or several across multiple lines which C joins into one.
If you use concatenated strings, be sure to end each am1 statement with a `;` or a `\n`.

This example reads the emulator's microsecond clock, IOT 2232, an extension for timing, not a real PDP-1
device, before and after code for timing:
```
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
static unsigned int a, b;
static int i;

    __asm("iot 2232; dac %a");      // the clock's low 18 bits
    // the code to time
    for( i = 0; i < 100; ++i )
    {
        i += 3;
    }
    __asm("iot 2232; dac %b");
    printf("Time %u microseconds\n", b - a);
    exit(0);
}
```

### What a block holds

Each statement is one PDP-1 word, an instruction like `lac %n` or `iot 32` or a
number like `732132`, with an optional label before it, `again, idx %k`,
and an optional `//` comment after it.
A statement ends at a `\n` or, as in am1, at a `;`, so `"cla; iot 32; dio %ms"` is three words.
A `;` inside the `//` comment is part of the comment.

A constant in brackets, `[0720000]`, counts as one word.

Refused, with a message naming the line of the block:
- an am1 directive, `text`, `table`, `ascii`, `local`, etc.
- a `%%` directive such as `%%ovcall`
- an origin, `0100/`
- a `#` line

c1 counts each bank's words one by one, and a statement that creates more than one word or none would
make the count wrong.

### Accessing C's variables

Use `%` before the name of any variable in scope, a local, a parameter, a static, a global.
c1 renames it to its generated am1 label, e.g., `lac %j`.\
`%%` is an escaped `%`, as in `[4 %% 3]`, am1 `[4 % 3]`.

- An array's name is its first element; `%arr+2` is the word two after it.
- A `long`, `float` or `double` is its first word, the high one; `%big+1` is the next.
- A `char` variable has a word of its own, the value in its low nine bits; store only a value that
  fits.
- A function's name is not allowed.
  A block cannot call C.
- Nor is an `enum` constant or a `typedef` name.

Never copy a label from the `.am1` listing into a block in place of `%name`.
The listing's labels show the C names so that it can be read,
but the number in them changes when anything before it does, and c1 lets two
variables that are never in use at the same time share one word.
c1 knows a block uses a variable only from its `%name`, a label written by hand can and probably will
be wrong.

### The bank

An instruction holds a 12-bit address so a variable a block names must be in the bank of
the block's function.
c1 generally puts a variable in the bank of the first function whose block uses it, space allowing.
When it cannot, the `__asm` line is refused naming the variable.
`#pragma bank` can put the function and the variable in the same bank.

### Labels

A block's labels are private to it, c1 wraps them in am1 `local` blocks.
Two blocks can use the same label.
Code in a block jumps only to its own labels and leaves by its last line.

### AC and IO

They hold nothing for the block when it starts and nothing for C when it ends.
The block loads what it needs through `%name` references
and saves a value for C stored in a variable, as `dac %a` does above.

### What c1 leaves to you

c1 adds nothing after a block and at every optimization level it keeps each
of its lines, in order, as written.
Two things follow from this and the block must handle both:

- **The overflow flag.**
  It is clear when a block starts and c1 expects it to be clear when the block ends.
  A block that might set it via an `add`, `sub`, a `jsp`, etc. must clear it before it ends.\
  `szo i spa sma`, a skip that never skips and only clears the flag, is an easy one-instruction way to do so.\
  Loads, stores, the logical instructions, shifts and rotates, `law`, `idx`, `isp`, `mul`, `div` and
  the IOTs never set the flag.
  ```
  __asm("lac %n; add %step; dac %n     // could overflow\n"
        "szo i spa sma                 // so clear the flag");
  ```
- **A skip at the end.**
  A skip on a block's last line such as `sza`, an IOT that skips, or a `div`
  skips over the next word, whatever it is.
  This will cause the next c1 generated instruction to be skipped.\
  Put the skip and the word it skips in the same block:
  ```
  int on;

  __asm("cla; szs 60; law 1; dac %on");    // szs 60 skips if switch 6 is off
  if (on) { ... }
  ```

### A counted loop around a block

At every level above `-O0` c1 counts a loop with one `isp` when the loop runs a number of times known at
compile time and nothing in the loop reads the counter.
A loop that contains an `__asm` block is counted the same way:
```
int i;

for( i = 1; i <= 100; i++ )
{
    __asm("idx %y");
}
```
The loop keeps its longer count and compare when any of these is true:
- A block in the loop names the counter, as `%i`.
- The counter's address is taken anywhere in the function, by `&i` in C or by `law %i` or `[%i]` in a block.
- The loop has a `break`.
- The counter is `static`, `volatile`, or not an `int`.
- The block is the last statement in the loop and its last line can skip.
  c1 treats every IOT, `jsp`, `jda`, `div` and `xct` as a line that can skip, along with the skip instructions.
  A number, and a jump past a label such as `jmp .+2`, are treated the same way.
  The operate instructions, such as `cla`, `stf` and `clf`, never skip.

A block that ends with an IOT and does not skip can end with a `nop` instead, or with the `dac` that stores
the result.
The loop is then counted:
```
__asm("iot 2232; dac %t");
```
The counter's variable is not updated while a counted loop runs, and has the correct final value
after the loop if the program uses it there.

### Routines in an am1 file

A routine that needs labels, tables, constants, or text goes in an am1 file given on c1's command line.
A block calls the routine by its bare name.
```
c1 prog.c times3.am1
```
In *prog.c*:
```
int triple(int n)
{
int v;

    __asm("lio %n; jsp times3; dac %v; szo i spa sma");
    return v;
}
```
In *times3.am1*:
```
// IO times 3, returned in AC.
times3, dap t3x
    dio t3t
    lac t3t
    add t3t
    add t3t
t3x, jmp .
t3t, 0
```

c1 takes any argument ending in `.am1` as an am1 file, in any position.
The program's name comes from the first `.c` file.
The output *prog.am1* must not be one of the am1 files or a file one of them includes.
All the am1 files on the command line form one unit, in command-line order, so a routine in one file
can call a routine in another by its bare name.
c1 reads each file with an am1 `#include` and ends it with `#uninclude`.
A file's `#include` lines find their files in the file's directory, and the file's `#define`s do not
reach the rest of the program.

### The names a block can use

A block can name the unit's global labels.
A file's `local` labels and its `#define`s belong to the file.
A block that names one of them gets am1's message that the symbol has no defined value.
A name that matches no label is left to am1 in the same way.
A C variable with the name of a routine does not clash with the routine, since `%times3` names the
variable and `times3` names the routine.

### What a file cannot contain

c1 places the unit's words itself, so an am1 file cannot have:
- an origin, `0100/`
- `bank`
- `start`
- a `%%` directive such as `%%ovcall`
- a global label that starts the way c1's labels start, with `c_`, `__`, `S` and a digit, or `F` and a
  digit

c1 refuses each with a message naming the line of the file.

### The am1 file's bank

An address in an instruction is 12 bits so a block calls the unit only from the unit's bank.
c1 puts the unit in the bank of the first function it places whose block names one of the unit's labels.
c1 puts every other function whose block names one of the unit's labels in the same bank
when that bank has space.
In a program with overlays made by c1, a function that names the unit stays resident when the function's
window is in another bank, see *Overlays*.
c1 refuses a block in any other bank that names the unit.
`#pragma bank` on the calling functions puts them in the unit's bank.
c1 places a unit that no block names, with a warning.
`-map` lists the unit and its words in its bank's entry.

### Writing a routine

The rules for a block apply to the call.
- A block enters the routine with `jsp` from the routine's bank, so the routine stores the return
  address from AC by `dap` and returns through it, as `times3` does.
- AC and IO hold nothing for C across the block.
  Pass the argument in IO or a variable, and store the result in a variable.
- A routine that can set the overflow flag leaves the block to clear the flag with `szo i spa sma`.
- A routine cannot call C.
- A routine named from a sequence break handler and from the main program has one copy of its words.
  A break that interrupts the routine and calls the routine again overwrites its return word and its
  temporaries.
  c1 warns at the break handler's block.

### am1 at a given address

`#pragma address(bank, address)` puts an `__asm` that is outside a function at a fixed address.
Use it for a second start address, for code the program copies to another bank, or for code another program
expects at a known place.

This program in home bank 2 has a second start address, 070:
```c
#pragma homebank(2)

int mode = 1;

#pragma address(2, 070)
__asm("lac [2]\n"
      "dac %mode\n"
      "jmp 0100");
```
A start at 070 sets `mode` to 2 and continues at 0100, where the program starts as usual, and `main` tests `mode`.
Give the variable an initial value other than 0.
The start-up code sets every other static to 0, but leaves an initialized one as-is unless the program is built
with `-restartable`.
`mode` keeps the 2 until `main` sets it back to 1.

The pragma is on a line of its own, and the `__asm` is the next thing in the file.
The bank is 0 to 15 and the address is 0 to 07777, each written as any C number.
The block is part of the rim tape and stays in the program even when nothing in C uses it.

**What the block holds.**\
The rules in *am1 inside a function* apply, with these differences.
- A constant in brackets becomes a word right after the block's last statement.
  The block is then complete in itself, the program can copy all of it to another bank.
  `-map` gives the number of words.
- `.` cannot be used inside the brackets, and one constant cannot refer to another.
- A `%name` is a variable defined earlier in the file, outside a function.
  c1 puts the variable in the block's bank.
  If `#pragma bank` puts it in another bank, c1 refuses the block.
- A block can call a routine of an am1 file, and c1 then puts the am1 files in the block's bank.
- A block cannot name a C function.
  To start the program again, set a variable that `main` tests and jump to 0100, as the example does.

**Where it can go.**\
A block can use any words the program does not need.
c1 puts everything else around it.
- In the bank the program starts in, the program's words fill the bank from 0100 up, so put the block near the
  top, below 07751, or below 0100.
  The words above the block are not used for anything else, so a block in the middle leaves less space for the
  program, its stack and its heap.
- In any other bank c1 uses the largest free part of the bank, so put the block at one end.

c1 refuses a block that is
- in a bank the program cannot use
- past the end of its bank
- over the program's words in the bank it starts in.
  The message gives the address where those words end.
- on the read-in loader's area, 07751 to 07774 of the bank the program starts in
- on words 0 to 3 of bank 0 when the program has a sequence-break handler, or with `#pragma sbs16` on words 4n
  to 4n + 3 for each channel n that has a handler
- on the words from 07751 of bank 0 that a home bank's breaks use, see *Sequence breaks in a home bank*
- in an overlay window declared by `#pragma window`
- on another block
- in a package's file

**Using it from C.**\
C accesses the words by their full address, the bank times 010000 plus the address in the bank.
This copies a routine from bank 1 to the same place in bank 0:
```c
#pragma address(1, 07700)
__asm("dap back\n"
      "iot 32\n"
      "back, jmp .");

void copyRoutine(void)
{
int i;

    for( i = 0; i < 3; i++ )
    {
        ((unsigned *)07700)[i] = ((unsigned *)017700)[i];
    }
}
```
The addresses in the routine are the 12-bit ones of the location it is assembled at,
so copy it to the same place in the other bank, the PDP-1 does not have relative addressing so
code is not position-independent.

## Optimization

The optimizer works on the program as a whole, library code included.
None of its changes alters what a correct program does.
Minus zero remains and a `volatile` access is never removed, merged or moved.

Each level, with what it adds:
- **The default** makes only changes that cost neither time nor words.
  Most of the list below is done by the default.
- **-O** adds changes that buy time with words.
- **-Os** adds changes that save words at some cost in time.
- **-O0** makes no optimizations at all.
  The program will likely be bigger and slower.

What is done, by kind:\
**Clean-up of the generated code**, every level above `-O0`:
- *Register tracking.*\
  c1 knows what AC, IO, and each word hold and deletes a load of a value already
  in a register or a store of a value the word already holds.
- *Constants.*\
  A constant is loaded by the shortest instruction, e.g. `cla` or `law`.
- *Skips and jumps.*
  - A skip over a jump is turned into the opposite skip
  - a jump to a jump goes directly to the end of the chain
  - a jump to the next word is deleted
  - code nothing reaches is removed
- *Combined compares.*\
  A compare and the skip that tests it are reduced where one skip can do both.

**Values**

- *Constant and copy propagation.*\
  A variable known to hold a constant or a copy of another variable is replaced by it.
- *Dead code.*\
  A computation whose result is never used is deleted.
- *Common subexpressions.*\
  A value computed twice is computed once and kept,
  - at the default optimization only where every path gains
  - under `-O` where it saves time
  - under `-Os` where it saves words.
- *Range facts.*\
  c1 tracks the range of each value and drops any code a range makes meaningless:
  - minus-zero corrections
  - overflow-flag clears after `+` and `-`
  - compare's overflow fix-up
  - the long form of an `unsigned` operation
  - a test whose outcome is known
- *A minus zero per variable.*\
  Whether a static can hold -0 is judged by its stores, so most never
  need the correction.
- *Calls that never return.*\
  Code after a call of `exit`, `abort`, or a function that always ends in one
  is known not to be reached and is removed.

**Loops**

- *Induction variables.*\
  A counter and the addresses stepped with it are rewritten so the loop steps a
  pointer, ends on an `isp` count or a single compare, and enters at its body's top.
  A loop that contains an `__asm` block gets only the `isp` count, see *am1 inside a function*.
- *Invariant code.*\
  A computation or a load through a pointer that does not change in the loop is
  moved before it.
- *An outer counter keeps its range* across an inner loop that does not touch it.
- *The default's one trade.*\
  A loop rewrite costing at most 2 words is done when it cuts the loop's
  time by at least 10%.
- `-O` does every rewrite that saves time, `-Os` every one that saves words.
- *Unrolling*, `-O` only:\
  a small innermost loop of a known count has its body copied two or four times.

**Calls and frames**

- *Tail calls.*\
  A call that ends a function jumps to its callee, which returns directly to the caller's caller.
  A recursive function's tail call to itself becomes a loop and needs no stack.
- *Inlining.*\
  A function called from one place and a callee no larger than the call it replaces is
  written in place of the call.
  A function declared `inline` of 64 words or fewer is inlined.
- *Call summaries.*\
  c1 knows what each function writes, so what a caller knows about a word the callee does not write
  survives the call.
  A parameter every caller passes as the same constant or a result that is always the same constant
  becomes that constant.
- *The first argument in AC.*\
  A function's first argument is passed in AC where that saves a store.
- *Frame sharing.*\
  Locals of functions that are never active at the same time share words so a program
  needs far fewer words for its locals.
  Around a recursive call only the words still live are saved.
- *IO parking.*\
  A short-lived temporary is kept in the IO register instead of a word.
- *The runtime in reach.*\
  In a program over several banks, the functions that call the runtime most
  are placed in bank 0's free space along with the functions that also gain with them so those calls are direct.
- *`printf` split.*\
  A `printf`, `sprintf` or `fprintf` with a literal format is compiled into direct
  calls of the formatter's necessary pieces so only the conversions used are linked.
  Done with `-O` always, at the default and `-Os` when the program does not grow.

**Arithmetic**

- *Division by a constant.*
  - `/` and `%` by a power of two become shifts or masks.
  - `/` by another constant becomes a multiply when that is no more words, under `-O`, wherever it is faster.
  - a `/` and a `%` of the same operands share one `div`, and a `long`'s `/` and `%` one call.
  - A `long` `*` by a power of two becomes a shift.
  - A `long` `%` by a power of two is inlined.
- *Shifts by a variable count* are a tight `isp` loop with the value in IO.
- *Adding 1.*\
  `x = x + 1` and `x += 1` are the same single `idx` as `++x` when x is an `int` or a pointer to a type
  of one word.
- *Storing part of a word.*\
  A bit-field in the low 12 bits of a word is stored by one `dap` and a bit-field in the high 6 bits by
  a `dip`.
  The same stores written with masks are also a `dap` or a `dip` when the variables are `unsigned` or
  `__word`:
  ```
  unsigned w, adr, op;

  w = (w & 0770000) | (adr & 07777);      // dap
  w = (w & 07777) | (op << 12);           // rotates op, then dip
  ```
- *Rotates of 10 to 17 places* are done as one shorter rotate in the other direction.
- *Small rewrites.*\
  An `add`'s operands are swapped to save a store, two constant `and`s become one, a
  word's two halves stored as 0 become one `dzm`, etc.
- *Floating point.*\
  A `float` is rounded once rather than twice, and a test of a floating value against
  zero or its sign checks its words directly without calling the floating point package.

**Chars**

- *Constant byte addresses.*\
  A char at an address known when compiling such as a constant index or a struct member is
  accessed by its word and half with no runtime call.
- *A char loaded again* is taken from AC, a word, or with `-O` a temporary, instead of being fetched
  again.
- *Inline byte access*, `-O` only.\
  Every char load and store is written inline instead of a call and a
  byte address is split into word and half once for its uses.

**Space**, every level above `-O0` unless noted:
- *String sharing.*\
  A string literal that ends another or is the same as another shares its words.
- *Tail merging.*\
  Paths that end alike keep one copy of their common end where no path gains a jump.
- *Procedural abstraction*, `-Os` only:\
  A sequence of instructions repeated in a bank's functions is made one routine that each copy calls.

The `.am1` file shows the result, each C line as a comment above its code, and is where to see
what a change to the source did.
