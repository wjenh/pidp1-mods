#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef DICT
#define DICT "/opt/pidp1-mods/FunStuff/C1Games/Hangman/words.txt"
#endif

#define MAXERR      7
#define MINSCORE    0
#define MINLEN      7

int alive, lost;
long int dictlen;
float errors = 0, words = 0;
FILE *dict;

void setup( void );
float frand( void );
void startnew( void );
void stateout( void );
void getguess( void );
void wordout( void );
void youwon( void );
void fatal( char *s );
void getword( void );
void pscore( void );

int
main( int argc, char **argv )
{
    printf("Hangman starting.\n");
    setup();
    for( ;; )
    {
        startnew();
        while( alive > 0 )
        {
            stateout();
            getguess();
        }

        words = words + 1;
        if( lost )
        {
            wordout();
        }
        else
        {
            youwon();
        }
    }
}

void
setup( void )
{
    srand( time(NULL) );

    // One file buffer, only one file opened
    #pragma device(ufs(1))

    if( (dict = fopen(DICT, "r")) == NULL )
    {
        fatal( "no dictionary" );
    }

    fseek(dict, 0L, SEEK_END);
    dictlen = ftell(dict);
    printf("dictlen %ld\n", dictlen);
}

float
frand( void )
{
    return( (float)rand() / (float)RAND_MAX );
}

char word[26], alph[26], realword[26];

void
startnew( void )
{
int i;
long int pos;
char buf[128];

    for( i = 0; i < 26; i++ )
    {
        word[i] = alph[i] = realword[i] = 0;
    }

    pos = frand() * dictlen;
    fseek( dict, pos, 0 );
    fscanf( dict, "%s\n", buf );
    getword();
    alive = MAXERR;
    lost = 0;
}

void
stateout( void )
{
int i;

    printf( "guesses: " );
    for( i = 0; i < 26; i++ )
    {
        if( alph[i] != 0 )
        {
            putchar( alph[i] );
        }
    }

    printf( " word: %s ", word );
    printf( "errors: %d/%d\n", MAXERR - alive, MAXERR );
}

void
getguess( void )
{
char gbuf[128], c;
int ok, i;

    ok = 0;

loop:
    printf( "guess: " );
    if( fgets(gbuf, sizeof(gbuf), stdin) == NULL )
    {
        putchar( '\n' );
        exit( 0 );
    }

    if( (c = gbuf[0]) < 'a' || c > 'z' )
    {
        printf( "lower case\n" );
        goto loop;
    }

    if( alph[c - 'a'] != 0 )
    {
        printf( "you guessed that\n" );
        goto loop;
    }
    else
    {
        alph[c - 'a'] = c;
    }

    for( i = 0; realword[i] != 0; i++ )
    {
        if( realword[i] == c )
        {
            word[i] = c;
            ok = 1;
        }
    }

    if( ok == 0 )
    {
        alive--;
        errors = errors + 1;
        if( alive <= 0 )
        {
            lost = 1;
        }

        return;
    }

    for( i = 0; word[i] != 0; i++ )
    {
        if( word[i] == '.' )
        {
            return;
        }
    }

    alive = 0;
    lost = 0;
    return;
}

void
wordout( void )
{
    errors = errors + 2;
    printf( "the answer was %s, you blew it\n", realword );
}

void
youwon( void )
{
    printf( "you win, the word is %s\n", realword );
}

void
fatal( char *s )
{
    fprintf( stderr, "%s\n", s );
    exit( 1 );
}

void
getword( void )
{
char wbuf[128], c;
int i, j;

loop:
    if( fscanf(dict, "%s\n", wbuf) == EOF )
    {
        fseek( dict, 0L, 0 );
        goto loop;
    }

    if( (c = wbuf[0]) > 'z' || c < 'a' )
    {
        goto loop;
    }

    for( i = j = 0; wbuf[j] != 0; i++, j++ )
    {
        if( wbuf[j] == '-' )
        {
            j++;
        }

        wbuf[i] = wbuf[j];
    }

    wbuf[i] = 0;
    if( i < MINLEN )
    {
        goto loop;
    }

    for( j = 0; j < i; j++ )
    {
        if( (c = wbuf[j]) < 'a' || c > 'z' )
        {
            goto loop;
        }
    }

    pscore();
    strcpy( realword, wbuf );
    for( j = 0; j < i; word[j++] = '.' );
}

void
pscore( void )
{
    if( words != 0 )
    {
        printf( "(%4.2f/%.0f) ", errors / words, words );
    }
}
