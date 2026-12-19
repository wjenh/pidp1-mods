# Using High Speed Channels

This document describes using the Type 19 High Speed Channel emulation.

This is version 2.7

Edit date 18-Dec-2026\
Add 4x4 crosspoint switch details, major cleanup.

## What is it?

The High Speed Channels were a hardware addition that allowed direct memory transfers by devices
such as the drums, mag tape drives, etc.
It could perform both a read and a write in one cycle and transfer up to 4096 words in one request.

It provided three independent channels that had priorites.
Channel 1 was the highest priority, 3 the lowest.
Priority was resolved each memory cycle.
When multiple channels had pending transfers, the higher priority one got the cycle
and the others waited.
The priority was absolute, there was no round-robin sharing.
A busy channel whose device had no word ready for transfer did not delay lower priority requests.

All of the channels had priority higher than the CPU itself.

It had no direct interface from the user side but rather was used by the hardware interfaces themselves.
It worked by 'cycle stealing', taking one 5us cycle to do a memory transfer for each word until it was done.
This was transparent to a running program, apart from the program running slower.

There was an additional piece of hardware, the Type 131 High Speed Data Control, that provided some
IOTs for allowing a user program to interact with some devices, the IBM-style magnetic tape drives used it.
It depended upon the behavior of the device hard-wired to a channel to understand its directives.
It has not been implemented.

A channel could take control at the end of any cycle of an instruction, not just between instructions.
If the instruction had not finished, the CPU backed its PC up and after the steal started the
instruction again from its first cycle.
The time it had already spent executing cycles was spent again.

In a memory reference instruction the steal could come after the instruction's first cycle or a defer cycle.
The steals were delayed while the CPU was in the middle of a multiply or divide and were taken
as soon as it finished.
They were also held off from the start of a sequence break until the jump into its routine was done,
and between the two cycles of a *jmp* or *jsp* that did not use indirection.

A device that wanted a transfer more often than every other cycle, such as the Type 23 drum,
never left two free cycles in a row and no two-cycle instruction could finish until its transfer ended.
A program that computed during a drum transfer stopped until the transfer was done.
Instructions that took one cycle, operates, skips, shifts, IOTs and direct jumps, ran on the free cycles
and so still executed, but more slowly.

## The 4x4 memory crosspoint control

For the PDP-1D, an optimization was added.
If a Type 15 Memory Extension control was used and there were at least 32K, 8 banks, of memory installed,
its core memory was accessed through what was essentially a 4x4 crosspoint switch.
Memory was organized in groups of four 4K banks and each group could independently execute a memory cycle.

The emulator models this when pidp1.config has *crosspoint=on*, on by default.

With crosspoint on:

A 4x4 crosspont switch connects each of 4 'A' ports to one of 4 'B' ports and multiple A ports
can be assigned to one B port.
- Core is four groups, banks 0-3, 4-7, 10-13 and 14-17 octal, each group assigned a fixed B port.
- Each channel is assigned a fixed A port, as is the CPU itself.
  Channels 1 and 4 share the first port, channels 2 and 5 share the second, and channel 3 the third.
  If more channels are configured, each group of 3 maps down to channels 1-3 similarly, the priority
  still following the channel number, e.g. channel 4 lower in priority than channel 3.
- In each 5us memory cycle every A-B port pair transfers at most one word.
- If multiple channels or the CPU simultaneously address memory in the same B port group,
  access is by channel priority and cycle-stealing occurs.
- The CPU has the lowest priority.
  As long as any channels accessing the same B group have a pending request,
  the highest priority channel gets the cycle and the lower priority channels wait.
  This means the CPU will only execute instructions when there are no high speed channl requests
  pending in the B group memory it is accessing.
  The instruction restart above doesn't apply, the instruction is held at the beginning of its
  cycle or deferred cycle and then execution continues.
- A word in any other B group not being accessed by the CPU transfers during the same cycle
  and the CPU runs at full speed.

For example, a Type 23 drum transfer into bank 4 costs a program running in bank 0 nothing.
The same transfer into bank 1 costs the program one cycle for every drum word, about 3 cycles in 5.
Without crosspoint enabled they stall regardless of bank.

