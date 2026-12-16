/* calc.c - a calculator of integer expressions, with +, -, *, /,
   parentheses and a leading - that negates.
   It parses by recursive descent, so a parenthesized expression is a
   recursive call.
   The console is the typewriter while sense switch 6 is on, else DCS2
   line 0.
   For DCS2, telnet to port 2030.
   The program waits for the connection.

   16-Dec-2026 claude - comments cleaned for the release, the prompt's
   operator list corrected, and the unused fact() removed.
*/

#include <stdio.h>

static int gBad;
static char *gP;
static char gLine[60];

static int expr(void);
static int term(void);
static void calc(char *sP);
static void skipSpaces(void);

// Reads an expression a line and prints its value, until an empty line or
// the end of the input.
int
main(void)
{
char *nlP;

    printf("Type an expression and RETURN. An empty line ends.\n");
    printf("+, -, *, /, (, ), -n, and integer numbers are allowed.\n");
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

// Moves gP past any blanks.
static void
skipSpaces(void)
{
    while( *gP == ' ' )
    {
        gP++;
    }
}

// Returns a number, a negated factor, or a parenthesized expression.
// A parenthesized expression calls expr again, so the recursion runs
// factor, term, expr, factor.
static int
factor(void)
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

// Returns the value of factors joined by * and /, left to right.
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
                // A division by zero would stop the program with a fault.
                gBad = 1;
                return 0;
            }
            v = (v / d);
        }
        skipSpaces();
    }
    return v;
}

// Returns the value of terms joined by + and -, left to right.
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

// Evaluates the string sP and prints it with its value, or with "?" when
// it is not an expression.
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
