# Using **a60**, the ALGOL 60 compiler for the PDP-1

This document describes the **a60** ALGOL 60 compiler and how to use it.
It is not a guide to ALGOL.
It covers how a program is written and compiled, what a60 adds to the language, and how a program uses the
emulated devices.

This is version 1.6 and covers a60 v1.6\
It is updated as needed, it is valid for later a60 versions.\
Edit date 30-Dec-2026

## What is **a60**?

An ALGOL 60 cross compiler for the PDP-1.
It runs under Linux, compiles an ALGOL program into C, then runs **c1** on it to make a loadable rim image
that loads and runs on the PDP-1.
It can also compile a program that runs on Linux to debug a program before it is run on the PDP-1 or to use ALGOL for
a Linux program that needs more memory than a PDP-1 has.

It compiles all of the language of the Modified Report on the Algorithmic Language ALGOL 60 of 1976,
with parameters by name, recursion, arrays whose size is found as the program runs, `own` variables, switches, and
labels and procedures as parameters.

It also has:
- READ and WRITE with formats, after Burroughs Extended ALGOL.
- Files on the typewriter, telnet lines, paper tape, the line printer, the drum, microtape, the IBM 1301 disk and the
  Linux host.
- Procedures for the Type 30 and Type 340 displays, the light pen, the plotter, the clocks, and the switches.
- Slices of a word's bits, text definitions, `while`, `case` and other statements from Burroughs.
- `long real`, with about 10 digits.
- am1 assembler inside a procedure, C procedures, and interrupt procedures.

## What it needs

To build **a60**, gcc and make.\
To compile a program for the pidp-1, **c1**  and **am1**.\
a60 runs both from the search path.\
For a program that runs on Linux, only gcc is needed.

Programs compiled for the pidp-1 need what c1 requires, see *UsingC1.md*.

## Building **a60**

In the *Tools/A60* directory:

```
make
```

This makes **a60**.
`make install` also puts it in the *bin* directory with the other tools.
a60 uses the library (`Lib/`) and the device files (`Include/`) in the directory it was built from.
Build it again after moving that directory.

- `make C1=path` and `make AM1=path` explicitly locate **c1** and **am1**.
- `make GCC=path` similarly locates the gcc that `-linux` and `-native` use, only needed if gcc
  is not in the search path.
- `make AM1INCLUDE=path` locates the root of am1's includes.
- `make -f <this dir>/Makefile SRCDIR=<this dir>` when run in another directory builds there and leaves the source
  directory clean.

## A first program

```algol
begin
comment hello.a60 - the first program;
outstring(1, "hello, world`NL'")
end
```

```
a60 hello.a60
```

This creates *hello.c*, *hello.am1* and *hello.rim* in the current directory.
Load *hello.rim* like any other tape, with *pdp1central*, *fastload*, or the reader.
With sense switch 6 on, the output appears on the typewriter.
With the switch off, the program waits for a telnet connection on port 2030.

A program that needs drum overlays also has a *.ovl* file.
*pdp1central*, *fastload* and *ad1* load it with the tape.

The *Samples* directory has more programs.

## Usage

```
a60 [-o prog] [-S] [-check] [-marked] [-strict] [-stack n] [-callstack n]
    [-channel n=device] [-buffered] [-timing] [-wait] [-linux | -native] [-v] [-w]
    [-I dir] [-O0 | -O | -Os] [-console auto|punch|tty|dcs] [-banks n] [-homebank n]
    [-map] [-size] [-fsyntax-only] [-dump-symbols] [-dump-tree] [-dump-calls]
    file.a60 [file.c ...] [file.am1 ...]
