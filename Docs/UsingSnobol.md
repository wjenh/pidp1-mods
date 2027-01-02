# Using **snobol**, SNOBOL4 for the PDP-1

This document describes how to run SNOBOL4 programs on the pidp-1 and on Linux, and what this SNOBOL4 has.
It is not a course in SNOBOL4.

The language is version 3.11, described in *The SNOBOL4 Programming Language*, second edition, by R. E. Griswold,
J. F. Poage and I. P. Polonsky, Prentice-Hall, 1971.
This document calls that "the book" and it is a good way to learn SNOBOL.
It's avaiable online for free as a pdf, just search for it.

Version 1.2\
Edit date 2-Jan-2027

## What is **snobol**?

SNOBOL4 is a language for working with text, from Bell Telephone Laboratories.
Its main feature is matching text against patterns, which are values that a program builds, stores and combines.

**snobol** compiles a program and then runs it, all in the PDP-1.
It is a rim tape that asks for the name of a program.
The same source also makes a Linux command, which runs the same programs and gives the same answers.

It has all of the language of version 3.11 except for the few features listed in *Differences from the book*.
It also has:
- `-INCLUDE`, which compiles another file as part of the program.
- Some of the functions and operators that SPITBOL added to the language.
- Files on the Linux host, paper tape, the typewriter, telnet lines, the drum, microtape and the line printer.

There are two tapes:

| Tape | Devices | Words for a program and its data |
|---|---|---|
| *snobol.rim* | the console, paper tape, the typewriter and host files | 23,768 |
| *snobolg.rim* | the same, and the drum, microtape, telnet lines and the line printer | 10,896 |

Use *snobol.rim* unless a program needs one of the other devices.
Both need all 16 banks, 64K words, of memory.

## What it needs

To build the Linux command, gcc and make.\
To build the tapes, **c1**, described in *UsingC1.md*, and **am1**.\
To use a host file from the PDP-1, IOT 40, which is built with the other IOTs.
`make install` in the *IOTs/UFS* directory builds only that one.
Without *IOTs/IOT_40.so*, a program that opens a host file waits forever and prints nothing.

## Building **snobol**

In the *Tools/SNOBOL* directory:

```
make install
```

This builds the Linux command and both tapes.
It puts the command in the *bin* directory, and the tapes in the *tapes* directory.

- `make` builds everything and installs nothing.
- `make snobol` builds only the Linux command.
- `make tapes` builds only the tapes.
- `make C1=path` locates **c1** when it is not in the search path.
- `make clean` removes what was built in the directory.
- `make -f <this dir>/Makefile SRCDIR=<this dir>` when run in another directory builds there and leaves the source
  directory clean.

## A first program

```snobol
* hello.sno - greets each name that is typed
LOOP    OUTPUT = 'WHAT IS YOUR NAME?'
        NAME = INPUT                            :F(DONE)
        OUTPUT = 'HELLO, ' NAME '.'             :(LOOP)
DONE    OUTPUT = 'GOODBYE.'
END
```

Put this in the file *hello.sno* in the emulator's working directory, */opt/pidp1-mods*.
Then load the tape and start it, either with *pdp1central* or with this command:

```
fastload -y /opt/pidp1-mods/tapes/snobol.rim
```

With sense switch 6 on, the console is the typewriter.
With the switch off, the console is a telnet connection to port 2030:

```
telnet localhost 2030
```

snobol prints a prompt.
Type the name of the program's file and press return.
Then answer the program.

```
> snobol hello.sno
WHAT IS YOUR NAME?
ADA
HELLO, ADA.
WHAT IS YOUR NAME?
/*
GOODBYE.
```

A line that holds only `/*` ends the input.
The PDP-1 halts when the program ends.
To run another program, load the tape again.

Nothing prints while a program is compiled, which takes about a fifteenth of a second for each line.

This command runs the same program on Linux:

```
snobol hello.sno
```

## The start line

What is typed at the prompt is the start line.
On Linux the words after the command are the start line.
The first word is the file that holds the program.
A word such as `5=data.txt` gives a file to a unit, a number from 1 to 99 that the program reads or writes.

| Start line | What it does |
|---|---|
| `hello.sno` | runs the program in *hello.sno* |
| an empty line | reads the program from the console, up to its `END` line |
| `ptr` | runs a program from the paper-tape reader |
| `words.sno 5=book.txt` | runs *words.sno* with *book.txt* as its input |
| `number.sno 10=number.sno 11=ptp` | runs *number.sno*, which reads unit 10 and writes unit 11, the punch |
| `words.sno -s` | runs *words.sno* and prints the statistics of the run when it ends |

The parts can be in any order.
Put quotes around a name that has a blank in it.

- `NO FILE` and a name mean that the file does not exist or that its device is not in this tape.
- `BAD START LINE` and a word mean that the word is not one of these forms, or that it names a second program.

### The names of files and devices

These names can be used in the start line, in `INPUT` and `OUTPUT`, and in `-INCLUDE`.

