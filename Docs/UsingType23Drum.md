# Using the Type 23 Parallel Drum

This document describes how to use the Type 23 paralell drum in your application.
The DEC document *H-23_parallelDrum_jul64.pdf* is a useful companion, although it does
have some significant errors in the IOT section.
This documentation is correct.

Updated 18-Dec-2026\
Memory crosspoint interaction added

## What is the Type 23 Parallel Drum?

The original drum was a 32 track add-on mass-memory unit for the PDP-1.
Each track contained 4096 words, the same size as a core memory bank.
It could do a simultaneous read and write of 1 to 4096 words into two different core memory banks at
a rate of one 18-bit word in each direction every 8.5 usecs, or completely save one bank and restore another
in approximately 35 milliseconds.

This replacement is implemented as a set of dyamic IOTs, IOT_61, 62, and 63 and requires no changes to the emulator
as long as it has the Dynamic IOT extension. Just copy the IOT61-63\.so files to the IOTs directory, that's it,
not even a restart is needed.

These IOTs duplicate the original behavior, even to the timing, and pass DEC's diagnostic, which is included.

## How does it work?

Just like the original drum, this implementation uses a high speed channel to handle all transfers.
It faithfully reproduces the behavior and timing (more or less) of the original.

However, there is debate as to if the Type 23 drum was ever deployed on a PDP-1, but it seems quite likely
that it was used for the BBN timesharing system implementation and probably the MIT PDP-1X.

Where the doubt enters in is that the drum has a word transfer time of 8.5 microseconds per word, but the PDP-1
memory cycle time is 5 microseconds per word.
It is unclear how the mismatch was handled.

This directly leads to the simulated timing for small transfers being off, 5 us doesn't fit 8.5 us.
However, over a large transfer the error is very small.
For all cases, the timing is computed as (total words * 8.5) / 5 PDP-1 cycles.

## How do I use it?

The programming interface is remarkably simple and easy to use.

The three IOTs are used in sequence, and the transfer starts when the third is issued.\
Two of the IOTs have an additional oprating mode.\
All contol bits are passed in the IO register.

The <DRUM>/type23drumdefs.ah> include file defines the mnemonics used here.

**WARNING!** - there is overlap between mnemonics used by the drum and those used by the DSC2 Data Communications
System. If you use both, be careful.

-IOT 61, dia, 72xx61, drum initial address \
-IOT 2061, dba, 722061, drum break address

One of these is executed first.

IO register bits
```
bit 0, 1 to enable a read
bits 1-5, the drum field to read from, 0-37 octal
bits 6-17, the drum address to start reading from and/or writing to, 0-7777 octal
```
The define *drmrd* is 0400000, bit 0.

The difference between the two is that the latter will initiate a sequence break on channel 5
when the drum address specified is reached. A dwc and dcl should then be executed.

The DEC manual gives *dba, dwc, dcl* as the sequence for a program that uses sequence breaks.
Dwc and dcl keep SBS break armed if it already is.
The break comes when the drum reaches the address and it clears busy.
The transfer starts at that same address, so normally the break arrives as it starts.
However, if the dcl came less than 250us before the drum reached the address, the break still occurs
then while the transfer would wait a full revolution with busy already clear.
The transfer then takes a second break when it ends, see Interrupts.

A *dba* on its own works too, with no transfer following it.
A *dia* issued before the break arrives cancels it, and another *dba* replaces it.

By the time the break is processed the drum will have gone a few words past the set address.
A program that wants the break ahead of a transfer can use an address purposely earlier than the real start
address, then issue a *dia* along with the remaining instructions for the actual transfer.

-IOT 62, dwc, 72xx62, drum word count

This is executed second.

IO register bits
```
bit 0, 1 to enable a write
bits 1-5, the drum field to write to, 0-37 octal
bits 6-17, the number of words to read from and/or write to the drum, 0-7777 octal
    A value of 0 means the full track, all 4096 words.
```
The define *drmwrt* is also 0400000, bit 0.

-IOT 63, dcl, 72xx63, drum core location

This is executed third.

