Sample BLISS-18 programs.
These expect bliss to have already been installed.
To compile them all, just type:

make

hello.bli   the first program
primes.bli  a sieve in a BITVECTOR, and a loop that has a value
queens.bli  recursion, the eight queens
words.bli   the CH$ functions, and a table with a STRUCTURE and FIELDs
macros.bli  tables made by iterative and keyword macros
desk.bli    a desk calculator, with SIGNAL and ENABLE for its errors
bits.bli    parts of a word, MACHOP, and a routine in the am1 file ones.am1
ticks.bli   a routine that the clock's sequence break calls
star.bli    a drawing on the Type 30 display

All but star print on the console, which is the typewriter with sense switch 6 on
and a telnet connection to port 2030 with it off.
Star draws until sense switch 1 is on.

UsingBLISS.md in the Docs directory describes the compiler.
