/*
 * A calculator.
 * It supports +, -, *, /, (, ), -n, and integer numbers.
 *
 * Input is the typewriter if sense switch 6 is on, else DCS2 line 0.
 * For DCS2, telnet to port 2030; the program waits for a connection.
*/

#include <stdio.h>

static int gBad;
static char *gP;
static char gLine[60];

static int expr(void);
static int term(void);
static void calc(char *sP);
static void skipSpaces(void);

int
main(void)
{
int n;
char *nlP;

    printf("Type an expression and RETURN; an empty line ends.\n");
    printf("=, -, /, *, (, ), , -n, and integer numbers are allowed.\n");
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

// n! by n * (n - 1)!: each call waits on the next, 13 deep at 13!.
static long fact(int n)
{
    if( n <= 1 )
    {
        return 1L;
    }
    return (n * fact(n - 1));
}

static void
skipSpaces(void)
{
    while( *gP == ' ' )
    {
        gP++;
    }
}

// A number, a negated factor, or a parenthesized expression, which calls
// expr again: the recursion is factor, term, expr, factor.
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
static int
term(void)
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
                // division by zero would stop the program in __fault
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
static int
expr(void)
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
static void
calc(char *sP)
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
