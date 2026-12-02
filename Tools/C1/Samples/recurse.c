/* recurse.c - functions that call themselves, factorials to 13! as long
   (two words, 36 bits), the Towers of Hanoi, and a calculator whose three
   functions call one another at each parenthesis.
   After its examples the calculator reads expressions from the console
   until an empty line.
   The console is the typewriter while sense switch 6 is on, else DCS2
   line 0 (telnet to port 2030; the program waits for the call).
*/

#include <stdio.h>

static char gLine[60];
static char *gP;
static int gMoves;
static int gBad;

// n! by n * (n - 1)!, each call waiting on the next, 13 deep at 13!.
static long fact(int n)
{
    if( n <= 1 )
    {
        return 1L;
    }
    return (n * fact(n - 1));
}

// Move n disks from peg from to peg to, the n - 1 above out of the way,
// the largest across, the n - 1 back on top.
// Shows each move when show is set.
static void hanoi(int n, int from, int to, int spare, int show)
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

static int expr(void);

static void skipSpaces(void)
{
    while( *gP == ' ' )
    {
        gP++;
    }
}

// A number, a negated factor, or a parenthesized expression, which calls
// expr again, so the recursion is factor, term, expr, factor.
static int factor(void)
{
    int v;

    skipSpaces();
    if( *gP == '(' )
    {
        gP++;
        v = expr();
        skipSpaces();
        if( *gP == ')' )
        {
            gP++;
        }
        else
        {
            gBad = 1;
        }
        return v;
    }
    if( *gP == '-' )
    {
        gP++;
        return (-factor());
    }
    if( (*gP < '0') || (*gP > '9') )
    {
        gBad = 1;
        return 0;
    }
    v = 0;
    while( (*gP >= '0') && (*gP <= '9') )
    {
        v = ((v * 10) + (*gP - '0'));
        gP++;
    }
    return v;
}

// Factors joined by * and /, left to right.
static int term(void)
{
    int v;
    int d;

    v = factor();
    skipSpaces();
    while( (*gP == '*') || (*gP == '/') )
    {
        if( *gP++ == '*' )
        {
            v = (v * factor());
        }
        else
        {
            d = factor();
            if( d == 0 )
            {
                // Division by zero would stop the program in __fault.
                gBad = 1;
                return 0;
            }
            v = (v / d);
        }
        skipSpaces();
    }
    return v;
}

// Terms joined by + and -, left to right.
static int expr(void)
{
    int v;

    v = term();
    skipSpaces();
    while( (*gP == '+') || (*gP == '-') )
    {
        if( *gP++ == '+' )
        {
            v = (v + term());
        }
        else
        {
            v = (v - term());
        }
        skipSpaces();
    }
    return v;
}

// Evaluate the string sP and print it with its value, or "?" when it is
// not an expression.
static void calc(char *sP)
{
    int v;

    gP = sP;
    gBad = 0;
    v = expr();
    skipSpaces();
    if( (*gP != '\0') || gBad )
    {
        printf("  %s = ?\n", sP);
    }
    else
    {
        printf("  %s = %d\n", sP, v);
    }
}

int main(void)
{
    int n;
    char *nlP;

    printf("Factorials:\n");
    for( n = 1; n <= 13; n++ )
    {
        printf("  %2d! = %ld\n", n, fact(n));
    }

    printf("\nThe Towers of Hanoi, 3 disks:\n");
    gMoves = 0;
    hanoi(3, 'A', 'C', 'B', 1);
    printf("  %d moves\n", gMoves);
    gMoves = 0;
    hanoi(10, 'A', 'C', 'B', 0);
    printf("  and 10 disks take %d moves.\n", gMoves);

    printf("\nThe calculator, + - * / and parentheses, int values:\n");
    calc("1 + 2 * 3");
    calc("(1 + 2) * 3");
    calc("((((7))))");
    calc("-(3 - 10) * (2 + (8 / (1 + 3)))");
    calc("100 / (5 - 5)");
    calc("2 * (3 + 4");

    printf("\nType an expression and RETURN; an empty line ends.\n");
    for( ;; )
    {
        printf("> ");
        if( fgets(gLine, 60, stdin) == NULL )
        {
            break;
        }
        for( nlP = gLine; (*nlP != '\0') && (*nlP != '\n'); nlP++ )
        {
        }
        *nlP = '\0';
        if( gLine[0] == '\0' )
        {
            break;
        }
        calc(gLine);
    }
    printf("\nBye.\n");
    return 0;
}
