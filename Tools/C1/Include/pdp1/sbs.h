/* pdp1/sbs.h - the sequence break system, a C function as the program's
   break handler:

       #pragma interrupt(f)  Names f, a void f(void), as the handler.
       sbs_on()              Turns breaks on, by esm.
       sbs_off()             Turns breaks off, by lsm.
       sbs_clear()           Drops every request not yet taken, by cbs.
       sbs_request()         Asks for a break, by isb.

   Each function is one inline instruction, not a call.
   sbs_on() in a program with a home bank is a call, as described below.
   In a program whose handler calls sbs_off(), so are sbs_on(), sbs_clear()
   and the handler's sbs_off().
   A program has one handler, on the one channel of the machine's
   standard break system, SBS256.
   Every device's break calls it, so it tests its devices' flags itself.
   It must expect a break with no flag set.
   Each character the typewriter or the punch finishes leaves a break, so
   printing on the console with breaks on calls the handler.
   The handler cannot be broken in on.
   No break is taken until it returns.
   sbs_off() in the handler turns breaks off once it returns, and sbs_on()
   there undoes it.
   sbs_clear() is refused in the handler and in every function it calls.
   It would let the same break come again before the handler returned, which
   loses the way back to main.
   Requests made while breaks are off are kept until sbs_on(), or dropped by
   sbs_clear().

   A program with a handler starts with breaks off and every request
   dropped, turns them on itself once its devices are armed, and has them
   off again at every end, main returning, exit and a fault.
   sbs_on() in a program with no handler is refused.

   In a program with a home bank (#pragma homebank), sbs_on() first writes
   the words a break uses in bank 0, location 3 and 07751 to 07754.
   A program that loads another over bank 0 calls sbs_on() again before it
   needs breaks.

   The handler can call any function main calls.
   c1 gives each function reached from both a separate copy for the
   handler, with a separate frame.
   The handler cannot reach the library's device input and output, whose
   state is one set of words shared with main.
   That is the console, streams, descriptors, DCS2 and the file system.
   It also cannot call through a function pointer, take a function's
   address, or call a function in an overlay.
   The Type 340's functions and exit are allowed.

   Data the handler and main share is the program's to guard, as with
   C's signal handlers.
   An int or a pointer read or written whole, by one load or one store, is
   never seen half done.
   A long, a struct, or "x += 2" in main can be broken between its
   instructions.
   c1 keeps no variable in a register from one statement to the next, so
   a flag the handler sets is seen by main's next read.

   The machine's other break system, SBS16, has sixteen channels, and each
   channel can have a handler.
   Channel 0 has the highest priority.

       #pragma sbs16         Makes the program one for SBS16.
       #pragma interrupt(f, n)
                             Names f as the handler of channel n, a number
                             0 to 15.
       sbs_enable(n)         Lets channel n break, by asc.
       sbs_disable(n)        Stops channel n breaking, by dsc.
       sbs_request_on(n)     Asks for a break on channel n, by isb.
       sbs_request()         Asks for a break on channel 0.

   Each n is a constant, and its channel must have a handler.
   Without #pragma sbs16 a channel is refused.

   The program turns SBS16 on when it starts, and enables each channel that
   has a handler.
   At every end it puts SBS16 back as it found it.
   A handler cannot be broken in on by any channel.
   When several channels wait, the lowest number is taken first.
   A device's request is dropped while its channel is not enabled, but
   sbs_request_on(n) breaks either way.
   The raw drum, tape and disk keep the breaks that arrive during a transfer,
   with the one each transfer asks for itself.
   The file system's calls drop them, as they do with one channel.

   In a program with a home bank, sbs_on() in main also writes location
   4n + 3 of bank 0 for each channel n that has a handler.
   It writes 07751 to 07753 as well, and one more word after them for each
   of those channels.
   It then turns SBS16 on again, enables the program's channels except those
   that sbs_disable() disabled, and disables every other channel, since a
   program loaded over bank 0 may have changed them.

   A program without #pragma sbs16 expects SBS16 to be off.
   When SBS16 is on, the program's devices give it no breaks, and nothing
   reports that.
   A program that turns SBS16 on, by the clock's cls for example, leaves it
   on when it ends, whatever sbs16 is in the emulator's configuration.
   Either of these before sbs_on() is a remedy:

       __asm("cla; iot 2332");   Turns SBS16 off, by the clock's setSbsMode.
       __asm("cac; asc");        Leaves it on, and takes channel 0's
                                 breaks alone.

   01-Dec-2026 claude - comments cleaned for the release.
   16-Dec-2026 claude - comments cleaned for the release.
   23-Dec-2026 claude - sbs_on() in a program with a home bank.
   24-Dec-2026 claude - comments cleaned for the release.
   24-Dec-2026 claude - #pragma sbs16 and the channel operations, and
                        sbs_off() in a handler. sbs_clear() refused there.
   25-Dec-2026 claude - SBS16 turned off by the clock's setSbsMode.
   25-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_SBS_H
#define _C1_PDP1_SBS_H

#define sbs_on() __sbs(0)
#define sbs_off() __sbs(1)
#define sbs_clear() __sbs(2)
#define sbs_request() __sbs(3)
#define sbs_request_on(n) __sbs(3, n)
#define sbs_enable(n) __sbs(4, n)
#define sbs_disable(n) __sbs(5, n)

#endif
