/*
 * The classic Tower of Hanoi game.
 * You are prompted for the number of dics to move, then if the moves are to be shown.
 * If you ask to show the moves, each move is printed on a line.
 * It also collects timing and reports in milliseconds, comment out TIMING if you
 * don't want to see it.
 *
*/

#define TIMING

#include <stdlib.h>
#include <stdio.h>

#ifdef TIMING
#include <time.h>
#endif

static int gMoves;
static char line[32];

// Move n disks from peg from to peg to: the n - 1 above out of the way,
// the largest across, the n - 1 back on top. Shows each move when show.
static
void hanoi(int n, int from, int to, int spare, int show)
{
    if( n == 0 )
    {
        return;
    }
    hanoi((n - 1), from, spare, to, show);
    gMoves++;
    if( show )
    {
        printf("  disk %d from %c to %c\n", n, from, to);
    }
    hanoi((n - 1), spare, to, from, show);
}

int
main(void)
{
int disks;
#ifdef TIMING
unsigned long msecs;
clock_t tm;
#endif

    printf("Number of disks? ");
    //gets(line);
    fgets(line, sizeof(line), stdin);
    disks = atoi(line);

    printf("Show moves? (y or anything else for n) ");
    //gets(line);
    fgets(line, sizeof(line), stdin);

#ifdef TIMING
    tm = clock();
#endif
    hanoi(disks, 'A', 'C', 'B', line[0] == 'y');

#ifdef TIMING
    msecs = (unsigned long)(clock() - tm);
    printf("Done with %d moves in %lu milliseconds, %f mses/move.\nBye!\n",
        gMoves, msecs, (double)msecs/(double)gMoves);
#else
    printf("Done with %d moves.\nBye!\n", gMoves);
#endif
    return(0);
}