a60 -where address prog
```

One *.a60* file is the program.
It can include others, see *Included files*.
A `.c` or `.am1` file is given to c1 with the program.
A file named `-` is the standard input, and needs `-o`.

- **-o prog** names the output.
  Without it, the output is named after the program's file.
  a60 replaces *prog.c* only if a60 wrote it.
- **-S** stops after writing *prog.c*.
- **-check** tests every subscript, that each function was given a value, the space for recursion, and
  overflow in `real` arithmetic.
  Subscripts take about twice the time.
- **-marked** reads a program whose keywords are in quotes, see *Marked keywords*.
- **-strict** refuses everything that is not in the Modified Report.
- **-stack n** sets the words for recursion and for arrays of computed size.
  It is 4096 unless given, see *Memory*.
- **-callstack n** sets the words of c1's recursion stack, see *Memory*.
- **-channel n=device** puts a channel of the in and out procedures on a device, see *Putting a channel on a device*.
- **-buffered** buffers what the program writes to files on the Linux host, see *Buffered host files*.
- **-timing** prints the program's execution time when it ends, see *Timing a program*.
- **-wait** makes a program that uses the console print `Waiting...`, and wait for a return before it starts.
- **-linux** makes a program that runs on Linux, see *Programs for Linux*.
- **-native** does the same without the PDP-1's limits on memory, see *Programs that are only for Linux*.
- **-I dir** adds a directory to search for included files.
  It is also given to c1.
- **-w** leaves out warnings.
- **-v** prints the version.
- **-h** prints a summary of the options.
- **-fsyntax-only** reports every error that a60 can find in the program, and writes nothing.
- **-dump-symbols**, **-dump-tree** and **-dump-calls** print what a60 read, and where it keeps each variable.
  a60 does not compile the program when one of these options is given, it only reports and exits.
- **-where address prog** prints the source line of an address, see *Finding the line of an address*.
- **-O0**, **-O**, **-Os**, **-console**, **-banks**, **-homebank**, **-map** and **-size** are c1's, see *UsingC1.md*.

The exit status is 0, 1 when the program has errors, or 2 when the command is wrong or a file cannot be read.

a60 reports every error that it finds, as `file:line: error: text`.

The environment variables `A60_LIB`, `A60_INCLUDE`, `A60_C1` and `A60_GCC` override the locations built into a60.
`C1_AM1` and `C1_AM1INCLUDE` override am1's, as they do for c1.

## Writing a program

### Symbols

A file is ASCII or UTF-8.
Each row has the ways to write one symbol of the Report.

| The Report | Written |
|---|---|
| `×` | `*` or `×` |
| `÷` | `div`, `%` or `÷` |
| `↑` | `^`, `**` or `↑` |
| `≤` `≥` `≠` | `<=` `>=` `!=`, or `leq` `geq` `neq`, or the signs |
| `¬` | `not`, `!` or `¬` |
| `∧` | `and`, `/\` or `∧` |
| `∨` | `or`, `\|`, `\/` or `∨` |
| `⊃` | `imp`, `->` or `⊃` |
| `≡` | `eqv`, `==` or `≡` |
| `⏨` | `1.5e3`, `1.5E3` or `1.5⏨3` |
| `go to` | `go to` or `goto` |

- Keywords are reserved and can be in either case.
- Names keep their case, so `n` and `N` are two names.
  A name can have any length.
- `@177` is an octal integer.
- An exponent with no number before it is written `1e-4` or `⏨-4`, since `e-4` is a subtraction.
- `&` is not `and`.
  It joins bits, see *Slices*.

### Strings

A string is `"text"`, or `` `text' `` with other strings inside it.
A string ends on the line where it begins.
Strings next to each other are one string.

A backslash has no meaning.
These stand for one character each:

| Written | The character |
|---|---|
| `` `NL' `` | a new line |
| `` `TAB' `` | a tab |
| `` `FF' `` | a form feed |
| `` `BEL' `` | the bell |
| `` `042' `` | the character with that octal code, here a quotation mark |

### Comments

`comment` and text up to a `;` can follow a `;` or a `begin`, or begin the file.
Text after an `end` is also a comment, up to the next `end`, `else` or `;`.
In the statement of a `do`, an `until` also ends the comment.

A missing `;` after an `end` therefore hides the next statement.
a60 warns when the text after an `end` looks like a statement.

### Marked keywords

With `-marked`, every keyword is in quotes, as many published programs have them.

```
'begin' 'integer' i; i := 1; outinteger(1, i) 'end'
```

Every other word is a name, and blanks mean nothing outside of strings.
`'10'` is the `⏨`.
A string is written `"text"`.

## The types

| Type | Words | Range |
|---|---|---|
| `integer` | 1 | -131071 to 131071 |
| `Boolean` | 1 | `true` or `false` |
| `real` | 2 | about 7 digits, 8.64e-78 to 5.79e76 |
| `long real` | 3 | about 10 digits |

- An `integer` that overflows wraps around, with no message.
- A `real` assigned to an `integer` is rounded.
- An operation with a `long real` is `long real`, and a standard function of a `long real` gives a `long real`.
- `real` arithmetic is done in software, and is slow.
  A multiplication and an addition take about 5 milliseconds.
  Use an `integer` wherever one is enough.

## Where the Report leaves a choice

- Labels are names, not numbers.
- Every parameter needs a specification.
- A `for` variable is not subscripted.
- An `own` array has constant bounds, and is 0 at the start.
- A switch index out of range stops the program with an error message.
- The right operand of `and`, `or` and `imp` is skipped when the left one decides the result and the right one has no side
  effect.
- The order in which the operands of an expression are found is not defined.
  A program that depends on the order must use assignments to set the order.

## The standard procedures

These are the Report's:

| Procedures | What they do |
|---|---|
| `abs(x)`, `iabs(i)`, `sign(x)`, `entier(x)` | Return the absolute value, of a real or an integer, the sign, and the largest integer not above `x` |
| `sqrt`, `sin`, `cos`, `arctan`, `ln`, `exp` | Return the function of a number |
| `inchar(c, s, i)`, `outchar(c, s, i)` | Move one character, as its place in the string `s` |
| `length(s)`, `outstring(c, s)` | Returns a string's length, and writes a string |
| `ininteger(c, i)`, `outinteger(c, i)` | Move an integer |
| `inreal(c, x)`, `outreal(c, x)` | Move a real |
| `outterminator(c)` | Writes what ends a number, a blank |
| `maxint`, `maxreal`, `minreal`, `epsilon` | Return the limits of the arithmetic |
| `stop` | Ends the program |
| `fault(s, x)` | Prints the string and the number, and ends the program |

`c` is a channel.
Channels 0 and 1 are the console.
`channel(n, f)` gives the file `f` the number `n`, so that these procedures can use any text file.
The `-channel` option does the same without a change to the program.

These are added:

| Procedures | What they do |
|---|---|
| `max(a, b, ...)`, `min(a, b, ...)` | Return the largest and the smallest of two or more numbers |
| `land(i, j)`, `lor(i, j)`, `lxor(i, j)`, `lnot(i)` | Return the and, or, exclusive or, and complement of all 18 bits |

A program that declares a procedure with one of these names uses the one it declared.

### Putting a channel on a device

`-channel n=device` gives channel `n` to a device when the program is compiled.
A program that uses only what the Report has can then read a file and print on the line printer, with no change to it.

```
a60 -channel 0=ufs:data.txt -channel 1=lpt prog.a60
```

The effect is that of these lines at the start of the program:

```
file f "lpt";
channel(1, f);
```

- `n` is from 0 to 131071.
- The device is named as in a file declaration, see *Files*.
  A name with no device is a file of the Linux host.
- c1's options for the device follow a comma, as in `-channel 2=dcs:2031,noecho`.
- `-channel 5=console` lets a program that uses channel 5 use the console.
- The option can be given more than once, each time with another channel and another device.
  To use the typewriter or a telnet line for both channel 0 and channel 1, use `-console tty` or `-console dcs`.
- The option affects the procedures from `inchar` to `outterminator`.
  READ and WRITE name their file and are not affected.
- The first use of the channel opens the device.
  When the device cannot be opened, the program stops with `fault: cannot open` and the line.
- A channel can be read and written.
  `tty` and `dcs` do both simultaneously.
  Any other device is closed and opened again when the program changes from one to the other.
  A host file that is written and then read is read from its beginning, and one that is read and then written loses
  what it had.
- `channel(n, f)` in the program takes the number from the option's device.
  When the block of `f` ends, channel 0 or 1 is the console again, not the option's device.
- Error messages and the time that `-timing` prints still go to the console.
- Each open device counts as one of the five files that can be open.
- A drum, microtape or disk needs a file name, as in `drum:24-31:name`.

## The added statements and expressions

The words that a60 adds are keywords only where a statement or an expression can use them.
A program that uses one of these words as a name still compiles.
A procedure named `not`, `asm` or `forward` must be declared before its first use.

```algol
begin
integer i, j, big;
integer array a[1:3], grid[1:2, 1:3];

