# Using the BBN Timesharing Clock

This is version 1.4\
Edit date 25-Dec-2026\
Addition of better sbs16 control

This document explains how to use the BBN timesharing clock and its extensions.

## What is it?

This is an implementation of the BBN timesharing clock that was only available on the PDP-1D, perhaps
only on one machine.

It provides a millisecond clock that can be read, as well as providing a 32 msec and 1 minute SBS interrupt.
If SBS16 is enabled, a different channel can be assigned to each.

There seem to have been multiple clocks of varying functionality available, this one is simple and useful.
The documentation for the original is very sparse, extra features have been added to make it more useful.

The original version used IOT 32, but apparently had no way to enable or disable it, nor to enable or disable
interrupts or specify the channels to use.
Calling it returned the current millisecond timer value in the IO register, the 32 ms and 1 minute events
were only via an interrupt on an unspecified channel.
The timer was limited to a count of 59999, 1 minute, then wrapped around.

The reason for 32 msecs and the 1 minute wraparound are not totally clear, but *BBN Report Number 1673* from 1968
which describes their hospitial time-sharing implementation definitely refers to the 32 ms clock.
It is perhaps because the system used the Type 23 Parallel Drum, which could do a full 4096 word transfer
in 35 ms to allow the system some setup time for the next swap.

This original call has been preserved and does just that, return the value of the 1ms timer.

However, some control funtionality has been added that is invoked by using IOT 2032.
It uses the AC register to control the clock.

Why the AC? Because all IOTs 30-37 automatically clear the IO register when invoked!

A special 'clock' is also added that returns the emulator's internal time as a 36 bit value that has
been scaled to microseconds.
This is strictly for emulator testing, it is completely non-historical and should not be generally used.

Finally, a way for control of the selection of sbs vs sbs16 mode is added.
This also is non-standard, but needed.
Actual systems were hardwired for either sbs or sbs16 support and this was not something that was changed.
However, the emulator supports both modes and a way for programs that use one or the other is needed
so the configuration file doesn't have to be edited every time a program that needs sbs16 is run.

# The IOT

This is implemented via a single IOT, 32 as mentioned.
However, there are three subcommands.

IOT 32, rck, 720032, read 1ms clock
```
Return the current millisecond timer value in the IO register.
The value will range from 0-59999 decimal, 0-165137 octal, and wraps around.
This is the original IOT.
```

IOT 2032, cls, 722032, set clock parameters
```
The AC register flags are:
000 000 seI iMM MMm mmm

bit 6 s enables the SBS16 system, once enabled it remains so regardless of this bit
bit 7 e enables the clock, disabling also clears the interrupt enables
bit 8 I enables the 1 min interrupt
bit 9 i enables the 32 ms interrupt
bits 10-13 MMMM  is the channel to use for the 1 min interrupt
bits 14-17 mmmm is the channel to use for the 32 ms interrupt
```

Note that the clock does not start until the first bit 7 enable has been issued.

If the SBS16 system is not enabled, the interrupt channels are ignored and use the single channel provided
by the SBS system.

IOT 2132, cct, 722132, set countdown timer
```
The AC register flags are:
icc cct ttt ttt ttt ttt

bit 0 i enables interrupt on timer done
bits 1-4 specify the interrupt channel to use
bits 5-17 countdown count, 1-8191, 017777, milliseconds to count down
```

This provides a countdown timer that can provide a flag or interrupt after the number of 1msec counts
have elapsed.
Timing begins on the next instruction cycle after the IOT returns.
If the countdown period is 0, then the timer is stopped if a countdown is in progress and the cks status bit
is cleared.

When the count reaches 0, bit 13, 0000020, in the cks check status instruction return value will be a 1.
The flag will be reset when the counter is started again or if a reset, via setting a count of 0, is done.

This honors the i, wait for completion and C, issue a completion pulse flags in the IOT call,
so a program can delay for a period without any additional coding needed *or* use the iot wait instruction, 730000.
However, both cannot be used at the same time.
The PDP-1 hardware will not issue a completion pulse if both are set.

The countdown timer is independent of the rest of the clock. The primary clock does not need to be enabled
for it to work.

If the SBS16 system is not enabled, the interrupt channel is ignored and uses the single channel provided
by the SBS system.  It can be enabled by issuing IOT cls 4000.

The mnemonics are in the macro include file CLOCK/clockdefs.mh for use with the m1pp preprocessor.

IOT 2232, read simtime
```
Returns:
AC - simtime / 1000
IO - (simtime / 1000) >> 18
```
This is the debugging simtime clock.
Internally, simtime is in nanoseconds.
This returns the low 36 bits of (simtime / 1000), microseconds.
It will wrap approximately every 1145 minutes.
Neither i nor C has any effect, it always returns and completes immediately.

IOT 2332, sbs control
```
AC bit 17 set to 1 enables sbs16 mode, 0 disables it.

Returns:
IO 1 if the prior mode was sbs16, else 0.
```
This is the sbs control extension.\
It takes effect immediately when called and overrides the configured setting.\
The emulator starts in the mode defined in the pidp1.config file and reloading the configuration resets
sbs to that mode.

Neither i nor C has any effect, it always returns and completes immediately.
