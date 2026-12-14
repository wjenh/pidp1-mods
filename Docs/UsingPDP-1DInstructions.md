# Using the additional PDP-1D instructions

Quite a few new instructions were added for the PDP-1D, mostly for #45, the BBN timesharing machine.\
Some are useful and are implemented.\
**Ad1** has the mnenmonics for these built in.

These can be enabled or disabled in the /opt/pidp1-mods/pdp1.config file.

Updated 14-Dec-2026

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
- idc 0741000 step AC as a byte pointer, one character on, see Character instructions below

Combining ifi and iif will save a copy of IO, bitwise or with pf, then bitwise or pf with the saved copy of IO.\
Using scf or sci before the corresponding ifi or iif will effectively set the destination, nor or into it.

Using both at once with ifi or iif probably makes no sense.

## Character instructions

These handle 6-bit characters, three to a word, through a byte pointer whose address is in
the address field, as usual.\
They are enabled by all1D.\
With all1D off, lch, dch, and idc are illegal opcodes.

A byte pointer is one word:

- bits 0-1, the character number: 1, 2 or 3; 0 is equivalent to 1.\
  Character 1 is bits 0-5 of the word, character 2 bits 6-11, character 3 bits 12-17.
- bits 2-17, the address of the word holding the character.

The instructions:

- lch 120000 load character: AC bits 0-5 get the character, and the rest of AC is cleared
- dch 140000 deposit character: AC bits 0-5 replace the character, the word's other characters
  are kept, then AC is rotated left 6 bits, so three dch store AC's three characters in turn.
- idc 741000 step AC as a byte pointer, just as automatic mode steps a memory pointer.

The address in lch and dch is always the address of the byte pointer, not of the character.\
The i bit does not indirect, it selects automatic mode:
- Without i, the pointer is used as it is, and not changed.
- With i, the pointer is incremented first, stored back, and then used.

Stepping moves to the next character, 1 to 2, 2 to 3, and 3 to character 1 of the next word.\
A character number of 0 steps to character 1 of the same word, so a pointer holding just an
address starts at that word's first character.\
The address carries through all 16 bits, into the next bank.\
For example, `law i 1`, `add p`, `idc`; `idc` moves the pointer p back one character.

With extend mode on, the pointer's 16 bits are the address, in any bank.\
With extend mode off, the pointer is read as an ordinary indirect word: bits 6-17 are the address
in the instruction's own bank, and if bit 5 is set that address is another indirect word, etc.\
The last word of such a chain is the byte pointer, the one stepped and stored back.\
With extend mode off, a pointer wraps within its bank but bit 5 is still in effect and is treated as an
indirect through location 0,

Each lch and dch takes three cycles, 15 us, with or without i, like an indirect lac.\
An automatic lch or dch steps its pointer exactly once, whatever sequence breaks or data channels
come during it.
A break requested during it is taken after it.

## Restrict mode

This is the memory protection of the Stanford PDP-1D.\
It is enabled by all1D.\
With all1D off, these two IOTs do nothing.\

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
- an automatic lch or dch whose byte pointer is 6X7777: character 3 of the last word of a bank,
  whatever bits 2-5 hold, which would step into the next bank

Nothing at all means AC, IO, and memory are unchanged, and the instructions are not executed. 
There is one exception: an automatic lch or dch whose character word is in a protected bank has
already stepped its pointer and stored it back, so the pointer is left one character advanced.\
The saved PC is the address after the instruction or after the word whose fetch was protected.\
The break does not need channel 16 to be enabled with asc, but it is only taken once sequence
breaks are on.
Until then it is held and the program continues and the instruction is skipped.\
With the single-channel break system, the break will be at location 0 as usual.

Restrict mode is suspended while any break level is active.
Break routines operate as if no restrictions are in effect.\
An erm must be given before the return to the normal code via the usual jmp i from bank 0.\
The return itself is not restricted even with bank 0 protected.
Restriction starts again with the first instruction after the return.\
The break routines set the user's extend mode through bit 1 of the return word since eem is an IOT.

Restrict mode is also turned off by the Start, Examine, Deposit and Read In switches and at power on.\
The data channels and the debugger are never restricted.

For **am1**, erm and lrm are defined in the include file `RESTRICT/restrict.ah`.\
lch, dch and idc are built into am1, and `lch i p` is automatic mode.\
Being built in, they cannot be used as labels or other names.
