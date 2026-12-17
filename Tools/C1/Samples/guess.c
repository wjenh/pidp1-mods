/* guess.c - an interactive c1 program, a game of guessing a number from
 * 1 to 100 that the program picks, each guess answered "Higher" or "Lower".
 * It reads lines with fgets, so a mistyped guess can be erased before RETURN.
 * The player's name seeds rand(), so the same name gives the same results.
 * A disconnect ends the game.
 * The console is the typewriter while sense switch 6 is on, else DCS2 channel 0.
 * For DCS2, telnet to port 2030.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char gLine[40];

// Writes the prompt and reads a line into gLine.
// Returns 1 for a line, or 0 at the end of input, such as when a client disconnects.
static int
ask(const char *promptP)
{
    printf("%s", promptP);
    return( fgets(gLine, 40, stdin) != NULL );
}

// Plays rounds of the game until the player answers anything but y.
int
main(void)
{
unsigned seed;
int k;
int secret;
int guess;
int tries;

    if( !ask("What is your name? ") )
    {
        return(0);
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
        }
        while( guess != secret );

        printf("Right, %d in %d %s.\n", secret, tries, (tries == 1)?"try":"tries");
        if( !ask("Again (y/n)? ") || (gLine[0] != 'y') )
        {
            break;
        }
    }

    printf("Bye.\n");
    return(0);
}