| Name | The file or device | Tape |
|---|---|---|
| `NAME` or `ufs:NAME` | a file on the Linux host | both |
| `ptr` | the paper-tape reader | both |
| `ptp` | the paper-tape punch | both |
| `tty` | the typewriter, when it is not the console | both |
| `console` | the console | both |
| `drum:F:NAME` | the file NAME in the drum volume whose first track is F | *snobolg.rim* |
| `microtape:U:NAME` | the file NAME on the microtape on drive U | *snobolg.rim* |
| `dcs:PORT` | a telnet line on another port, such as `dcs:2031` | *snobolg.rim* |
| `lpt` | the Type 62 line printer | *snobolg.rim* |
| `lpt:PATH` | the line printer, with its paper in the host file PATH | *snobolg.rim* |

The name of a host file is relative to the emulator's working directory unless it starts with `/`.
It has at most 85 characters.
Up to 5 host files can be open simultaneously.

A program on paper tape is ASCII text, one character to a frame.
This is what `ptp` punches.

On Linux there are host files, the console, and `ptp`, which is a file with that name.
The other devices do not open there.

### The drum and microtape

A drum volume or a microtape must be formatted before its first use.
*fstool* does this, and it also copies files to and from the volume.
Formatting erases what those tracks or that tape hold.

These commands make a volume of 8 tracks that starts at track 24, put a program in it, and list it.

```
fstool -D 24 -b 128 -i pdp23drum
fstool -D 24 -a -n WORDS -f text -s words.sno pdp23drum
fstool -D 24 -l pdp23drum
```

With *snobolg.rim*, the start line `drum:24:WORDS` then runs the program.
*UsingFstool.md* describes *fstool*, and *UsingType550Microtape.md* describes how to mount a microtape.

### The typewriter

The typewriter has no colon and no dollar sign.
Two of its other characters take their places, both typed and printed.

| Character | On the typewriter | Key in a terminal that emulates it |
|---|---|---|
| `:` | the right arrow, upper case 0 | `\` |
| `$` | the implies sign, upper case 4 | `#` |

A goto prints as an arrow.
A file keeps the actual characters, because the replacement is only on the typewriter.
In a start line, put quotes around a name that has a colon.

- The typewriter prints `*` as its multiply sign.
- `;` and `%` cannot be typed or printed.
  Put each statement on a separate line.

### Stopping a program

Type ^C at the console, or turn sense switch 3 on.
^C is seen only when the program reads or prints.
Sense switch 3 stops any program.
Turn the switch off again before the next run.

A stopped program prints this line:

```
CUT BY SYSTEM IN STATEMENT 12 AT LEVEL 0
```

A program also stops after it has executed 50,000 statements, unless it sets `&STLIMIT` higher.

## Running on Linux

```
snobol [-heap N] [-code] [-nodes] [-typewriter] [-s] [file] [unit=file ...]
```

These options are only in the Linux command:
- `-heap N` sets the heap size for the program and its data, up to 65,534.
  A larger number is refused.
  Without it a program has the same 23,768 words as in *snobol.rim*, and a program that runs on Linux also fits
  the PDP-1.
- `-code` lists the compiled code and does not run the program.
- `-nodes` prints the parts of a pattern that are assigned to `OUTPUT` in place of the word `PATTERN`.
- `-typewriter` replaces characters on the console as the typewriter does, see *The typewriter*.

The rest is the start line, the same as on the PDP-1:
- `-s` prints the statistics of the run when the program ends, see *The statistics of a run*.
- `file` is the file that contains the program.
  Without it the program is read from the console, up to its `END` line.
- `unit=file` assigns a file to a unit, such as `5=data.txt`.

The parts of the start line can be in any order, but the options that are only for the Linux command
must come before all of them.
`snobol -heap 40000 -s words.sno` is correct, and `snobol -s -heap 40000 words.sno` is not.

^C ends the command immediately with no message.

The exit status is the value of `&CODE`, 1 after an error or a wrong start line, 2 when an option is wrong.

## Writing a program

### The form of a statement

```
LABEL   SUBJECT PATTERN = OBJECT                :S(YES)F(NO)
```

Every part can be left out.
- A label starts in the first column.
  A statement with no label starts with a blank.
- A blank between two values joins them.
  Every operator between two values needs a blank on both sides.
- `:S(YES)` goes to the label YES when the statement succeeds, and `:F(NO)` goes to NO when it fails.
  `:(NEXT)` always goes to NEXT.
- A line that starts with `*` is a comment.
- A line that starts with `+` or `.` continues the statement before it.
- A `;` separates two statements on one line.
- `END` in the first column ends the program.

Lower case letters in names are the same as upper case.
Text in quotes, single or double, keeps its case.

A line typed at the console has at most 127 characters.
Continue a longer statement on the next line.
A line in a file can be any length.

### Lines that control the compiler

| Line | What it does |
|---|---|
| `-INCLUDE 'NAME'` | Compiles the lines of another file here |
| `-LIST` | Prints the lines after it, with the number of each statement on the right |
| `-LIST LEFT` | Does the same, with the numbers on the left |
| `-UNLIST` | Ends the listing |
| `-EJECT` | Prints a form feed in a listing |
| `-CASE 0` | Makes upper and lower case letters in names different |
| `-CASE 1` | Makes them the same again |

