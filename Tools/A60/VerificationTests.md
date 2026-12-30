# ALGOL 60 Verification & Benchmark Suite for the a60 Compiler

This document records the 'classic' verification suite run against the ALGOL 60 compiler
in the `pidp1-mods` PDP-1 environment.
The test suite spans recursive compiler torture tests, call-by-name thunks, symbolic first-order logic, 
classic 1960s sorting and parsing algorithms, and high-precision floating-point numerical integration.

A much more complete test set was used for full validation, see *Full Validation* below.

---

## Summary of Verified Benchmarks

| Program / Benchmark | Historical Origin | Core Language Features Tested | Verified Result | Execution Time |
| :--- | :--- | :--- | :--- | :--- |
| **Man-or-Boy (`k = 10`)** | D. E. Knuth (1964) | Deep recursion, static links, call-by-name thunks | `-67` (Exact) | `4.285 s` |
| **Man-or-Boy (`k = 13`)** | D. E. Knuth (1964) | Thunks and recursion at the limit of the PDP-1's memory | `-642` (Exact) | `41.640 s` |
| **Ackermann `A(3, n)` (`n = 0..5`)** | W. Ackermann (1928), in the two-argument form of R. Péter (1935) and R. M. Robinson (1948) | Deep recursion, by a function that is not primitive recursive (depth 252, since a60's tail calls use no stack) | `5, 13, 29, 61, 125, 253` | `21.248 s` |
| **8-Queens** | Classic Backtracking | Recursive search, array state backtracking | `92` solutions | `5.033 s` |
| **Jensen's Device** | J. Jensen (1960) | Call-by-name parameter evaluation with side effects | `5.187377`, `385`, `1.999969` | `1.140 s` |
| **General Problem Solver (GPS)** | D. E. Knuth & J. N. Merner, "ALGOL 60 Confidential" (CACM, 1961) | Nested calls with call-by-name parameters, a 3x3 matrix product in one statement | `(20 40 60) (26 52 78) (32 64 96)` | `1.390 s` |
| **Dijkstra Shunting-Yard** | E. W. Dijkstra (MR 35, 1961) | `switch` designators (computed `goto`), `own` persistent variables | `99`, `28` | `0.033 s` |
| **Hoare Quicksort & Find** | C. A. R. Hoare (CACM Algorithms 63-65, 1961) | Recursive divide-and-conquer, call-by-name output bounds (`I, J`) | Median `4170`, `0` out-of-order (`N = 500`) | `3.118 s` |
| **Rutishauser Cyclic Jacobi** | H. Rutishauser (1966) | 2D `real` arrays, dynamic `for` bounds, `sqrt`/`abs` rotations | Eigenvalues `8.2909, 0.2831, 1.0000, 0.4260`; Residual `0.0000` to 4 decimals | `4.943 s` |
| **Zonneveld Orbital Position** | J. A. Zonneveld (1964 Thesis) | Adaptive-step Runge-Kutta ODE integration, floating-point stability | Agrees with the thesis tables to the 7 digits of a `real`, largest difference `2.1e-7` | `153.9 s` |
| **Resolution Theorem Prover (`resolve.a60`)** | Wos, Robinson & Carson (1965) | CNF/Skolemization, trail unification, set-of-support & unit preference | All 7 first-order theorems proved (`4,711` comparisons) | `212.903 s` |
| **Wang Propositional Solver (`wangSolver.a60`), computation only** | Hao Wang, "Toward Mechanical Mathematics" (IBM Journal, 1960) | A procedure passed as a parameter, `for`-`while` loops, character input, lists packed into `integer` arrays | All `202` sequents of *Principia Mathematica* proved | `58.677 s` |

### How the programs were run

* Each program was compiled by a60 v1.4, with `a60 -O -timing -wait`. 
The Wang solver was compiled by v1.5 with the same options.
The Man-or-Boy programs also need a larger stack, see below.
* Output went to a telnet window. 
The times are the PDP-1's simulated time, and include the output.
* No program took typed input, so no time includes typing. 
The theorem prover read its problems from a host file, which `-channel` put on its input channel when it was compiled.
The Wang solver read its cards the same way.
* The sources of the Shunting-Yard, Quicksort & Find and Jacobi programs are in `Samples/`.

---

## Notable Highlights

### 1. Man-or-Boy at `k = 13` on a PDP-1
Knuth's Man-or-Boy test was specifically designed to expose flaws in ALGOL 60 implementations of recursion,
lexical scoping, and call-by-name thunks. 
No record was found of a 1960s computer completing `k = 13`. 
Each step in `k` just about doubles the stack that is needed. 
At `k = 13` the program is compiled with `-stack 33600 -callstack 22000`,
which is 55,600 of the 65,536 words of a PDP-1 with all of its memory. 
It gives the correct answer, **`-642`, in 41.64 seconds**.

### 2. First-Order Resolution Theorem Proving (`resolve.a60`)
Implementing Robinson's resolution principle (1965) together with Wos, Robinson, and Carson's
Set-of-Support strategy and PG1 unit preference, the prover converts first-order predicate logic formulas
into conjunctive normal form, performs Skolemization,
and executes trail-based unification inside a 14,000-word integer heap.

All seven test problems in the suite were proved. 
The length of each proof counts its axioms and goal as lines. 
The problems were run in this order in one session, so problems 2 and 3 were searched with the group axioms
still present. 
Run separately they take `16` and `41` comparisons.

1. **Commutativity of Groups of Exponent 2** ($x^2 = e implies ab = c to ba = c$):
Proved in 15 lines (`3,021` comparisons).
2. **Quantifier Alternation (exists x_1 forall x_2 exists x_3 exists x_4 forall x_5 ...)**:
Proved in 7 lines (`810` comparisons).
3. **Irreflexive & Transitive Relations are Asymmetric**: Proved in 7 lines (`835` comparisons).
4. **Symmetric, Transitive & Serial Relations are Reflexive**: Proved in 8 lines (`27` comparisons).
5. **Quantifier Shift (exists y forall x P(x,y) to forall x exists y P(x,y))**: Proved in 3 lines (`2` comparisons).
6. **Russell's Paradox (not exists x forall y (F(y,x) <> not F(y,y)))**: Proved in 5 lines (`14` comparisons).
7. **Classic Syllogism (`Mortal(socrates)`)**: Proved in 5 lines (`2` comparisons).

### 3. Wang's Propositional Solver, Computation Only (`wangSolver.a60`)
This is the program that Hao Wang wrote for the IBM 704 in 1958, rebuilt from the description in his paper.
Its cards, `wang-all-tests.txt`, are 202 sequents for the 200 numbered propositions of *Principia Mathematica*'s propositional calculus.

With `show := false` the solver prints nothing, so the time is that of reading the cards and finding the proofs.
**It proves all 202 in 58.677 seconds**, and a second and third run took the same time.
Since this form prints no results, a copy that counts the proofs was also run, and it reported 202 of 202.

Wang's paper gives less than 3 minutes for the calculation alone on the IBM 704, for about 220 theorems.

To repeat the test, change `show := true` to `show := false` in `wangSolver.a60` and compile it in `Samples/Provers`:

```
a60 -O -timing -wait -channel 0=ufs:/opt/pidp1-mods/Tools/A60/Samples/Provers/wang-all-tests.txt wangSolver.a60
```

### 4. Numerical Precision & Language Completeness
* **Zonneveld's 1964 Orbital Integration:** Computes the orbits of the five outer planets,
each attracted by the sun and by the other four,
from J. A. Zonneveld's *Automatic Numerical Integration* (Mathematisch Centrum, Amsterdam).
With the thesis's tolerance of `1e-4`,
the positions 500 and 1000 days after the start differ from the published ones by at most `2.1e-7`.
It tests floating-point arithmetic and a function passed by name to a Runge-Kutta procedure that chooses its own step.
* **Rutishauser's Jacobi Eigenvalue Solver:** Diagonalizes a 4 times 4 symmetric test matrix in `4.94 seconds`.
The largest element of AV - VD, the residual, prints as `0.0000`.
* **Dijkstra's Shunting-Yard & Hoare's Quicksort:** Verifies `switch` computed `goto` tables,
`own` variable persistence across calls, and call-by-name output parameters (`partition(A, M, N, I, J)`).
The partition divides at the middle element, where Hoare's Algorithm 63 takes one at random, so every run is the same.

---

## Full Validation

The programs above are of historical interest.
a60 was validated with 346 other test programs, 190 from a published test set and 156 written for a60.
All of them give the expected result.

| Test programs | Number | What they tested |
| :--- | :--- | :--- |
| **The `ercc` ALGOL 60 test set**, distributed with B. A. Wichmann's *Some validation tests for an Algol 60 compiler* (NPL Report NAC 33, 1973) | 190 | The entire language. 93 are valid and must compile, then give the right answer or stop with the right fault. 97 must be refused, with each error on the right line. |
| **Compile-time tests, written for a60** | 53 | Symbols and keywords, numbers, strings, comments, scopes, types, parameters, formats, and the error messages and their line numbers |
| **Run-time tests, written for a60** | 103 | Arithmetic, `for` loops, arrays, recursion, tail calls, call by name, procedure, label and switch parameters, `goto` out of blocks and procedures, `own` variables, files, READ and WRITE, the Burroughs additions, `long real`, `include`, `external`, `asm`, interrupt procedures, devices and run-time faults |

The compiler was also given more than 2,000 programs that prematurely ended at various points
and programs that nested far too deeply, all had to end normally correctly reporting the errors.
The three theorem provers were run on 23 problems and 1,800 random ones, and a separate program checked their proofs.

### The reference oracle

The reference was **GNU MARST 2.8**, an independent ALGOL 60 compiler that translates ALGOL 60 to C.
It was used in three ways:

1. **Accept or refuse.** MARST was given all 190 programs of the `ercc` set, and its verdict was compared
with the expected one.
They agree on 184.
The other six were each examined, and the reason was recorded.
Most come from a limit of the PDP-1 or of MARST.
2. **Answers.** The expected answers of the `ercc` set came from its documentation and from MARST.
28 of the run-time tests were also compiled and run by MARST, which had to give the same answers as a60.
3. **Larger programs.** The three theorem provers and the Wang solver gave the same output from MARST as from a60.

MARST was a second opinion.
The final authority was the Modified Report on ALGOL 60.
The other 75 run-time tests are ones that MARST cannot check, mostly because they use a60's additions
to the language or end with one of a60's fault messages.
Their expected results were worked out separately.

### Where the tests were run

* **On Linux:** a60 translates ALGOL to C, which `c1` then compiles for the PDP-1.
For most tests the same C was compiled with gcc and run on Linux, which is much faster.
This ran all 93 valid `ercc` programs and 93 of the run-time tests.
* **On the PDP-1 emulator:** 62 of the run-time tests and six of the `ercc` programs were run for what depends
on the machine such as `real` arithmetic, addresses, stacks, input and output, devices, and interrupts.
One `ercc` program, `at55`, is too large for a PDP-1 memory bank and was run only on Linux.

The full set was run while the compiler was being developed.
After each later change, the tests that the change could affect were run again.
The tests include deliberately wrong expectations, to show that a failure would be reported.
