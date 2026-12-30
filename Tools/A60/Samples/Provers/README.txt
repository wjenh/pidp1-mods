Three theorem provers in ALGOL 60.
Each proves statements of first-order logic with variables and quantifiers
by a method developled  the 1960's.
These expect a60 to have already been installed.
To compile them all, just type:

make

wangSolver.a60 the original classic the following were based on
resolve.a60    resolution with a set of support, Wos, Robinson and Carson, 1965
prawitz.a60    after Prawitz's "An Improved Proof Procedure", 1960
maslov.a60     Maslov's inverse method, 1964

THE WANG SOLVER

The Wang solver has two test sets, a short one, wang-tests.txt and the full 200 cited in the original paper.
It can be run from linux or the pidp-1 as shown below.

Note that it prints over 4800 lines of results.\
You can edit wangSolver.a60 and change the values of proof and show to control how much you see,
read the comments at the beginning of the file.

You can also run the entire set on the pidp-1:\
a60 -O -wait -timing -channel 0=ufs:/opt/pidp1-mods/Tools/A60/Samples/Provers/wang-all-tests.txt wangSolver.a60

Start it then connect via telnet and see the results.

THE REST

They include terms.a60, clauses.a60 and formulas.a60.
Each prints on the console, the typewriter with sense switch 6 on
and a telnet connection to port 2030 with it off.
These can also be compiled with -linux to run on Linux:

a60 -linux -O resolve.a60
./resolve < group.txt

You can also run the entire set on the pidp-1:\
a60 -O -wait -timing -channel 0=ufs:/opt/pidp1-mods/Tools/A60/Samples/Provers/all.txt resolve.a60

Start it then connect via telnet and see the results.

The programs say what they take from the papers and what is new in their comments.
Prawitz's paper was not available.
His method is as two histories describe it.

STATEMENTS

A statement is one line of at most 127 characters.

axiom F      Assumes the formula F.
support F    Assumes F and puts it in the set of support.
             This is an axiom to prawitz and maslov.
goal F       Proves F from the axioms.
             The axioms stay for the next goal.
prove        Looks for a contradiction in the axioms, with no goal.
list         Prints the axioms as the prover holds them.
limit n      Sets the most comparisons of two terms in a search, 1 to 99999.
             It is 20000 unless set.
new          Forgets everything.
quit         Ends the program.
* text       Is a comment.

FORMULAS

P(a,f(x))    a predicate with its terms
~  not       not
&  ^  and    and
|  or        or
->  implies  implies, which groups to the right
<->  iff     if and only if
all x y. F   F is true for all x and y
ex x. F      there is an x for which F is true

The signs are in the order that they bind, not first.
A quantifier reaches as far to the right as it can.
Names are letters and digits, and begin with a letter.
A name that begins with u, v, w, x, y or z and is under no quantifier
stands for everything, as if the formula began with an "all" for it.
The typewriter has no &.

RESULTS

A name with an apostrophe is something the prover made.
In "all x. ex y. R(x,y)" the y depends on the x, and the prover writes it y'(x).

resolve prints clauses, rows of literals with "or" between them.
Each line names the two lines it came from, or one line if two of its
literals were made alike.
The proof ends with "nothing", a contradiction.

prawitz prints the clauses with the terms it found.
They cannot all be true, whatever is chosen for the predicates.

maslov prints the theorem as lines, of which one must be true.
A line has one or more parts, which must all be true.
The proof is of sets of parts that cannot all be false, and ends with the empty set.

"Not proved" is followed by the reason.
Only "there is no proof" means that the goal does not follow from the axioms.
"Nothing is left to try with this support" can also mean that the axioms
contradict each other.
Give each of them by "support" to find that contradiction.

CHOOSING A PROVER

resolve is the best of the three on all but the smallest problems.
Which axioms have support matters.
Give by "support" those that are special to the problem, and by "axiom" those
that are always true, such as the laws of a group.
prawitz is often the quickest on a small problem, and fails suddenly on a larger one.
maslov needs no choice of support, and finds a contradiction in the axioms
that resolve can miss.
It is the slowest on a larger problem.

PROBLEMS

socrates.txt   the oldest one
sets.txt       Russell's set of all sets that are not members of themselves
order.txt      three small theorems on relations
maslov.txt     the example of Maslov's paper
group.txt      if every square in a group is the identity, the group is commutative.
               This is Example 1 of the set of support paper.
               resolve proves it in about two and a half minutes.
               It is too much for prawitz, and takes maslov far longer.