A listing goes where `OUTPUT` goes.

### Including another file

```
-INCLUDE 'sort.inc'
```

A file is included only once.
A second line with the same name does nothing.
snobol looks for the file only by the name given.

An included file can include others, up to 9 deep.
Each unit that the start line gives makes that number one less.
`END` in an included file ends the program, and `INPUT` then reads the lines after that `END`.

### Values

| Type | What it holds |
|---|---|
| `STRING` | text, up to `&MAXLNGTH` characters |
| `INTEGER` | -34,359,738,367 to 34,359,738,367 |
| `REAL` | about 7 digits, up to about 5.8 times 10 to the 76th power |
| `PATTERN` | what a match looks for |
| `ARRAY` | items found by number, in one or more dimensions, at most about 32,000 items |
| `TABLE` | items found by any value |
| `TABLE(N,M)` | Returns a table with room for N items, which grows by M, default 10. Without M it grows in increasing steps up to 160 |
| `NAME` | the name of an item, a field or a keyword |
| `CODE` | compiled statements |
| `EXPRESSION` | an expression that is evaluated later, written `*X` |

`DATA` makes other types.

Every variable starts with the null string, which is 0 in arithmetic.
A string of digits is a number where a number is needed, and a number is text where text is needed.

A numeral is digits, or digits with a point after at least one of them.
`.5` and `1E3` are not numerals, and a string that has a blank in it is not a number.

```snobol
        OUTPUT = 7 / 2
        OUTPUT = 7 / 2.0
        OUTPUT = 1.0 / 3
        OUTPUT = 2 ** 0.5
        OUTPUT = '12' + 30
        OUTPUT = 3 ' BLIND MICE'
        OUTPUT = 12 / 2 * 3
END
```

This prints:

```
3
3.5
0.3333333
1.414214
42
3 BLIND MICE
2
```

The last line is 2 because `*` binds tighter than `/`, as the next table shows.

### Operators

Operators between two values, from the one that binds tightest to the one that binds least:

| Operator | What it does |
|---|---|
| `$` | Assigns what the pattern on its left matches to the variable on its right as the match proceeds |
| `.` | Assigns it only when the entire match succeeds |
| `**` or `^` | Raises to a power |
| `*` | Multiplies |
| `/` | Divides. The result of two integers is an integer, without its fraction |
| `+` `-` | Adds and subtracts |
| a blank | Joins two strings or two patterns |
| `\|` or `!` | Matches the pattern on its left or, when that fails, the one on its right |
| `?` | Matches, see *The additions of SPITBOL* |
| `=` | Assigns, see *The additions of SPITBOL* |

`**` and `=` group to the right, and all of the others group to the left.
`&`, `@`, `#`, `%` and `~` between two values have no meaning until `OPSYN` gives them one.

Operators before one value bind tighter than all of these:

| Operator | What it does |
|---|---|
| `+` `-` | Gives the number, and the number with its sign changed |
| `.` | Gives the name of a variable, an item or a field |
| `$` | Gives the variable whose name is the value |
| `*` | Gives the expression itself, which is evaluated later |
| `&` | Gives a keyword |
| `@` | Assigns the position in the string to a variable, in a pattern |
| `~` or `\` | Fails when its value succeeds, and gives the null string when its value fails |
| `?` | Gives the null string when its value succeeds |

`A<1>` and `A[1]` both give an item of an array or a table.

### Matching

```snobol
        LINE = 'THE PRICE IS 25 CENTS'
        NUMBER = SPAN('0123456789')
        LINE NUMBER . N                         :F(NONE)
        OUTPUT = 'FOUND ' N
        LINE NUMBER = N * 2
        OUTPUT = LINE
        LINE 'CENTS' =
        OUTPUT = LINE '.'
        LINE BREAK(' ') . FIRST ' ' REM . REST
        OUTPUT = REST ', ' FIRST                :(END)
NONE    OUTPUT = 'NO NUMBER'
END
```

This prints:

```
FOUND 25
THE PRICE IS 50 CENTS
THE PRICE IS 50 .
PRICE IS 50 , THE
```

These functions make a pattern:

| Function | What the pattern matches |
|---|---|
| `LEN(N)` | any N characters |
| `SPAN(S)` | as many characters of S as there are, at least one |
| `BREAK(S)` | all characters up to one that is in S |
| `BREAKX(S)` | the same, and goes on to the next one in S when what follows does not match |
| `ANY(S)`, `NOTANY(S)` | one character that is in S, or one that is not |
| `POS(N)`, `RPOS(N)` | the null string, at N characters from the start or from the end |
| `TAB(N)`, `RTAB(N)` | everything up to N characters from the start or from the end |
| `ARBNO(P)` | the pattern P any number of times, including none |

These variables hold a pattern when the program starts, and the keywords of the same names always do:

| Pattern | What it matches |
|---|---|
| `ARB` | any characters, as few as possible |
| `REM` | the rest of the string |
| `BAL` | characters whose parentheses are balanced |
| `FAIL` | nothing, which makes the match try its next alternative |
| `FENCE` | the null string, and ends the match when it fails back to this point |
| `ABORT` | nothing, because it ends the match as a failure |
| `SUCCEED` | the null string, and matches again each time that the match fails back to it |

A match is found anywhere in the string unless `&ANCHOR` is not 0.

`*X` in a pattern is evaluated when the match reaches it.
A pattern can use its own name this way.
This one matches parentheses inside parentheses to any depth:

```snobol
        GROUP = '(' ARBNO(NOTANY('()') | *GROUP) ')'
        '((A)(B(C)))' POS(0) GROUP RPOS(0)      :S(YES)
        OUTPUT = 'NOT A GROUP'                  :(END)
