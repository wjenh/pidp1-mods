/* pdp1/sbs.h - the sequence break system, a C function as the program's
   break handler:

       #pragma interrupt(f)  Names f, a void f(void), as the handler.
       sbs_on()              Turns breaks on, by esm.
       sbs_off()             Turns breaks off, by lsm.
       sbs_clear()           Drops every request not yet taken, by cbs.
       sbs_request()         Asks for a break, by isb.

   Each function is one inline instruction, not a call.
   sbs_on() in a program with a home bank is a call, as described below.
   A program has one handler, on the one channel of the machine's
   standard break system, SBS256.
   Every device's break calls it, so it tests its devices' flags itself.
   It must expect a break with no flag set.
   Each character the typewriter or the punch finishes leaves a break, so
   printing on the console with breaks on calls the handler.
   The handler cannot be broken in on.
   No break is taken until it returns.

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
   01-Dec-2026 claude - comments cleaned for the release.
   16-Dec-2026 claude - comments cleaned for the release.
   23-Dec-2026 claude - sbs_on() in a program with a home bank.
   24-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_SBS_H
#define _C1_PDP1_SBS_H

#define sbs_on() __sbs(0)
#define sbs_off() __sbs(1)
#define sbs_clear() __sbs(2)
#define sbs_request() __sbs(3)

#endif
