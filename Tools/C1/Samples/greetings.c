/* greetings.c - a first c1 program, a greeting and a short table of
   numbers on the console.
   The console is the typewriter while sense switch 6 is on, else DCS2
   line 0.
   For DCS2, telnet to port 2030.
   The program waits for the call.
   The last line shows the PDP-1's ones' complement, where -1 is all ones
   but the lowest bit.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include <stdio.h>

// Prints the greeting, a table of cubes in decimal, octal and hex, and -1.
int main(void)
{
    int n;

    printf("Hello from C on the PDP-1.\n\n");
    printf("%3s %5s %7s %5s\n", "n", "n^3", "octal", "hex");
    for( n = 1; n <= 8; n++ )
    {
        printf("%3d %5d %7o %5x\n", n, (n * n * n), (n * n * n), (n * n * n));
    }
    printf("\n-1 is %o in octal, %x in hex.\n", -1, -1);
    return 0;
}
