/* guess.c - an interactive c1 program, a game of guessing the number from
   1 to 100 that the program picked, each guess answered "Higher" or
   "Lower".
   It reads whole lines with fgets, so a mistyped guess can be erased
   before RETURN.
   The PDP-1 has no clock this program reads, so the player's name seeds
   rand.
   A caller hanging up ends the game.
   The console is the typewriter while sense switch 6 is on, else DCS2
   line 0.
   For DCS2, telnet to port 2030.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char gLine[40];

// Writes the prompt and reads a line into gLine.
// Returns 1 for a line, or 0 at the end of input, as when a caller hangs up.
static int ask(const char *promptP)
{
    printf("%s", promptP);
    return (fgets(gLine, 40, stdin) != NULL);
}

// Plays rounds of the game until the player answers anything but y.
int main(void)
{
    unsigned seed;
    int k;
    int secret;
    int guess;
    int tries;

    if( !ask("What is your name? ") )
    {
        return 0;
    }
    seed = 0;
    for( k = 0; gLine[k] != '\0'; k++ )
    {
        seed = ((seed * 31) + gLine[k]);
    }
    srand(seed);
    printf("Guess my number, from 1 to 100.\n");
    for( ;; )
    {
        secret = ((rand() % 100) + 1);
        tries = 0;
        do
        {
            if( !ask("Your guess? ") )
            {
                return 0;
            }
            guess = atoi(gLine);
            tries++;
            if( guess < secret )
            {
                printf("Higher.\n");
            }
            else if( guess > secret )
            {
                printf("Lower.\n");
            }
        } while( guess != secret );
        printf("Right, %d in %d %s.\n", secret, tries, (tries == 1)?"try":"tries");
        if( !ask("Again (y/n)? ") || (gLine[0] != 'y') )
        {
            break;
        }
    }
    printf("Bye.\n");
    return 0;
}
