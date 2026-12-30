Sample ALGOL 60 programs.
These expect a60 to have already been installed.
To compile them all, just type:

make

hello.a60      the first program

manboy.a60     Donald Knuth's "man or boy" test using k=10
ackermann.a60  recursion, Ackermann's function
gps.a60        a matrix product in one statement by nested calls with parameters by name
primes.a60     a sieve, with an array whose size is found at runtime
jensen.a60     Jensen's device, a parameter by name
queens.a60     recursion, the eight queens
eigen.a60      Rutishauser's Cyclic Jacobi Eigenvalue algorithm
shunting.a60   Dijkstra's Shunting-Yard algoritm
qs.a60         Hoare's Quicksort

table.a60      a table laid out by formats
guess.a60      a game, with READ and its labels
records.a60    a file of records on the drum
bits.a60       slices, definitions, and am1 inside a procedure
rose30.a60     a curve on the Type 30 display
bounce340.a60  a moving box on the Type 340 display
star.a60       a drawing on the plotter

Each prints on the console, which is the typewriter with sense switch 6 on
and a telnet connection to port 2030 with it off.

These can also be compiled with -linux to run on Linux:
ackermann, gps, guess, hello, jensen, manboy, primes, queens and table.

Manboy also needs -stack 20000, or -native in place of -linux.
Bits has am1 instructions and the others use devices that Linux does not have.

The real winner? Manboy13.
This is manboy with k=13, something there is no recorded history of any 1960's computer managing.
It requires -stack 33600 -callstack 22000 to work.

Provers has 4 classic theorem proving programs.\
Jaz164 has Zonneveld's orbital prediction program.

UsingA60.md in the Docs directory describes the compiler.