comment gives an array, or a row of one, its values;
fill a[*] with 10, 20, 30;
fill grid[2, *] with 1, 2, 3;

comment tests before the statement, and after it;
i := 0;
while i < 3 do i := i + 1;
do i := i - 1 until i = 0;

comment does one statement of the row, counted from 0;
case i + 1 of
begin
    outstring(1, "zero");
    outstring(1, "one");
    outstring(1, "two")
end;

comment an assignment in parentheses is an expression;
j := (i := 7) + 1;

comment the remainder of div, with the sign of the left operand;
big := max(a[1], j mod 5, grid[2, 3]);
outinteger(1, big)
end
```

A `case` with an index out of range stops the program with an error message.
The statement of a `while` or a `do` can be empty, e.g. `do until clockdone`.

A string can be selected by an `if`, e.g. `outstring(1, if i = 1 then "day" else "days")`, and can be in parentheses.

### Slices

`w.[first:count]` is `count` bits of an integer, the leftmost of them bit `first`.
**Bit 17 is the leftmost bit of the word and bit 0 is the rightmost.**
This is the reverse of the PDP-1 manuals.
Both numbers are constants.

`a & b[to:from:count]` is `a` with `count` bits, beginning at bit `to`, taken from bit `from` of `b`.

```algol
begin
integer w, v;
w := @123456;
outinteger(1, w.[17:6]);
w.[5:6] := @77;
v := 0 & w[5:17:6];
outinteger(1, v)
end
```

This prints 10 twice.
The first is the left 6 bits, 12 in octal.

### Definitions

`define name = text #` puts the text in the program wherever the name is used in its block following the definition.
A use of the name before the definition in the body of a procedure is an error.
A definition can have parameters in parentheses or brackets.

```algol
begin
define size = 10 #,
    forever = while true do #,
    twice(v) = (v + v) #,
    opcode = [17:5] #;
integer array table[1:size];
integer i, word;
i := 0;
word := @200100;
forever
begin
    i := i + 1;
    if i > size then goto done;
    table[i] := twice(i)
end;
done:
outinteger(1, table[size]);
outinteger(1, word.opcode)
end
```

### Included files

`include "name";` stands among the declarations of a block and reads more declarations from a file.
The file holds only declarations.
a60 looks for the file next to the one that includes it, then in each `-I` directory, then among the
device files.
A name with no suffix gets `.a60`.

## READ and WRITE

A WRITE is `write(file, how, list)`, and a READ is `read(file, how, list)`.
The file `console` is always there.

| `how` | Meaning |
|---|---|
| `/` | free field |
| the name of a format | the layout that the format gives |
| `*` | complete words, for a file of records |

`write(f)` writes an empty line, and `read(f)` passes over a line.
`write(f, format)` writes the text of a format that needs no list.

