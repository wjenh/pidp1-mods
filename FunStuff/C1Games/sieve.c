/*
 * The classic Sieve of Eratosthenes.
 * It produces all the primes up to N_MAX, currently 8000.
 * This demonstrates the automatic use of extended memory,
 * including allowing data to span banks transparently.
 * It shows how to use pseudo command-line arguments via the args pragma.
 * It also shows how to force placement of code in specific banks,
 * but note that is entirely optional, the compiler will
 * assign banks if you don't.
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>

#define N_DEFAULT 5000
#define N_MAX 8000

#pragma bank(1)
static bool gFlags[N_MAX];

void usage(void);

#pragma bank(0)
#pragma args
int
main(int argc, char *argv[])
{
int num;
int i;
int j;
int count;
bool show;
clock_t runtime;

    show = false;
    num = N_DEFAULT;

    for( i = 1; i < argc; ++i )
    {
        if( !strcmp(argv[i], "-l") )
        {
            show = true;
        }
        else if( !strcmp(argv[i], "-n") )
        {
            if( ++i >= argc )
            {
                usage();
            }

            num = atoi(argv[i]);
            if( (num < 0) || (num > N_MAX) )
            {
                usage();
            }
        }
        else
        {
            usage();
        }
    }


    if( num > 1 )
    {
        count = num - 2;
    }
    else
    {
        count = num;
    }

    // Time the actual work
    runtime = clock();

    gFlags[0] = false;
    gFlags[1] = false;

    for( i = 2; i < num; i++ )
    {
        gFlags[i] = true;
    }

    for( i = 2; (i * i) < num; i++ )
    {
        if( gFlags[i] )
        {
            for( j = (i * i); j < num; j += i )
            {
                if( gFlags[j] )
                {
                    --count;
                }

                gFlags[j] = false;
            }
        }
    }

    runtime = clock() - runtime;

    printf("Found %d primes out of %d numbers in %lu milliseconds.\n",
        count, num, (unsigned long)runtime / (CLOCKS_PER_SEC / 1000));
    if( show )
    {
        for( i = 0; i < num; i++ )
        {
            if( gFlags[i] )
            {
                printf("%d\n", i);
            }
        }
    }
}

void
usage()
{
    printf("Usage: [-l] [-n n]\n"
        "Where:\n"
        "  -l list each prime discovered\n"
        "  -n number the range of numbers 0-n to search, up to %d\n", N_MAX);
    exit(1);
}
