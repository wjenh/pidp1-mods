#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

void
randomize( void )
{
    srand( (int)time(NULL) );
}

int
max( int a, int b )
{
    if( a > b )
    {
        return( a );
    }

    return( b );
}

int
min( int a, int b )
{
    if( a < b )
    {
        return( a );
    }

    return( b );
}

int
getch( void )
{
    int c, rest;
    c = getchar();

    /* flush the line; stop at EOF too, which the old loop spun on forever */
    if( c != '\n' && c != EOF )
    {
        do
        {
            rest = getchar();
        } while( rest != '\n' && rest != EOF );
    }

    return( c );
}