Each WRITE writes a line, and each READ starts on a new line.
A READ passes over what the last one left of its line.

### Lists

A list has expressions and `for` clauses.
A group under one `for` is in brackets.
`list` declares a list with a name.

```algol
begin
integer i, n;
integer array x, y[1:10];
list pairs(for i := 1 step 1 until n do [x[i], y[i]]);
n := 3;
for i := 1 step 1 until n do
begin
    x[i] := i;
    y[i] := i * i
end;
write(console, /, n, pairs);
write(console, /, for i := n step -1 until 1 do x[i])
end
```

The list is evaluated as the values move, so `read(f, /, n, for i := 1 step 1 until n do x[i])` uses the `n` it just
read.

### Free field

A WRITE writes each value in full, followed by a comma and a blank.

In what a READ reads:
- A blank or a comma ends a number.
- Two commas leave the variable between them unchanged.
- `/` passes over the rest of the line.
- `*` ends the READ, and leaves the rest of the list unchanged.
- `%` begins an octal number.
- `true`, `false`, 1 and 0 are Boolean values.
- A string in quotation marks fills integers with two characters each.
- The list continues over as many lines as it needs.

### Formats

`format` declares one or more formats.

```algol
begin
format heading("item   price  in stock"),
    row(I4, F8.2, X2, L5),
    many(5(I3, ","));
integer i;
write(console, heading);
write(console, row, 12, 3.5, true);
write(console, many, for i := 1 step 1 until 10 do i)
end
```

| Phrase | The field |
|---|---|
| `Iw` | an integer, in `w` columns |
| `Fw.d` | a real with `d` digits after the point |
| `Ew.d` | a real with an exponent |
| `Rw.d` | a real, as `F` when it fits and otherwise as `E` |
| `Lw` | a Boolean, `TRUE` or `FALSE` |
| `Aw` | the characters of an integer, which holds two |
| `Ow` | an integer in octal |
| `Xw` | `w` blanks |
| `"text"` | the text |
| `/` | a new line |

- A number before a phrase or a group in parentheses repeats it.
- `*` in place of a number takes the number from the list.
- A value too wide for its field fills the field with asterisks.
- A list longer than its format starts the format again on a new line.

### Labels for the end of a file and for errors

`[ended : failed]` after a READ or a WRITE names two labels.
The program goes to the first at the end of the file, and to the second for bad data or a device that fails.
Either one can be left out.
Without a label, the program stops with an error message.

```algol
begin
integer n, total;
total := 0;
again:
outstring(1, "A number, or 0 to end: ");
read(console, /, n) [done : bad];
if n = 0 then goto done;
total := total + n;
goto again;
bad:
outstring(1, "That is not a number.`NL'");
goto again;
done:
write(console, /, total)
end
```

### Spacing

A word in brackets after the file of a WRITE changes the spacing after the line.

| Written | What follows the line |
|---|---|
| `write(f [no], ...)` | nothing, so that a prompt waits on its line, or the printer prints over the line |
| `write(f [dbl], ...)` | two new lines |
| `write(f [page], ...)` | a new page, on the printer only |
| `write(f [n], ...)` | the printer's spacing format `n`, 0 to 7, on the printer only |

## Files

A file is declared with the name of its device, in the form that c1 uses.
*UsingC1.md* describes the names under *The devices as files*.

```algol
begin
file out paper "lpt";
file notes "ufs:notes.txt";
file scratch "drum:24-31" [256];
integer i;
integer array block[1:256];

for i := 1 step 1 until 256 do block[i] := i;
write(scratch [3], 256, block[*]);
read(scratch [3], *, i);

