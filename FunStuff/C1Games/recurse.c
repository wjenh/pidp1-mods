/*
 * Recurse - an example of a recursive function.
 * It computes factorials up to n!13 and prints them.
 * If sense switch 6 is on, it will wait for a telnet connection on port 2030.
 * If off, output will be on the Soroban typewriter which must be running.
 */

#include <stdio.h>

long fact(int n);

int main(void)
{
int n;

    printf("Factorials:\n");
    for( n = 1; n <= 13; n++ )
    {
        printf("  %2d! = %ld\n", n, fact(n));
    }

    printf("\nBye.\n");
    return(0);
}

// n! by n * (n - 1)!: each call waits on the next, 13 deep at 13!.
long
fact(int n)
{
    if( n <= 1 )
    {
        return 1L;
    }
    return (n * fact(n - 1));
}
