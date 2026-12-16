/* 0pragmas.c - c1's pragmas for tetris, whose sources are not changed.
   Its name puts it first in *.c, and the Makefile names it first, so c1
   compiles it first.
   tetris keeps its high scores in a host file, through the ufs device, as
   records of ints written by fwrite.
   The pragma opens every host file binary, which keeps each char's 9th
   bit. */

#pragma device(ufs(binary))