write(notes, /, i, i + 1);
rewind(notes);
read(notes, /, i);
write(paper, /, i)
end
```

| Name | The device |
|---|---|
| `console` | the console, with no declaration |
| `tty` | the typewriter |
| `ptr`, `ptp` | the paper tape reader and punch |
| `dcs:2031` | a DCS2 line, a telnet server on that port |
| `lpt`, `lpt:file` | the line printer |
| `ufs:file` | a file of the Linux host |
| `drum:24-31` | tracks of the drum |
| `microtape:1` | a microtape |
| `disk:0:0-99` | tracks of the IBM 1301 disk |
| `drum:24-31:name` | a file in c1's file system, here on the drum |

- `in` or `out` after `file` lets a60 refuse the wrong statement.
- `-channel` puts a channel on a device from the command line, see *Putting a channel on a device*.
- c1's options for the device go in parentheses after the name, as in `file term "dcs:2031" (noecho);`.
- The first READ or WRITE opens the file.
  Leaving the block closes it.
- `close(f)` closes it sooner.
  `rewind(f)` closes it, and the next statement starts at its beginning.
- `open(f, s)` opens a file by a string found as the program runs.
  The program then names the devices it could use, as in `device ufs, drum;`.
- At most five files are open at one time.

### Buffered host files

Without `-buffered`, everything written to a `ufs:` file is sent to the Linux host immediately.
With it, the program keeps up to 256 characters in memory for each file and sends them as one write.

```
a60 -buffered -channel 1=ufs:out.txt prog.a60
```

A program that writes one character at a time with `outchar` gains the most.
Each `outchar` to a host file takes about 0.8 ms with the option and 2.2 ms without it.

- The option affects every host file of the program, regardless of whether `-channel`, a declaration,
  or `open` uses the file.
- The characters are sent when the buffer is full, when the file is closed, and when the program ends.
  `stop` and an error that ends the program also send them.
- Characters not yet sent are lost if the PDP-1 is halted by hand and then started again, or if the emulator is stopped.
- A write that fails, e.g. on a full disk, is reported when the characters are sent.
  This can be later than the statement that wrote them.
- The option adds about 400 words to a program that reads host files and about 1100 words to one that only writes them.
  Most of the difference is a buffer for each of five files.
  A program with only one host file can start with `device ufs(1);` to have one buffer.
- `device ufs(buffered);` in the program does the same as the option.
- The option does nothing in a program that uses no host file.
  It also does nothing with `-linux` or `-native`, since Linux always buffers files.

### Files of records

A number in brackets after the device makes a file of records, each with that many words.
The drum, microtape and disk need one when they are used without a file system.

- `write(f [n], *, list)` and `read(f [n], *, list)` move record `n`, counted from 0.
  Without `[n]` they move the next record.
- `write(f, n, a[*])` and `read(f, n, a[*])` move `n` words of an array.
- A list shorter than the record writes 0 in the rest.
- An `integer` or a `Boolean` takes one word, a `real` two, and a `long real` three.

## The devices with procedures

Each device has a file of declarations.
A program includes the ones that it uses.
A file adds nothing to a program that calls none of its procedures.

### `type30`, the Type 30 display and the Type 33 characters

`x` and `y` are from -511 to 511, and (0, 0) is the center.
A point fades, so the program draws its points again and again.

| Procedure | What it does |
|---|---|
| `point(x, y)`, `pointat(x, y, level)` | Draws a point, and returns true if the light pen saw it |
| `pointfast(x, y)` | Draws a point without waiting, so the pen cannot see it |
| `t33size(size)` | Sets the size of the characters, 0 to 3, plus `t33spaced` for a gap after each |
| `t33at(x, y, level)` | Places the next character |
| `t33text(s)`, `t33char(code)` | Draws a string, or one character, and returns true if the pen saw it |
| `t33space` | Leaves one character's place empty |
| `t33glyph(left, right)` | Draws a character from two words of dots |

A statement can call one of these for what it draws and ignore its value.

### `type340`, the Type 340 display

`x` and `y` are from 0 to 1023, and (0, 0) is the lower left.
The program puts a display list in an `own integer array`, and starts it.
The array has constant bounds and at most 4096 words.
Each word is the sum of its parts, and is read in the mode that the word before it gave with `t340next`.

```algol
begin
include "type340";
include "panel";
own integer array list[0:10];
integer n;
list[0] := t340scale(1) + t340intensity(5) + t340next(t340point);
list[1] := t340y(500) + t340next(t340point);
list[2] := t340x(400) + t340next(t340character);
n := 3 + t340text(list, 3, "HELLO");
list[n] := t340next(t340vector);
list[n + 1] := t340dx(100) + t340dy(50) + t340visible + t340end;
list[n + 2] := t340halt;
while not senseswitch(1) do
begin
    t340start(list);
    t340wait;
    t340clear
