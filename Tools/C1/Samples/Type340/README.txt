This directory contains demo programs for the Type 340 display.
Each compiles with c1 alone, and make builds them all.

tictactoe.c is tic-tac-toe played with the lightpen.
It is a good example of building and changing display lists while they run.

cube.c, cube3.c and bounce.c are C versions of the am1 demos of the same
names in the distributed FunStuff/Type340Demos directory.

cube.c is a wireframe cube tumbling about two axes.
Its 128 frames are computed at start-up in fixed point, then each is
copied into a display list and run in turn.

cube3.c is a cube you turn by dragging a lightpen target.
Every vertex is computed live from a rotation matrix.
The pen hit is taken by a sequence break handler, #pragma interrupt,
and the multiplies use the PDP-1's mul instruction through __asm.

bounce.c is a ball bouncing under gravity.
The low 8 test switches set gravity, and all off gives the built-in value of 2.
They are read at the start of each run of bounces.

betterRotate.c is a C version of a blend of the am1 rotate and programSelector programs.
It lists the runnable programs on the drum, then lets you select as many as want for it to cycle through.
Like those, it lives in bank 1 and can be restarted at 010100 if you want to make new selections.
