a60 is an ALGOL 60 compiler for the PDP-1.
It needs c1 and am1.
With -linux, a60 uses gcc to make a program that runs on Linux.
-native does the same without the PDP-1's limits on memory.

Building a60:

Just type:
make

If you want a60 installed in /opt/pidp1-mods/bin as other pidp1-mods bins are:

make install

Samples has example programs.
Its Provers directory has some classic theorem proving programs from the 1960's.
Its Jaz164 directory has Zonneveld's orbital prediction program from his thesis.

UsingA60.md in the Docs directory describes the compiler.