end
end
```

| Procedure | What it does |
|---|---|
| `t340start(list)`, `t340stop`, `t340resume` | Starts a list, stops it, and continues after the pen stopped it |
| `t340wait`, `t340flags` | Returns the flags, once there is one or now, a sum of `t340penhit`, `t340stopped`, `t340vedge` and `t340hedge` |
| `t340clear` | Clears the flags |
| `t340pen(x, y)` | Sets `x` and `y` to the pen's last hit, and returns true while its flag is set |
| `t340text(list, at, s)` | Puts a string in the list from word `at`, counted from 0, and returns the words it took |
| `t340next(mode)` | Returns the part that gives the next word's mode |
| `t340scale(n)`, `t340intensity(n)`, `t340charsets(n)` | Return parts of a parameter word |
| `t340x(x)`, `t340y(y)` | Return a point word, to which `t340show` is added to draw the point |
| `t340dx(dx)`, `t340dy(dy)` | Return parts of a vector word, from -127 to 127, to which `t340visible` is added to draw the line |
| `t340steps(a, b, c, d)` | Returns an increment word of four steps |
| `t340jump(v)`, `t340save(v)`, `t340deposit(v)` | Return a subroutine word for the element `v`, which must be in bank 0 or 1 |

The modes are `t340parameter`, `t340point`, `t340slave`, `t340character`, `t340vector`, `t340vcontinue`,
`t340increment` and `t340subroutine`.
`t340end` makes the word after a vector a parameter word.
A parameter word can also have `t340lpon` or `t340lpoff` for the light pen, `t340halt` and `t340interrupt`.
A step is a sum of `t340incup` or `t340incdown`, and `t340incleft` or `t340incright`.

*UsingType340Display.md* describes the display.

### The other device files

| File | Procedure | What it does |
|---|---|---|
| `lightpen` | `penaperture(d)` | Sets how near a point must be for the pen to see it, 1 to 63 |
| `plotter` | `plotpen(down)` | Lowers the pen for true, and lifts it for false |
| | `plotstep(dx, dy)`, `plotmove(dx, dy)`, `plotto(x, y)` | Moves by one step, by a distance, or to a point, in steps of 0.01 inch |
| | `plotx`, `ploty` | Returns where the pen is |
| | `plotwait` | Waits until the plotter has finished |
| `clock` | `clockms` | Returns the milliseconds of the minute, 0 to 59999 |
| | `clockdelay(ms)` | Waits |
| | `clockstart(ms)`, `clockdone` | Starts a countdown of 1 to 8191 milliseconds, and returns true when the countdown is over |
| | `elapsed` | Returns the seconds since the program began, a `long real` |
| | `datetime(year, month, day, hour, minute, second)` | Sets each variable from the time of day |
| `panel` | `testword` | Returns the test word switches |
| | `senseswitch(n)` | Returns true if the sense switch is on |
| | `programflag(n)`, `setflag(n)`, `clearflag(n)` | Returns, sets or clears a program flag |
| `dcs` | `connected(f)` | Returns true while a caller is on the file's line |
| | `hangup(f)`, `waitcaller(f)` | Ends the call, and waits for the next |
| `breaks` | `breakson`, `breaksoff` | Turns sequence breaks on and off |
| | `breakrequest`, `breaksclear` | Asks for a break, and forgets the breaks not yet taken |
| | `breakenable(n)`, `breakdisable(n)`, `breakrequeston(n)` | The same for one of the sixteen channels |

## C, am1 and breaks

### C procedures

`external` in place of a procedure's body names a C function or macro.
A second string names the C header to include.
A `.c` file on the command line can hold the function.

```
integer procedure triple(n); value n; integer n; external "triple";
integer procedure high(w); value w; integer w; external "HIGH_BITS", "bits.h";
```

- A parameter in the value list is passed by value.
  Any other is passed as an address, and its actual is a variable of exactly that type.
- An array is passed as the address of its first element, and a string as a C string.
- `own` in the specification of an array asks for an `own` array, for a function that keeps using the array after it
  returns.

### am1

`asm("...")` is a statement of am1 instructions, with a `;` between them.
`%x` is the variable `x`, and `%a[i]` is an element of an array.
`%%` is a percent sign.

```algol
begin
integer w;
w := @123456;
asm("lac %w; ral 9s; dac %w");
outinteger(1, w)
end
```

A `real` has two words, `%x` and `%x+1`.
a60 saves a copy of a variable that has no fixed location before the instructions execute
and copies it back afterwards.
A variable that a recursive procedure shares with a nested procedure is one example.
c1's rules for `__asm` apply, see *UsingC1.md*.

### Interrupt procedures

An interrupt procedure is called by a sequence break.
It has no parameters, and the program cannot call it.
`interrupt procedure` is for the standard system with one channel.
`interrupt 3 procedure` is for channel 3 of the sixteen-channel system, and then every interrupt procedure of the
program has a channel.

```algol
begin
include "breaks";
integer count;
interrupt procedure tick; count := count + 1;
count := 0;
breaksclear;
breakson;
while count < 5 do breakrequest;
breaksoff;
outinteger(1, count)
end
```

On the one-channel system every device's break calls the single interrupt procedure.
The typewriter and the punch request a break each time they finish a character.
Printing on either device while breaks are on therefore calls the interrupt procedure.
The example prints `count` after `breaksoff` for this reason.
A break requested while breaks are off is held until `breakson` unless `breaksclear` drops the request.

An interrupt procedure and each procedure it calls cannot read, write, stop, recurse, use an array of
computed size, or go to a label outside itself.\
a60 refuses each of these.

## Memory

c1 places the program in as many of the PDP-1's banks as it needs and makes drum overlays when needed.

- One procedure or the main program with its constants must fit entirely in a bank, 4096 words.
  If c1 says that `main` is too large, move part of the program into a procedure.
- Arrays of computed size are on a60's stack.
  `-stack` sets its size.
  When a60's stack is full the program stops with `fault: the stack is full` and the line where it occurred.
- A recursive procedure's variables are also on a60's stack in these cases:
  - A nested procedure uses one of the variables.
  - An expression or a subscripted variable passed by name uses one of the variables.
    This can also be true for a simple variable passed by name when another call passes an expression.
  - The procedure declares an array or a file or has an array by value.
    An `own` array does not count.
  - A `goto` in another procedure leads to one of the procedure's labels.
- A recursive call usually uses no stack when the call is the last thing its procedure does
  and returns the procedure's value.
  Examples are `f := f(n - 1)` and `f := if n = 0 then a else f(n - 1)`.
  The call can be in an `if`, a `case` or a block, but not in a loop.
  A call that ends a procedure with no value also usually uses no stack.
  A call uses the stack if its type is not the type of the procedure, if the call passes one of the procedure's
  variables by name, or if the procedure's variables are on a60's stack.
  A recursion with only calls that use no stack can be of any depth.
  If the recursion never ends, the program runs forever.
- Every other recursion uses c1's recursion stack and the variables of all other recursive procedures are also there.
  A procedure is faster when its variables are on c1's stack.
  4096 words hold 1000 to 2000 calls of a small procedure.
  When c1's stack is full, the program stops with `fault 2` and an address.
  `a60 -where` prints the source line of the address.
- `-callstack` sets the size of c1's stack, up to 61440 words.
  Without it, a60 makes c1's stack as large as a60's, the two together are at most 44000 words.
  When `-stack` is above 22000, c1's stack gets what is left of the 44000 but at least 4000.
- When a program stops with `fault 2`, give a larger `-callstack`, or a larger `-stack` up to 22000.
  A `-stack` above 22000 makes c1's stack smaller.
- The two stacks and the program must fit in 65536 words and c1's stack must be in consecutive banks.
  c1 refuses a program that does not fit.
- A program with no `real` does not have the floating point routines and one with no format does not
  have the format routines.
  `-size` prints the program's size and `-map` lists where everything is.

## Timing a program

`-timing` makes a program print its execution time when it ends.

```
a60 -timing -wait prog.a60
```

```
Waiting...