YES     OUTPUT = 'A GROUP'
END
```

This prints:

```
A GROUP
```

A match normally stops when too few characters are left for the rest of the pattern.
The book calls this quickscan.
It is faster, but a pattern with side effects can give different answers.
Set `&FULLSCAN` to 1 to try every possibility.

### Functions of the program

```snobol
        DEFINE('REVERSED(S)C')                  :(START)
REVERSED S LEN(1) . C =                         :F(RETURN)
        REVERSED = C REVERSED                   :(REVERSED)
START   OUTPUT = REVERSED('STRESSED')
        DEFINE('MAX(A,B)')                      :(GO)
MAX     MAX = GT(A,B) A                         :S(RETURN)
        MAX = B                                 :(RETURN)
GO      OUTPUT = MAX(12,7) ' ' MAX(3,30)
END
```

This prints:

```
DESSERTS
12 30
```

`DEFINE` names the function and its arguments, then the local variables after the parenthesis.
The function starts at the label with its name, or at the label that a second argument of `DEFINE` gives.
It returns the value of the variable with its name.
- `RETURN` returns that value.
- `FRETURN` returns with failure.
- `NRETURN` returns the variable, item or field whose name is that value, and a statement can assign to it.

A function can call itself.

### Arrays, tables and types

```snobol
        SQUARE = ARRAY(5)
FILL    I = I + 1
        SQUARE<I> = I * I                       :S(FILL)
        OUTPUT = SQUARE<2> ' ' SQUARE<5>
        AGE = TABLE()
        AGE<'ADA'> = 36
        AGE<'ALAN'> = 41
        ROWS = CONVERT(AGE,'ARRAY')
SHOW    N = N + 1
        OUTPUT = ROWS<N,1> ' IS ' ROWS<N,2>     :S(SHOW)
        DATA('POINT(X,Y)')
        P = POINT(3,4)
        X(P) = 10
        OUTPUT = DATATYPE(P) ' ' X(P) ' ' Y(P)
