/* setjmp.h - c1's non-local jumps (C89 4.6, C99 7.13),
   Runtime/setjmp.am1.
   setjmp(env) saves where it returns to in env and returns 0.
   longjmp(env, val) then makes that setjmp return again, with val, or 1
   for a val of 0, from anywhere below the function that called it while
   that function is still active.

   setjmp is a macro, so its address cannot be taken.
   As C99 7.13.1.1 says, it can appear only in these places:
       the entire controlling expression of an if, switch, while, do or
       for,
       one operand of a comparison (== != < > <= >=) whose other is an
       integer constant, or the operand of !, that being the entire
       controlling expression,
       an entire expression statement, cast to void or not.
   c1 refuses it anywhere else, and in what a break handler reaches.

   After the longjmp the function's automatics hold what they held when
   longjmp was called, volatile or not.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_SETJMP_H
#define _C1_SETJMP_H

/* The return address, the recursion stack's pointer, the overlay
   manager's in-an-overlay flag, and the level, main's or a signal's. */
typedef int jmp_buf[4];

int __setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val);

#define setjmp(env) __setjmp(env)

#endif
