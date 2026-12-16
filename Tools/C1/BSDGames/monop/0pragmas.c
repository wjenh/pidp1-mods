/* 0pragmas.c - c1's pragmas for monop, whose sources are not changed.
   Its name puts it first in *.c, and the Makefile names it first, so c1
   compiles it first.
   monop saves and restores a game in a host file, through the ufs
   device. */

#pragma device(ufs)