## Why have this emulation?

For more realistic timing and also for convenience for anyone writing new IOTs that need to transfer to/from memory.
It hides the details of bank selection, presenting a full 16 bit address to the user.
An example is the IOT_61, 62, and 63 implementation of the Type 23 drum.
The real drum used the HSC for all of its transfers.
It was also used by the Type 340 display system.

## How do I use it?

Inside any IOT you implement, add:
```
#include "highSpeedChannels.h"
```

The IOT Makefile properly adds the path to it.
There are six functions available:
- HSCallocateChannel
- HSCfreeChannel
- HSCexecute
- HSCwait
- HSCgetStatus
- HSCsteal

The original hardware dedicated a channel to a particular device, it was hard-wired.
This version is more flexible, mostly because there isn't any actual hardware to wire to.

A channel is 'dedicated' by calling *HSCallocateChannel*.
The channel is then dedicated to the caller until it is freed or until the pidp1 emulator is restarted.
Requests on one channel must come from one thread at a time.

Once a channel is allocated, data is transferred to and/or from your 'device', an IOT generally, 
via the *HSCexecute* call, and completion waited for by *HSCwait*.

The current status of a transfer can be checked by calling *HSCgetStatus*.

There are four modes of operation, normal, *HSC_MODE_IMMEDIATE*, *HSC_MODE_THREADED*, and
*HSC_MODE_TRUESTEAL*. The last three are not standard, but are very useful for implementing device
emulations.

Every cycle a channel steals is one 5us cycle the CPU does not run, in emulator time,
and a steal before an instruction's last cycle starts the instruction again with the same hold-offs
as the original (see above and see crosspoint access),
so a program runs as much slower just as it would have on the original.

The default mode, normal, mode implements pseudo-cycle-stealing.
While a purist might argue that the real hardware caused break states and set and cleared various
internal bits of hardware, this isn't real hardware.
The apparent functionality is correct, and that's what is needed.
In this mode, the emulator checks every machine cycle to see if a transfer is needed and if so bypasses
execution of the upcoming machine cycle, instead moving one channel word.
High speed channel want every cycle until its full transfer is done,
it gets every cycle a higher priority channel does not take.

Immediate mode completely bypasses the emulator, doesn't steal cycles, and completes immediately.
Of course, this is not at all like the original but it allows an IOT to implement its own timing
or to not bother with timing.
A device that uses immediate mode to fetch ahead can charge cycles with *HSCsteal* as it desires.

Threaded mode can be used inside or outside threads.
It runs in the current thread with no blocking or waiting for the emulator.
It is a compromise between the original cycle-stealing mode and immediate mode.
The entire request transfers at once inside *HSCexecute* and one cycle per word is scheduled in the CPU.
The emulator pays the owed cycles one per machine cycle as if a regular transfer was done.
*HSCwait* enforces the 5us per word in the requesting thread, so the device sees the correct delay.

The cycle-steal states aren't the same as the actual hardware states the original PDP-1 implemented,
but they are a 'black box' equivalent and as far as programs and IOTs are concerned
appear to work the same way.

So, why have immediate mode?
If you are using threads, Linux scheduling can introduce some pretty big delays because of scheduling.
A transfer you might expect to complete in 30 microseconds could take milliseconds.
In threaded mode the device never waits for the emulator thread nor the emulator for the device.

Truesteal mode is for a device whose native word rate is slower than the
5us memory cycle time, such as the Type 23 drum's 8.5us/word.
It computes the total number of 5us cycles the transfer needs from the word count and the device's
word transfer time, see *wordTime* below, and spreads one steal per word evenly across that whole span.
Each word moves to or from core during its own steal cycle, as the original did, so the buffers are in use until
the transfer is done.
The span is counted in the emulator time so a multiply or divide that runs across several
memory cycles delays the transfers that are due during it until it finishes, as on the original.
If the emulator falls so far behind that its throttle skips time, the transfers due in the
skipped time move without stealing since the CPU never ran those cycles.

