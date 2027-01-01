snobol is SNOBOL4 version 3.11 for the pidp1-mods PDP-1.
It compiles a program and runs it on the PDP-1.
The same source also creates a Linux version that runs identically.

The Linux command needs only gcc and make.
Making the two rim tapes for the PDP-1 need c1 and am1.

Building snobol:

Just type:
make

If you want the command installed in /opt/pidp1-mods/bin and the tapes in /opt/pidp1-mods/tapes:

make install

snobol.rim has the most room for a program.
snobolg.rim has less, but adds the drum, microtape, telnet lines, and the line printer.

Samples has example programs.

UsingSnobol.md in the Docs directory describes how to use it.
