/* pdp1/sbs.h - the sequence break system, a C function as the program's
   break handler:

       #pragma interrupt(f)  names f, a void f(void), as the handler;
       sbs_on()              turn breaks on (esm);
       sbs_off()             turn them off (lsm);
       sbs_clear()           drop every request not yet taken (cbs);
       sbs_request()         ask for a break (isb).

   Each is one inline instruction, no call.
   A program has one handler, on the one channel of the machine's
   standard break system (SBS256).
   Every device's break calls it, so it tests its devices' flags itself,
   and it must expect a break with none set (each character the
   typewriter or the punch finishes leaves one, so printing on the
   console with breaks on calls the handler).
   It cannot be broken in on; no break is taken until it returns.

   A program with a handler starts with breaks off and every request
   dropped, turns them on itself once its devices are armed, and has them
   off again at every end, main returning, exit and a fault.
   sbs_on() in a program with no handler is refused.

   The handler may call any function main calls; c1 gives each function
   reached from both a separate copy for the handler, with a separate
   frame.
   It may not reach the library's device input and output (the console,
   streams, descriptors, DCS2, the file system), whose state is one set
   of words shared with main; nor call through a function pointer, take a
   function's address, or call a function in an overlay.
   The Type 340's functions and exit are allowed.

   Data the handler and main share is the program's to guard, as with
   C's signal handlers.
   An int or a pointer read or written whole (one load or one store) is
   never seen half done, but a long, a struct, or "x += 2" in main may be
   broken between its instructions.
   c1 keeps no variable in a register from one statement to the next, so
   a flag the handler sets is seen by main's next read.
   01-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_PDP1_SBS_H
#define _C1_PDP1_SBS_H

#define sbs_on() __sbs(0)
#define sbs_off() __sbs(1)
#define sbs_clear() __sbs(2)
#define sbs_request() __sbs(3)

#endif