END
```

This prints:

```
4 25
ADA IS 36
ALAN IS 41
POINT 10 4
```

A subscript that is outside of the array makes the statement fail, which ends both loops.

## The functions

### Text

| Function | What it does |
|---|---|
| `SIZE(S)` | Returns the number of characters in S |
| `TRIM(S)` | Returns S without the blanks at its end |
| `DUPL(S,N)` | Returns N copies of S |
| `REPLACE(S,A,B)` | Returns S with each character of A replaced by the one in the same place in B. Fails when A and B do not have the same length |
| `LGT(A,B)` | Succeeds when A comes after B in the order of the characters |
| `CHAR(N)` | Returns the character with the number N, 0 to 255 |
| `ORD(S)` | Returns the number of the first character of S. Fails when S is null |
| `LPAD(S,N,C)` | Returns S filled on the left to N characters, with C or with blanks |
| `RPAD(S,N,C)` | Returns S filled on the right in the same way |
| `SUBSTR(S,P,L)` | Returns L characters of S from the P-th on, or the rest when L is left out |
| `REVERSE(S)` | Returns S with its characters in the opposite order |

### Numbers and tests

| Function | What it does |
|---|---|
| `EQ(A,B)`, `NE(A,B)` | Succeeds when the numbers are equal, or are not |
| `LT(A,B)`, `LE(A,B)` | Succeeds when A is less than B, or is not more |
| `GT(A,B)`, `GE(A,B)` | Succeeds when A is more than B, or is not less |
| `INTEGER(X)` | Succeeds when X is an integer or a string that is one |
| `IDENT(A,B)`, `DIFFER(A,B)` | Succeeds when A and B are the same value, or are not. `IDENT(A)` succeeds when A is null |
| `REMDR(A,B)` | Returns the remainder of A divided by B |

Each test returns the null string, which adds nothing to the value next to it.
This is why `MAX = GT(A,B) A` assigns A or fails.

### Types, arrays and tables

| Function | What it does |
|---|---|
| `ARRAY(P,V)` | Returns an array. P is its size, such as `10`, `'0:9'` or `'3,4'`, and V is the first value of each item |
| `TABLE(N,M)` | Returns a table with room for N items, which grows by M. Both are 10 when left out |
| `DATA(P)` | Makes a type, such as `DATA('POINT(X,Y)')`, with a function for the type and for each field |
| `ITEM(A,I,...)` | Returns an item of an array or a table |
| `PROTOTYPE(A)` | Returns the size of an array, as `ARRAY` takes it |
| `COPY(X)` | Returns a copy of an array, a pattern, code or an object of a type made by `DATA` |
| `DATATYPE(X)` | Returns the name of the type of X |
| `CONVERT(X,T)` | Returns X as the type T. Fails when that is not possible |
| `VALUE(X)` | Returns the value of the variable that X names, or the field VALUE of an object |

`CONVERT` makes a table into an array of two columns, and such an array into a table.

### Functions, names and code

| Function | What it does |
|---|---|
| `DEFINE(P,L)` | Defines a function that starts at the label L, or at the label with its name |
| `APPLY(F,A,...)` | Calls the function named F |
| `OPSYN(A,B,N)` | Gives A the meaning of B. N is 1 or 2 for an operator with so many values, and is left out for a function |
| `ARG(F,N)`, `LOCAL(F,N)` | Returns the name of the N-th argument, or local variable, of the function F |
| `FIELD(T,N)` | Returns the name of the N-th field of the type T |
| `UNLOAD(F)` | Removes the function F |
| `EVAL(X)` | Returns the value of an expression, or of a string that holds one |
| `CODE(S)` | Compiles the statements in S, separated by `;`. Fails when one of them has an error |

A goto such as `:<C>` goes to the code that the variable C holds.

### Input, output and the system

| Function | What it does |
|---|---|
| `INPUT(V,U,L,F)` | Connects the variable named V to unit U for reading |
| `OUTPUT(V,U,T,F)` | Connects the variable named V to unit U for writing |
| `DETACH(V)` | Disconnects a variable from its input and its output |
| `ENDFILE(U)` | Closes unit U |
| `REWIND(U)` | Returns unit U to its beginning |
| `TRACE(V,T,X,F)`, `STOPTR(V,T)` | Starts and stops a trace, see *Tracing* |
| `DUMP(N)` | Prints the variables when N is not 0 |
| `CLEAR()` | Makes the value of every variable null, including the variables that held a pattern when the program started |
| `COLLECT(N)` | Collects unused storage, and returns the words that are free. Fails when fewer than N are |
| `DATE()` | Returns the date, such as `12/31/26` |
| `TIME()` | Returns the milliseconds since the start line was read |

## The keywords

A program can assign an integer to these:

| Keyword | At the start | What it does |
|---|---|---|
| `&ANCHOR` | 0 | Makes every match start at the first character when it is not 0 |
| `&FULLSCAN` | 0 | Makes a match try every possibility when it is not 0 |
| `&TRIM` | 0 | Removes the blanks at the end of each line that is read when it is not 0 |
| `&MAXLNGTH` | 5000 | Limits the length of a string. 32767 is the most |
| `&STLIMIT` | 50000 | Limits the number of statements executed |
| `&ERRLIMIT` | 0 | Gives the number of errors that the program can survive, see *Errors* |
| `&INPUT`, `&OUTPUT` | 1 | Turns off all reading, or all writing, when it is 0 |
| `&TRACE`, `&FTRACE` | 0 | Gives the number of trace lines that can still be printed |
| `&DUMP` | 0 | Makes the program print its variables when it ends, when it is not 0 |
| `&CODE` | 0 | Sets the exit status of the Linux command |
| `&ABEND` | 0 | Has no effect |

These can only be read:

| Keyword | What it holds |
|---|---|
| `&ALPHABET` | all 256 characters in order |
| `&LCASE`, `&UCASE`, `&DIGITS` | the lower case letters, the upper case letters and the digits |
| `&MAXINT` | the largest integer |
| `&ERRTYPE` | the number of the last error |
| `&STNO`, `&LASTNO` | the number of this statement, and of the one executed before it |
| `&STCOUNT`, `&STFCOUNT` | the number of statements executed, and of those that failed |
| `&FNCLEVEL` | the number of calls that have not yet returned |
| `&RTNTYPE` | how the last function returned, `RETURN`, `FRETURN` or `NRETURN` |

## Input and output

Each use of the variable `INPUT` reads a line, and each assignment to `OUTPUT` writes one.
Assign `INPUT` to another variable to use the same line twice.

| Variable | Unit | Where it goes |
|---|---|---|
| `INPUT` | 5 | the lines after `END` in the program's file, or the console when there are none |
| `OUTPUT` | 6 | the console |
| `PUNCH` | 7 | the paper-tape punch |

The start line can give any of these units another file.
`INPUT` fails at the end of its file.

### Other files

`INPUT` and `OUTPUT` as functions connect a variable to a unit.
The start line can name the unit's file, or the fourth argument can.
Both functions fail when the file does not open.

```snobol
        OUTPUT(.OUT,10,,'notes.txt')            :F(NOFILE)
        OUT = 'FIRST LINE'
        OUT = 'SECOND LINE'
        ENDFILE(10)
        OUTPUT(.OUT,10,'A')                     :F(NOFILE)
        OUT = 'ADDED LATER'
        ENDFILE(10)
        INPUT(.IN,10)                           :F(NOFILE)
