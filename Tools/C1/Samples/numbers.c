/*
 * numbers.c - floating point on the PDP-1.
 * It prints a table of square roots, logarithms and powers of two,
 * and pi computed three ways.
 * Then it prints the mean, median, and spread of a list of numbers held in
 * memory from malloc and sorted by qsort.
 * The first list is built in, and the second is numbers typed at the
 * console until an empty line.
 * A double is three words, 54 bits, about ten decimal digits.
 * The console is the typewriter while sense switch 6 is on, else DCS2 channel 0.
 * For DCS2, telnet to port 2030.
 * The program waits for a connect.
*/

#include <stdio.h>
#include <stdlib.h>
#include <math.h>

static double *gListP;
static int gCount;
static int gRoom;

static int add(double x);
static int ascending(const void *aP, const void *bP);
static void summary(void);
static void clear(void);

// Prints the tables and pi, then sums up the built-in list and the typed one.
int
main(void)
{
int n;
double x;
char *endP;
char line[60];
static const double sample[] = { 4.5, 7.25, 1.0, 9.75, 3.5, 6.0, 2.25, 8.0, 0.75 };

    printf("Floating point on the PDP-1.\n\n");
    printf("  n    sqrt(n)      ln(n)    2^(n/2)\n");
    for( n = 1; n <= 10; n++ )
    {
        printf("%3d %10.5f %10.5f %10.5f\n", n, sqrt((double)n), log((double)n),
            pow(2.0, (n / 2.0)));
    }

    printf("\n%-36s%.7f\n", "pi as 4 atan(1)", (4.0 * atan(1.0)));
    printf("%-36s%.7f\n", "pi as 16 atan(1/5) - 4 atan(1/239)",
        ((16.0 * atan(1.0 / 5.0)) - (4.0 * atan(1.0 / 239.0))));
    printf("%-36s%.7f\n", "pi as 2 asin(1)", (2.0 * asin(1.0)));

    printf("\nA list of its own.\n");
    for( n = 0; n < (int)(sizeof(sample) / sizeof(sample[0])); n++ )
    {
        add(sample[n]);
    }
    summary();
    clear();

    printf("\nType numbers, one a line, an empty line to end.\n");
    for( ;; )
    {
        printf("> ");
        if( fgets(line, sizeof(line), stdin) == NULL )
        {
            break;
        }
        if( (line[0] == '\n') || (line[0] == '\0') )
        {
            break;
        }
        x = strtod(line, &endP);
        if( endP == line )
        {
            printf("Not a number.\n");
        }
        else if( !add(x) )
        {
            printf("Out of memory.\n");
            break;
        }
    }

    printf("\n");
    summary();
    clear();
    printf("Bye.\n");
    return(0);
}

// Adds x to the list, growing it by realloc eight numbers at a time.
// Returns 1, or 0 when the heap has no room left.
static int
add(double x)
{
double *newP;

    if( gCount == gRoom )
    {
        newP = realloc(gListP, ((gRoom + 8) * sizeof(double)));
        if( newP == NULL )
        {
            return(0);
        }
        gListP = newP;
        gRoom += 8;
    }
    gListP[gCount++] = x;

    return(1);
}

// Compares two numbers for qsort in ascending order.
// Returns -1 when a is below b, 1 when it is above, else 0.
static int
ascending(const void *aP, const void *bP)
{
double a = *(const double *)aP;
double b = *(const double *)bP;

    if( a < b )
    {
        return(-1);
    }

    return(a > b);
}

// Sorts the list and prints it, then its mean, median, and standard deviation.
static void
summary(void)
{
int i;
double sum;
double mean;
double median;
double dev;

    if( gCount == 0 )
    {
        printf("No numbers.\n");
        return;
    }

    qsort(gListP, gCount, sizeof(double), ascending);

    printf("In order");
    sum = 0.0;
    for(i = 0; i < gCount; i++)
    {
        printf(" %g", gListP[i]);
        sum += gListP[i];
    }
    printf("\n");

    mean = (sum / gCount);
    if( (gCount % 2) == 1 )
    {
        median = gListP[gCount / 2];
    }
    else
    {
        median = ((gListP[(gCount / 2) - 1] + gListP[gCount / 2]) / 2.0);
    }

    dev = 0.0;
    for( i = 0; i < gCount; i++ )
    {
        dev += ((gListP[i] - mean) * (gListP[i] - mean));
    }
    dev = sqrt(dev / gCount);

    printf("%d numbers, mean %.4f, median %.4f, deviation %.4f\n",
        gCount, mean, median, dev);
}

// Empties the list and gives its memory back to the heap.
static void
clear(void)
{
    free(gListP);
    gListP = NULL;
    gCount = 0;
    gRoom = 0;
}
