/*
 * Guess the number from 1 to 100 that the program picked.
 * Each guess is answered with "Higher" or "Lower" until the correct number is given.
 * It reads whole lines with fgets, a mistyped guess can be erased.
 * The console is the typewriter while sense switch 6 is on, else DCS2 telnet to port 2030.
 * Disconnecting halts the program.
 * The clock() library function is called to seed the random number generator.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char gLine[40];

static int ask(const char *promptP);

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

    srand( (unsigned int)clock() );

    printf("Guess my number, from 1 to 100.\n");
    for( ;; )
    {
        secret = ((rand() % 100) + 1);
        tries = 0;
        do
        {
            if( !ask("Your guess? ") )
            {
                return(0);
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
    return(0);
}

// Write the prompt and read a line into gLine.
// Returns 1 for a line, 0 at the end of input, a disconnection.
static int
ask(const char *promptP)
{
    printf("%s", promptP);
    return( (fgets(gLine, 40, stdin) != NULL) );
}
