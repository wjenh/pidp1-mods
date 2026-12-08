// assert.c - c1's diagnostics, __assert, which <assert.h>'s assert calls
// when its expression is false.
// It writes C89's message, "Assertion failed: EXPR, file F, line N", on
// stderr, then calls abort, fault 6.
// The message has no function name, since c1 leaves out C99's __func__.
// It is written a piece at a time with fputs and fputc rather than
// fprintf, so a program that asserts pays for no formatter.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

// Write n, not negative, in decimal on stderr.
// Its digits are found lowest first, a / 10 and a % 10 sharing one div,
// then written highest first; an int has at most 6 digits.
static void
putDecimal(int n)
{
int digits[6];
int i;

    i = 0;
    do
    {
        digits[i] = (n % 10);
        n = (n / 10);
        i++;
    } while( n != 0 );
    while( i > 0 )
    {
        i--;
        fputc(('0' + digits[i]), stderr);
    }
}

// Write the message for the false assertion exprP, at line of fileP, then
// abort.
void
__assert(const char *exprP, const char *fileP, int line)
{
    fputs("Assertion failed: ", stderr);
    fputs(exprP, stderr);
    fputs(", file ", stderr);
    fputs(fileP, stderr);
    fputs(", line ", stderr);
    putDecimal(line);
    fputc('\n', stderr);
    abort();
}
