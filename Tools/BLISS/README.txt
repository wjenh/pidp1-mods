bliss is a compiler for BLISS-18, Common BLISS for the PDP-1's 18-bit word size and 1's complement arithmetic.
It needs c1 and am1.

Building bliss:

Just type:
make

If you want bliss installed in /opt/pidp1-mods/bin and in /usr/local/bin as other pidp1-mods bins are:

make install

You might be asked for your password for the su needed.
It can be uninstalled similarly:

make uninstall

Samples has example programs.
Lib has the run-time library and the files that a program can require.

UsingBLISS.md in the Docs directory describes the compiler.