READ    LINE = IN                               :F(DONE)
        N = N + 1
        OUTPUT = N ' ' LINE                     :(READ)
DONE    OUTPUT = N ' LINES'                     :(END)
NOFILE  OUTPUT = 'THE FILE DID NOT OPEN'
END
```

This prints:

```
1 FIRST LINE
2 SECOND LINE
3 ADDED LATER
3 LINES
```

- When the unit is left out or is 0, `INPUT` uses unit 5 and `OUTPUT` uses unit 6.
- The third argument of `INPUT` is the longest line to read.
  The rest of a longer line is dropped.
- The third argument of `OUTPUT` is `'A'` to add to the end of the file, or `'T'` to write no new line after each
  value.
  `OUTPUT(.ASK,6,'T')` makes `ASK` a variable for prompts.
  It can also be a width such as `80` or `'(80A1)'`, which is accepted and not used.
- A unit keeps its file after `ENDFILE`, and the next `INPUT` or `OUTPUT` opens it again.
- `REWIND(5)` returns to the line after `END`.
  `REWIND` does nothing to the console, paper tape, a telnet line or the printer.
- A program can use up to 9 units in addition to 5, 6 and 7, and can connect 21 names in addition to `INPUT`, `OUTPUT`
  and `PUNCH`.

`OUTPUT` of an array, a pattern or another value that is not text prints its type, such as `PATTERN` or `ARRAY('2,3')`.
Error messages and the statistics always go to the console.

A program with input and output on a telnet line waits until the line is connected.
The end of the connection is the end of the input.

## The additions of SPITBOL

`CHAR`, `ORD`, `LPAD`, `RPAD`, `SUBSTR`, `REVERSE`, `BREAKX`, `&LCASE`, `&UCASE`, `&DIGITS` and `&MAXINT` are additions.
The following forms are also additions, and can be anywhere in an expression, in parentheses:

| Form | What it does |
|---|---|
| `(A, B, C)` | Gives the first of these expressions that does not fail. The ones after it are not evaluated |
| `(X = V)` | Assigns V to X, and gives V |
| `(S ? P)` | Matches S against P, and gives the part of S that P matched. Fails when P does not match |
| `(S ? P = V)` | Replaces what P matched in S with V, and gives the new value of S |

```snobol
        LINE = 'ROOM 101'
        OUTPUT = (LINE ? SPAN(&DIGITS))
        OUTPUT = 'I IS ' (I = 5) ' AND THEN ' (I = I + 1)
        OUTPUT = (GT(I,10) 'LARGE', GT(I,5) 'MEDIUM', 'SMALL')
        OUTPUT = LPAD(I,4,'0') ' ' REVERSE('ABC') ' ' SUBSTR('SNOBOL4',2,4)
END
```

This prints:

```
101
I IS 5 AND THEN 6
MEDIUM
0006 CBA NOBO
```

Other additions are in files to include, in the *Samples* directory:

| File | Functions |
|---|---|
| *sort.inc* | `SORT(A,C)` returns the rows of a table or an array in order, by its column C or by the field C of its items. `RSORT(A,C)` returns them in the opposite order |
| *compare.inc* | `LEQ`, `LNE`, `LLT`, `LLE` and `LGE` compare two strings, as `LGT` does |
| *vdiffer.inc* | `VDIFFER(A,B)` returns A when A and B differ, and fails when they do not |
| *sqrt.inc* | `SQRT(X)` returns the square root |

The first lines of each file describe its functions.
Copy a file to the directory of the program that includes it.
For a program on the PDP-1, that is the emulator's working directory.

`SORT` takes about 14 seconds for 50 rows on the PDP-1.

## Finding a mistake

### Errors in compiling

A statement with an error is printed with a mark at the place where the error was found.

```
        X = 5+3
             ^
*** ILLEGAL CHARACTER IN ELEMENT
```

Here the `+` needs a blank on both sides.

The program still runs, up to the first statement with an error, where it stops with error 28.
After more than 50 errors snobol stops with error 26.

| Message | The usual cause |
|---|---|
| `ILLEGAL CHARACTER IN ELEMENT` | an operator without a blank on both sides |
| `BINARY OPERATOR MISSING OR IN ERROR` | two values without a blank between them |
| `ERRONEOUS OR MISSING BREAK CHARACTER` | a parenthesis or a subscript that is not closed |
| `IMPROPERLY TERMINATED STATEMENT` | an operator with no value after it |
| `ERROR IN GOTO` | a goto that is not closed, or two gotos for the same case |
| `UNCLOSED LITERAL` | a string without its second quote |
| `ERRONEOUS INTEGER`, `ERRONEOUS REAL NUMBER` | a number that is too large |
| `ERRONEOUS SUBJECT` | `=` with nothing before it |
| `ERRONEOUS LABEL` | a label that does not start with a letter or a digit |
| `PREVIOUSLY DEFINED LABEL` | a label that is used twice |
| `STATEMENT TOO LARGE` | a statement that compiles to more than 512 words. Divide it into two |

### Errors in running

```snobol
        X = 'TWO'
        OUTPUT = X + 1