IO register bits
```
bits 2-5, the core memory bank to read from and/or write to, 0-17 octal
bits 6-17, the address within the core memory back to begin from, 0-7777 octal
```
When this is executed the transfer begins asynchronously.

As on the original drum, the dcl first starts a 250us delay so the drum's read and write field selects
can settle and only when it ends does the drum look for the requested address (H-23 manual, p. 2-19).

The timing is generally preserved, which means there will be an approximate 8.5us delay for each
drum location that must be passed from where the drum is when the delay ends until the requested drum
address is reached, then an additional 8.5us for each word transferred.

An address the drum reaches within 250us of the dcl, about 30 words, is missed and the transfer waits a
full revolution, about 35ms.

A full 4096-word transfer waits for its address the same way.
Since it can start anywhere, the DEC manual has the program read the drum's position with dra and add
77 octal to it for the address.
This puts the address safely past the delay, avoiding an extra drum revolution.

The transfer uses the High Speed Data Channel implementation.

Also note that extended memory mode does **not** have to be enabled, the HSC bypasses that and always writes to
full 16-bit addresses.

-IOT 2062, dra, 722062, drum request address

IO register bits *returned*
```
bit 0, 1 if an error occurred
bit 1, 1 for a parity error
bit 2, 1 for transfer incomplete
bits 6-17, the current drum address, 0-7777 octal
```
An error should never occur, this is a software drum, not a hardware drum.
However, if a write to disk fails, bits 0 and 2 will be set to indicate a transfer error.

## One nonstandard IOT

While it appears that channel 5 is the original interrupt channel, there is some evidence that it
was not always true, possibly because of local modifications, a hallmark of the PDP-1.
It is also the case that the PiDP-1 emulator does not enable SBS16, although it supports it.
A new IOT has been added to address this:

- IOT 2063, dss, 722063, drum set sbs

IOT register bits set on call:
```
bit 12, 1 to enable SBS16, 0 to disable
bit 13, 1 to change the assigned interrupt channel number
bits 14-17, the new interrupt channel to use
```
On return, the IO register will contain the prior channel number

The define *drms16* is 040, bit 12.\
The define *drmsch* is 020, bit 13.

## How do I know it's done?

If you aren't using the interrupt mode, execute a cks, check status, instruction and test bit 17 of IO.
Bit 17 is the drum's busy flag.
It is 1 while a transfer is in progress, and 0 once the last word has moved.
A *dba* is the exception.
Its break clears busy when the drum reaches the indicated address as the transfer starts,
see *dba* above.

While a transfer runs, each word steals a memory cycle from the program every 8.5us, and an instruction that
needs two or more cycles, such as *lac*, *dio*, *and* or *idx*, is restarted each time, just as on the real PDP-1.
Such an instruction cannot finish until the transfer has ended and the program stalls until the transfer completes.
Only one-cycle instructions run during a transfer, IOTs such as *cks* and *dra*, operate and skip
instructions, shifts, and a direct *jmp*.

A loop waiting on busy still ends after the last word, but it runs only occasionally.
Counting its loops does not time the transfer.

With *crosspoint=on* in pidp1.config the drum works as on a PDP-1D with its memory crosspoint feature.
A transfer to or from a bank outside the CPU's current memory group does not steal a cycle from it.
A transfer to or from the CPU's group steals one cycle for each drum word, but no instruction is restarted,
it instead is just suspended.\
The groups are banks 0-3, 4-7, 10-13 and 14-17 octal.\
Docs/UsingHighSpeedChannels.md describes the crosspoint.

The drum's position from *dra* repeats every 4096 words, a full-track transfer ends where it started.

The define *CKSDRM* is 01, bit 17.

Note that this information came directly from the DEC maindec drum verification program.

A convenience macro is provided, DRUM_WAIT_READY, see the example.

## Interrupts aka Sequence Breaks

Although the drum uses sbs channel 5 or whatever was set by *dss*, it can still be used in non-SBS16 mode.
In this case, the interrupt will be to the single channel, channel 0.

SBS16 can be enabled either here or via the pidp1.config file.