time: 12.345678 seconds
```

`Waiting...` is printed if `-wait` was given.
Type RETURN to start the program.
The program's output will be printed between the two lines.

- The time is the emulator's simulated time, it does not depend on the speed of the host.
- The time starts after `-wait` has continued and includes everything up to the program's end,
  including any program output time, input time, and waits for devices.
  An empty program takes 0.000255 seconds.
- On a telnet console, also use `-wait`.
  Without it, the time includes the wait for the connection.
- The time is printed at the end of the program, at `stop`, and after an error that prints a line.
  It is not printed after a `fault` with a number and an address.
- The longest time is about 19 hours.
- `-timing` adds about 460 words to a small program.

`-wait` does nothing when the program does not use the console.
Its primary purpose is to allow a telnet connection to be established before the program executes.

- A program uses the console if it names `console`, or reads or writes channel 0, channel 1,
  or a channel that is not a constant.
  A channel that `-channel` puts on a device is not the console, and one that `-channel` puts on `console` is.
  When the program also calls `channel`, channels 0 and 1 count as the console.
- A program with a *.c* or *.am1* file on the command line is assumed to use the console.
- Output from inside `asm` or from an external procedure with a header is not seen.
- `-wait` is refused with `-console punch`, the punch has no input.

`elapsed` counts from the start of the program, so it includes the wait.
Use it to time a part of a program.

## Errors when a program runs

A program that a60 stops prints the reason and the line:

```
fault: subscript 21 out of range, line 45
```

The line is `line 12 of x.a60` when it is in an included file.

A program that c1's runtime stops prints a number and an address.

```
fault 1 at 000724
```

| Fault | Cause |
|---|---|
| 1 | a division of integers by 0 |
| 2 | a recursion that is too deep |
| 3 | a `real` overflow, with `-check` |
| 4 | a `real` division by 0, with `-check` |
| 5 | a `real` too large for an integer, with `-check` |

### Finding the line of an address

`a60 -where` prints the source line of an address.
Give it the address and the name of the program, in the directory with the program's *.am1* file.
The name can include the ending of the file, such as `prog.am1`.

```
a60 -where 000724 prog
```

```
prog.a60:6: quot := a div b;
```

- For an address in a60's library, it prints the library's line, and the program's line if c1 put the library
  function inside the program's procedure.
- For an address in c1's runtime, it prints the name of the runtime's file.
- Overlays share their addresses.
  It prints a line for each overlay that has the address.
- It warns if the *.rim* file was not made from the *.am1* file.
- It also reads the source files, a line can be wrong if its file has changed since the program was compiled.
- The exit status is 1 if the program has no instruction at the address.

The *.am1* file also shows each ALGOL line as a comment above its code.

## Programs for Linux

`-linux` makes a program that runs on Linux, not a binary for the PDP-1.
Use it to write and debug a PDP-1 program without the emulator.
Compile the same source without `-linux` when the program is ready for the PDP-1.
For a program that is not for a PDP-1, use `-native` instead, see *Programs that are only for Linux*.

```algol
begin
integer i, total;
total := 1;
for i := 1 step 1 until 10 do
    total := total * i;