END
```

This prints:

```
ERROR 1 IN STATEMENT 2 AT LEVEL 0
ILLEGAL DATA TYPE
```

The level is the number of function calls that have not returned.
Use `-LIST` to see the number of each statement.

Set `&ERRLIMIT` to let a program continue after an error.
A statement with an error from 1 to 16 then only fails, and `&ERRLIMIT` is reduced by 1.
The other errors always end the program.

```snobol
        &ERRLIMIT = 10
        OUTPUT = 1 / 0                          :S(END)
        OUTPUT = 'THAT WAS ERROR ' &ERRTYPE
END
```

This prints:

```
THAT WAS ERROR 2
```

| Error | Message | The usual cause |
|---|---|---|
| 1 | `ILLEGAL DATA TYPE` | text where a number is needed, or an array where text is needed |
| 2 | `ERROR IN ARITHMETIC OPERATION` | a division by 0, or a result that is too large |
| 3 | `ERRONEOUS ARRAY OR TABLE REFERENCE` | a subscript of something that is not an array or a table |
| 4 | `NULL STRING IN ILLEGAL CONTEXT` | `$X` when X is null |
| 5 | `UNDEFINED FUNCTION OR OPERATION` | a call of a function that `DEFINE` has not defined |
| 6 | `ERRONEOUS PROTOTYPE` | a wrong first argument of `DEFINE`, `DATA` or `ARRAY` |
| 7 | `UNKNOWN KEYWORD` | a keyword that does not exist |
| 8 | `VARIABLE NOT PRESENT WHERE REQUIRED` | an assignment to a value, or to a keyword that can only be read |
| 9 | `ENTRY POINT OF FUNCTION NOT LABEL` | a function whose first label does not exist |
| 10 | `ILLEGAL ARGUMENT TO PRIMITIVE FUNCTION` | an argument that has the right type and a wrong value |
| 11 | `READING ERROR` | a file that cannot be read or written |
| 12 | `ILLEGAL I/O UNIT` | a unit that is not from 1 to 99 |
| 13 | `LIMIT ON DEFINED DATA TYPES EXCEEDED` | does not occur |
| 14 | `NEGATIVE NUMBER IN ILLEGAL CONTEXT` | `LEN(-1)`, for example |
| 15 | `STRING OVERFLOW` | a string longer than `&MAXLNGTH` |
| 16 | `OVERFLOW DURING PATTERN MATCHING` | a match with too many alternatives left to try |
| 17 | `ERROR IN SNOBOL4 SYSTEM` | does not occur |
| 18 | `RETURN FROM LEVEL ZERO` | a goto to `RETURN` outside of a function |
| 19 | `FAILURE DURING GOTO EVALUATION` | an expression in a goto that fails |
| 20 | `INSUFFICIENT STORAGE TO CONTINUE` | a program with more data than fits |
| 21 | `STACK OVERFLOW` | a function that calls itself without end |
| 22 | `LIMIT ON STATEMENT EXECUTION EXCEEDED` | a loop without end, or `&STLIMIT` is too low |
| 23 | `OBJECT EXCEEDS SIZE LIMIT` | an array that is too large, too many functions or connected names, or files included too deep |
| 24 | `UNDEFINED OR ERRONEOUS GOTO` | a goto to a label that does not exist |
| 25 | `INCORRECT NUMBER OF ARGUMENTS` | too many arguments for a function that is not the program's, or too many subscripts |
| 26 | `LIMIT ON COMPILATION ERRORS EXCEEDED` | more than 50 statements with errors |
| 27 | `ERRONEOUS END STATEMENT` | `END` followed by something that is not a label |
| 28 | `EXECUTION OF STATEMENT WITH COMPILATION ERROR` | a statement that was printed when it was compiled |
| 29 | `ERRONEOUS INCLUDE STATEMENT` | `-INCLUDE` without a name in quotes |
| 30 | `CANNOT OPEN INCLUDE FILE` | the file does not exist |

### Tracing

```snobol
        DEFINE('FACT(N)')                       :(START)
FACT    FACT = LE(N,1) 1                        :S(RETURN)
        FACT = N * FACT(N - 1)                  :(RETURN)
START   &TRACE = 100
        TRACE('FACT','FUNCTION')
        TRACE('F','VALUE')
        F = FACT(2)
END
```

This prints lines such as these, each with its time:

```
    STATEMENT 7: LEVEL 0 CALL OF FACT(2),TIME = 0
    STATEMENT 3: LEVEL 1 CALL OF FACT(1),TIME = 0
    STATEMENT 2: LEVEL 1 RETURN OF FACT = 1,TIME = 0
    STATEMENT 3: LEVEL 0 RETURN OF FACT = 2,TIME = 0
    STATEMENT 7: F = 2,TIME = 0