The channel reports busy for its whole span, but it only wants the cycles its steals fall on,
lower priority channels get the rest.

## Waiting for completion

For normal and truesteal modes, the pending operation must fully complete before the next operation on the
channel can be done.

An HSCexecute() while the channel is busy will fail.

Check the status with HSCstatus() for other than HSC_BUSY,
or explicitly wait with HSCwait().

## A note on memory and addressing

The hardware version had, and it is implemented here also, access to all the memory on a system without having to
worry about extended mode.
So, be aware that the bank setting, below, is actually used and is important.

A memory transfer is limited to 4096 words in a call, and the address wraps around in the given bank.
The Type 23 Drum makes use of this, allowing a full track transfer starting at any location in a bank.

## The status codes, request codes, and the request structure

These statuses can be returned, they are defined in the include file:
- HSC_OK - a call completed successfully
- HSC_BUSY - a transfer is in progress
- HSC_DONE - a transfer is done
- HSC_ABORT - a transfer was stopped by the front panel
- HSC_ERR - an error occurred

These modes can be passed to *HSCexecute*:
- HSC_MODE_FROMMEM - data is transferred from core memory to the caller's *from* buffer
- HSC_MODE_TOMEM - data is transferred to core memory from the caller's *to* buffer
- HSC_MODE_IMMEDIATE - the transfer completes immediately and steals nothing
- HSC_MODE_THREADED - the data transfer is immediate, one cycle per word is owed to the CPU,
  and the transfer status honors the proper transfer time
- HSC_MODE_TRUESTEAL - one word per stolen cycle, spread over a device slower than memory speed
- HSC_MODE_UPDATEPANEL - a modifier for HSC_MODE_IMMEDIATE, HSC_MODE_THREADED, or HSC_MODE_TRUESTEAL
  to request hsc cycle light updating

The from and to modes can be used together or separately.\
Only one of immediate, threaded, or truesteal can be used.\
If none of immediate, threaded, or truesteal is specified, then normal mode is used.

A transfer request is made via a HSCRequest. It has the following fields:
```
request.mode - the mode flags to use
request.count - the number of words to transfer
request.memBank - the bank number, 0-15
request.memAddr - the 12 bit address to begin from in the bank
request.fromBufferP - a pointer to space large enough to hold the requested words, integers
request.toBufferP - a pointer to space holding the words to write, integers
request.wordTime - HSC_MODE_TRUESTEAL only, the device's per-word transfer time in
  tenths of a microsecond, ignored for every other mode, and
  must be at least 50 (5us, one memory cycle) or HSCexecute will return HSC_ERR
```

HSC_MODE_UPDATEPANEL is used thusly and has no effect for other modes:
```
request.mode = HSC_MODE_IMMEDIATE | HSC_MODE_UPDATEPANEL;
```

The buffer pointers can be null if the corresponding mode is not used.

**IMPORTANT** - the buffers must be valid until completion of the transfer!
Don't use a local buffer and then return from its scope until the operation completes.
For safety, a static buffer is advised.

## The calls

```
HSCChannelP HSCallocateChannel(int channelNumber)
```
The returned channel pointer is how the channel is referenced.
Don't lose it, it's the only way to access and free a channel.

The number of channels is configurable in the source code, the default is 5.\
While this doesn't seem to match the hardware description, it was actually possible because
there were control bits that could be sent to the external hardware.
Those could be used by that hardware to select between multiple devices connected to the channel.\
Since that would be a field modification not known here, it's simplified by allowing more channel numbers.\
The priority order still remains the same, 1 the highest, increasing channels numbers lower.

However, with the PDP1-D extended memory controller crosspoint switch, a lower priority channel
is not blocked by a higher priority channel's request if it is accessing a different memory group.

Channel 1 is used by the Type 23 drum, channel 3 by the Type 340 display.\
If the Stanford IBM bridge is in use, it uses channel 2.
If the 4-channel DAC is in use, it uses channel 5, sharing memory group priority with the IBM bridge.

If the channel can't be assigned, a null pointer is returned.
```
int HSCexecute(HSCChannelP chanP, HSCRequestP requestP)
```
For normal, threaded, and truesteal mode, the return will be one of HSC_ERR or HSC_BUSY.