outinteger(1, total)
end
```

```
a60 -linux sum.a60
./sum
```

```
fault: an integer is too large, line 5
```

On a PDP-1 the same program prints 89856 with no message.

- a60 writes *sum.c* and runs gcc on it with the library.
- The program is in the current directory and has the name of the source file with no suffix.
  `-o` gives it another name.
- a60 replaces a file only if it is a program that a60 made for Linux.
- `-O` is gcc's `-O2`.
  Leave it out when debugging.
- `-S` stops after writing the C.
  That C is for gcc, not for c1.
- In a `.c` file on the command line, `float` is `double`, and an `int` has 32 bits.
- `-timing` prints the actual time that the program took on Linux.

### Limits and faults on Linux

With `-linux`, the limits on numbers, arrays and `-stack` are the same as the PDP-1's.
The faults in this table will show the line where they occurred.

| Fault on Linux | On a PDP-1 |
|---|---|
| `an integer is too large`, for a result larger than 131071 | The result wraps around with no message |
| `an integer is too large`, for a `real` converted to an `integer` | `fault 5` with `-check`, and otherwise no message |
| `division by 0`, for integers | `fault 1` |
| `division by 0`, for reals, with `-check` | `fault 4` with `-check` |
| `a real is too large`, with `-check` | `fault 3` with `-check` |
| `the recursion is too deep` | `fault 2`, with far fewer calls |

Without `-check`, a `real` that is too large is not detected.
A result can then be larger than a PDP-1 can represent, or print as `inf` or `nan`.

### Programs that are only for Linux

`-native` makes a program for Linux as `-linux` does but without the PDP-1's limits on memory.
Use `-linux` to test a program for the PDP-1, and `-native` for a program that will only run on Linux.

```algol
begin
integer n, i, j;
real total;
n := 500;
begin
    real array sum[1:n, 1:n];
    for i := 1 step 1 until n do
        for j := 1 step 1 until n do
            sum[i, j] := i + j;
    total := 0;
    for i := 1 step 1 until n do
        for j := 1 step 1 until n do
            total := total + sum[i, j]
end;
outreal(1, total)
end
```

```
a60 -native table.a60
./table
```

```
1.2525e+08
```

With `-linux` the same program stops with `fault: the stack is full, line 6`.

| Limit | With `-linux` | With `-native` |
|---|---|---|
| words of a60's stack, for recursion and arrays | 4096, or `-stack` up to 65535 | 67108864, or `-stack` up to 2147483647 |
| the C stack, for recursion | what the shell allows, usually 8 MB | 256 MB |
| elements of an array | 65535 | 2147483646, or half of that for `real` and `long real` |
| `own` arrays | 65535 elements each | 1 GB for all of them together |
| files open at the same time | 5 | what Linux allows, usually about 1000 |
| words in a record | 4096 | 131071 |

- The limits on numbers are the same as with `-linux`.
  An `integer` greater than 131071 is a fault, and a `real` prints 7 digits.
- A subscript is an `integer`, one dimension can have at most 262143 values.
  An array with more elements needs two or more dimensions.
- On Linux an element of a `real` or a `long real` array is 2 words and a word is 4 bytes.
  a60's stack is 256 MB unless `-stack` is given.
- Arrays that take more than 256 MB need a larger `-stack`.
  An array with constant bounds is also on the stack if it has more than 1000000 words.
- A stack uses memory only as it fills.
  A small program uses about 2 MB.
- A recursion that never ends stops with a fault and its line is given after it uses at most about 512 MB.
  With `-O`, gcc can make the recursion a loop that uses no stack, then the program runs forever.
- When Linux does not allow that much memory, the stacks are smaller.
- `-native` refuses the same things as `-linux`.

### Files on Linux

| Name | On Linux |
|---|---|
| `console` | the terminal, or wherever the program's input and output are directed |
| `tty` | the terminal, even when the input and output are directed elsewhere |
| `ufs:file` | the file |
| `lpt:file` | the file, with the printer's form feeds and carriage returns |
| `lpt`, `ptr`, `ptp` | a file with that name in the current directory |

Do not move a file of records between Linux and a PDP-1.
Linux and the PDP-1 store numbers in different forms.

### What `-linux` refuses

a60 reports each of these at its line in the program.

- `asm` and interrupt procedures.
- A call of a procedure from a device file except those in `clock`.
  A program can include a device file if it calls none of its procedures.
- A file on the drum, a microtape, the IBM 1301 disk, or a DCS2 line.
  When the name is not known until the program runs, the program stops with `fault: cannot open`.

a60 also refuses a `-channel` with one of these devices, a `.am1` file, and the options `-callstack`, `-where`, `-console`, 
`-banks`, `-homebank`, `-map` and `-size`.

### What Linux does not show

A program made with `-native` can be far too large for a PDP-1.
Test a program for the PDP-1 with `-linux`.

A program that is correct with `-linux` can still fail on a PDP-1, for any of these reasons:

- The program or its arrays do not fit in memory.
- A recursion is too deep for the PDP-1's stacks.
- A `real` has fewer digits on a PDP-1, so a result that needs more than 7 digits differs.
- A word with all 18 bits on is 0 on Linux.
  `lnot(0).[17:6]` is 63 on a PDP-1 and 0 on Linux.
- The program is too slow or depends on when a device is ready.
- Two parts of an expression change the same variable and the PDP-1 evaluates them in the opposite order.

### Debugging with gdb

A program for Linux can always be debugged with gdb which will show the lines of the ALGOL source.

```
gdb ./sum
(gdb) break sum.a60:5 if i_37 == 9
(gdb) run
5           total := total * i;
(gdb) print total_37
$1 = 40320
```

- A variable's name in gdb is its ALGOL name, an underscore, and the number of its block.
  `info locals` lists the variables with their numbers.
- A variable that a60 keeps on its stack is a member of `a_f`, as in `print a_f->n_41`.
  *Memory* describes which variables these are.
- `backtrace` shows the calls that led to the line.
- A name that begins with `a_` was made by a60.