```

Each line takes 1 from `&TRACE`, and nothing is traced when `&TRACE` is 0.

| Type | What is traced |
|---|---|
| `VALUE` | each new value of a variable, an item or a field |
| `CALL`, `RETURN` | each call of a function, or each return |
| `FUNCTION` | both |
| `LABEL` | each goto to a label |
| `KEYWORD` | each change of `ERRTYPE`, `FNCLEVEL`, `STCOUNT` or `STFCOUNT` |

- The third argument is the name to print for an item or a field, as in `TRACE(.A<3>,'VALUE','A<3>')`.
- The fourth argument is a function of the program that is called in place of printing the line.
  Its two arguments are the name and the third argument.
- `STOPTR('F','VALUE')` ends a trace.
- `&FTRACE = 100` traces the calls and returns of every function of the program.

### Printing the variables

`DUMP(1)` prints each variable that is not null.
`&DUMP = 1` prints them in the order of their names when the program ends, and then the keywords.
This also works after an error and after ^C.

### The statistics of a run

`-s` in the start line prints these at the console when the program ends:
- The time to compile and the time to run, in milliseconds.
- The statements executed, and how many of them failed.
- The arithmetic operations and the pattern matches.
- The collections of unused storage.
- The lines read and written.
- The average time of a statement.

## How long a program takes

These are the times of some statements on the PDP-1.
A, B and C hold integers, and S holds 10 characters.

| Statement | Milliseconds |
|---|---|
| `:(L)` | 1.0 |
| `A = B` | 1.2 |
| `LT(C,B)` | 1.7 |
| `A = SIZE(S)` | 1.7 |
| `A = B + C` | 2.0 |
| `S 'CD'` | 4.0 |
| `A = S S` | 5.3 |
| `A = F(B)`, for a function of the program with one statement | 6.5 |
| `S BREAK('J')` | 12 |
| `S LEN(1) . X` | 20 |

A pattern that is written in a statement is built each time that the statement is executed.
Assign a pattern to a variable once to save that time.

These are the times of some samples, from the start line to the end of the program:

| Program | Seconds |
|---|---|
| `words.sno` | 4 |
| `tree.sno` | 4 |
| `names.sno` | 9 |

A program uses more storage as it runs, and unused storage is collected when it is full.
Most collections look only at the newest storage, and take about a tenth of a second.
A collection of all storage takes about 0.3 seconds in a small program, and 1.4 seconds in one with 200 variables of
40 characters each.
A program with little free storage collects often and runs slowly.

`COLLECT()` returns the words that are free.
A string takes 2 words and one more for every two characters.
A variable takes 7 words and its name.

The largest statement compiles to 512 words, a program can define about 130 functions and fields.
The values and calls of a program that calls itself have a stack of 3,000 words.

## Differences from the book

Left out:
- `LOAD`, which called FORTRAN routines, and `BACKSPACE`.
- The formats of FORTRAN for `OUTPUT`, except those that only set a width.

Different:
- An integer has 36 bits.
- The characters are ASCII, and `LGT` uses their order, with the digits before the letters.
- Lower case letters in names are the same as upper case, unless `-CASE 0` turns this off.
- `~` and `\` are the negation operator, `[` and `]` can be used for `<` and `>`, `!` for `|`, and `^` for `**`.
- A real is printed with up to 7 digits and never with an exponent.
- A normal end prints nothing.
  The statistics are printed only when the start line has `-s`.
- The program is listed only after `-LIST`.
- Files have names, given in the start line or in the fourth argument of `INPUT` or `OUTPUT`.
- `INPUT` reads the console when no lines follow `END`.
- A line that is read has its actual length, not 80 characters.
  A line that is written is one line regardless of its length.
- All columns of a line are part of the program, including columns 73 to 80.
- `DATE()` has the order month, day, year.
- `OPSYN` cannot change the operators `.`, `*`, `~` and `&` before a value, and cannot give their meanings to another
  operator or function.
  This is also true of `.` and `$` between two values and `@` before one.
- A real is accepted where strings are joined, in a match, in output and by `CONVERT`.
  It is error 1 in the argument of a function that needs an integer or a string, and in a subscript.
- 0 raised to a power above 0 is 0, and a number below 0 can be raised to an integer power.

## The samples

The *Samples* directory in *Tools/SNOBOL* has these programs.
Copy one to the emulator's working directory, with any file that it includes, and type its start line at the prompt.

| Start line | What the program does | What it shows |
|---|---|---|
| `hello.sno` | Asks for names and greets each one | a prompt, and the console as input |
| `words.sno` | Counts the words after its `END` line | patterns, a table, data in the program's file |
| `number.sno 10=number.sno 11=number.lst` | Copies a file and numbers its lines | units and files |
| `calc.sno` | Works out expressions that you type, such as `(12+30)*2 - 7` | a pattern that uses itself, `EVAL` and `&ERRLIMIT` |
| `names.sno` | Sorts names by their last word | *sort.inc* and the additions of SPITBOL |
| `tree.sno` | Lists the words after its `END` line in order | `DATA`, and functions that call themselves |
| `mean.sno` | Prints the mean and the standard deviation of some numbers | real numbers and *sqrt.inc* |
| `trace.sno` | Works out factorials | tracing and `&DUMP` |
| `doctor.sno` | Talks with you about yourself | expressions that are evaluated later, and an array of rules |

`hello.sno`, `calc.sno` and `doctor.sno` read the console until a line that holds only `/*`.