IMMEDIATE will never steal cycles, the transfer completes when HSCexecute() returns.
It does not by default control the hsc cycle panel light.
If HSC_MODE_UPDATEPANEL is added, then the panel light will be turned on by the high speed channel controller
for the number of cycles the transfer takes.
However, it might not synchronize with any timing the application code is doing.

The light is only ever changed by the emulator's thread, once per machine cycle.
A request asks for it to stay on for a number of cycles, at least 20 so that single-word transfers
can be seen.
The emulator counts that down whatever the other channels are doing.
A stolen cycle is counted on the panel with the light in whatever state it is in.

Normal mode replicates the original behavior closely, stealing cycles until the transfer is complete.
However, it assumes a transfer is ready every 5 microseconds.
If this is not the case, use truesteal.
Truesteal mode transfers at a rate other than 5us per word, set by the caller via
*wordTime* and spread evenly across the transfer, see above.

If multiple channels want a cycle at the same time, the one with the lowest number wins.
Another channel is not held up by a busy one that has no word ready on that cycle,
so a truesteal channel leaves the cycles between its steals to lower priority channels.
However, see the behavior of crosspoint mode, above.

The possible status returns are:

```
- HSC_OK - returned in immediate mode if there was no error, the transfer is already complete
- HSC_ERR - returned in any mode for an invalid channel, mode combination, count, bank, or address;
  also returned for truesteal mode if wordTime is less than 50 (one memory cycle)
- HSC_BUSY - returned for normal, threaded, and truesteal to indicate the transfer is in process
- HSC_ABORT - returned when the pidp-1 is started or stopped, if an in-flight operation is in progress
```

It is **mandatory** to call *HSCwait* after a normal, threaded, or truesteal transfer,
it won't wait if the status is done.
For threaded mode, it is *HSCwait* that finishes the transfer.

```
int HSCgetStatus(HSCChannelP chanP)
```

Returns the current status of the channel, one of the status codes above.

```
int HSCwait(HSCChannelP chanP)
```
If a transfer is in progress, wait for it to complete, otherwise return immediately.
The return will be one of the status codes above.
If it is returning after waiting, the stats will be HSC_DONE, or HSC_ABORT if the front panel stopped it.

If you want to avoid blocking, call *HSCgetStatus* to see if the status is HSC_DONE.
If so, then wait will not block.
Never wait on a busy normal or truesteal transfer from the emulator's thread, an IOT handler, or iotPoll().
The transfer only advances on that thread, so the wait would never end.

Again, you must call *HSCwait* after a normal, threaded, or truesteal request, it doesn't hurt to call it after an
immediate request.

```
int HSCsteal(HSCChannelP chanP, int count)
```
Schedules *count* cycles without moving any data, as if *count* words had just been fetched
through the channel, and turns on the hsc cycle light as a threaded fetch would.
It is for a device that fetched its words earlier with immediate mode to provide correct timing.
Returns HSC_OK, or HSC_ERR for a bad channel or a negative count.

## Behavior starting and stopping

If a transfer is in progress when the stop, start, continue, examine, or read-in switches are used,
any in-flight transfer is immediately stopped.
This is the same behavior as the original hardware.

A normal or truesteal transfer stops at the word it had reached, cycles still pending are dropped.
When this occurs the status returned from *HSCwait()* will be HSC_ABORT, including for a thread already
waiting in it.

It is good practice to pay attention to the return status.

## Final notes

The buffers must be at least as large as the transfer count or expect crashes.
An **important** thing to remember is that the buffers must stay around for the duration of the transfer,
which for normal and truesteal mode means until *HSCwait*/*HSCgetStatus* reports done, since those modes
copy words to/from the buffers one per granted cycle as the transfer proceeds.
**DO NOT** use a local buffer within a function unless IMMEDIATE or THREADED mode is being used,
those two copy all the data immediataly inside *HSCexecute* itself.
By the time it returns, the buffers are no longer needed even though the channel may still
report HSC_BUSY for timing purposes.
Otherwise, expect crashes.
