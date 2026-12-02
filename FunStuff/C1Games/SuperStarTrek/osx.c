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
    int c;
    c = getchar();
    while( c != '\n' && c != EOF && getchar() != '\n' )
    {   /* flush line */
    }

    return( c );
}
