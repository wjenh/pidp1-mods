## Using the additional PDP-1D instructions

Quite a few new instructions were added for the PDP-1D, mostly for #45, the BBN timesharing machine.\
Some are useful and are implemented.\
**Ad1** has the mnenmonics for these built in.

These can be enabled or disabled in the /opt/pidp1-mods/pdp1.config file.

## Skip instructions

- sni 644000 skip the next instruction if IO is not zero
- szi 654000 skip the next instruction if IO is zero

## Operate instructions

As with all operate instructions, these can be combined in one instruction.\
If combined, they are done in the order below, first to last.

- cmi 770000 complement IO
- lia 760020 load IO from AC
- lai 760040 load AC from IO
- lsw 760060 swap AC and IO, combines lai and lia
- swp 760060 same instruction as lsw, just a different name

## Special operate instructions

If combined, they are done in the order below, first to last.

- scf 0740040 special clear flags, pf1-6 are cleared
- sci 0740100 special clear IO, IO is cleared
- ifi 0742000 bitwise or pf1-6 with IO bits 12-17, put in pf
- iif 0744000 bitwise or IO bits 12-17 with pf1-6, put in IO
- ida 0740400 index AC, add 1 to AC

Combining ifi and iif will save a copy of IO, bitwise or with pf, then bitwise or pf with the saved copy of IO.\
Using scf or sci before the corresponding ifi or iif will effectively set the destination, nor or into it.

Using both at once with ifi or iif probably makes no sense.

## Restrict mode

This is the memory protection of Stanford's PDP-1D, used by its timesharing executive.\
It is enabled by all1D.\
With all1D off, these two IOTs do nothing.

- erm 720065 enter restrict mode, protecting the banks given in IO
- lrm 720064 leave restrict mode, nothing is protected

Before erm, IO holds the banks to protect: IO bit 0 (400000) protects bank 0, bit 1 bank 1,
and so on to bit 15 for bank 15 (17 octal).\
Bits 16 and 17 are ignored.

In restrict mode, any of these does nothing at all, and requests a sequence break on channel 16:

- an IOT, including eem and lem, and erm and lrm themselves
- a hlt, including one combined with other operate bits
- an illegal opcode
- a reference to a protected bank: an instruction fetch, an indirect word, an operand, a store,
  the 100 that cal uses, or the target of an xct

Nothing at all means AC, IO, memory and the skip are as they were before the instruction.\
The saved PC is the address after the instruction, or after the word whose fetch was protected.\
The break does not need channel 16 to be enabled with asc, but it is only taken once sequence
breaks are on (esm); until then it is held and the program runs on, the instruction skipped.\
With the single-channel break system, the one channel takes it.

Restrict mode is suspended while any break level is active, so the executive runs as break
routines and is not restricted.\
It gives erm, then returns to the user with the usual jmp i from bank 0.\
The return itself is not restricted, even with bank 0 protected; restriction starts again with the
user's first instruction.\
The executive sets the user's extend mode through bit 1 of the return word, since eem is an IOT.

Restrict mode is also turned off by the Start, Examine, Deposit and Read In switches, and at power
on.\
The data channels (drum, Type 340, disk, microtape) and the debugger are never restricted.

For **am1**, erm and lrm are defined in the include file `RESTRICT/restrict.ah`.