As on the original drum, every transfer ends with a sequence break on the drum's channel whether it
finished or ended in error and the busy bit is cleared.
A *dba* adds its own break, so the *dba, dwc, dcl* sequence causes two, the *dba* when the drum reaches
its address, which also clears busy, then the end break.

With sequence breaks off, the end break waits and is fired as soon as they are turned on.
A program that runs its transfers with breaks off and then turns them on should issue a *cbs*
first or it will get a break it wasn't expecting.

## Halts

The drum keeps spinning while the PDP-1 is halted, but no data is transferred.
A halt is any of a *hlt*, the STOP switch, an ad1 stop, or a single step.
Continue, Start and read-in all resume a transfer in the same way.
- **Halted before the first word tranferred:** the transfer waits after the resume for the drum to come
  around to its starting address again, up to one revolution of about 35 ms.
  A full 4096-word transfer waits for its address in the same way.
  A *dba* break not yet taken also waits for its address.
- **Halted after that:** at the resume the transfer ends with its transfer error set, *dra* bits 0 and 2,
  busy clears and the end break is requested.
  Core, for a read, or the drum, for a write, holds only the words that transferred before the halt.

This means that after read-in, a transfer still pending finishes into the newly loaded program's memory.
This is the documented behavior of the actual drum system.

A power cycle is not a halt, power clear resets the drum control.

A transfer waiting for the drum or under way and a *dba* break not yet taken are dropped, and busy and the
transfer error are cleared, so nothing completes after power-on and Start.

A write during a power off leaves on the drum the words that were already transferred.

## The drum file

By default, the drum's contents live in the file */opt/pidp1-mods/pdp23drum*.
However, this can be overridden by the *drumfile* setting in the pidp1.config file.
Note that this copies the file over pdp23drum, then when the drum file is closed, pdp23drum
is copied back over the file.
Thus, pdp23drum becomes the working copy and the alternate file is not updated until the emulator
halts.

The rules are:

Copy in -\
At the first start or when a config reload names a new file, that file is copied over pdp23drum in place.
A transfer under way finishes first, and the new file is copied in at the next dcl.
Before a new file is copied in, pdp23drum is first copied back to the previous one.

Copy back -\
This happens at each halt, power off, and before another file is copied in.
It copies only when pdp23drum has changed since the last copy in or out.
The copy goes to name.tmp and is renamed over the file so a failed copy never leaves a half-written image.

You can also change *pdp23drum* from outside the emulator while the PDP-1 runs just by manually copying a file over
pdp23drum but of course that file will not be automatically updated later.

The drum reads the entire file into memory the first time it is used and transfers use that copy.
A separate thread copies the words a transfer writes to the file, so a slow disk such as an SD card
never holds up the PDP-1.

Anything still waiting to be written when the emulator exits or the drum file is changed is written first.

The drum reads the file in again at the next transfer.
A change the drum reads in is reported on the emulator's standard error.

You should make any manual copying over pdp23drum while no program is using the drum.
A transfer that writes while the change is being made may overwrite part of it, and the words the
drum wrote just before can still be on their way to the file, up to a few seconds on a busy SD card.
Changing the file while the PDP-1 is halted also works, the drum reads it in at the first
transfer after the halt.

If the drum file can't be opened, the *dra* IOT will return a transfer incomplete error code.

## An example

This code fragment shows the generic use, a read in this case:
```
    lac track            // set the drum track,field, and read mode
    sal 6s
    sal 6s
    ior field           // the drum field, the address in the track 0-4095 decimal
    ior [drmrd          // read mode
    lia
    dia                 // tell the drum the track/offset/mode
    lio count           // how many words to transfer
    dwc                 // tell the drum the count
    lio [buffer         // the buffer to read into
    dcl                 // do the transfer
    DRUM_WAIT_READY     // a macro that spins until the drum is ready
```

Writing is similar, setting the drum track in the dwc instead of the dia.
Note this uses the same drum offset as dia, it must be set there.

The purpose of this comes from the original use as a paging drum for timesharing.
Setting both read and write would write the memory to the drum on one track while simultaneously
reading into memory from the other track.

You can of course do just a read or just a write.
