// random() and arc4random() for the BSD compatibility package, all drawn
// from c1's rand(), so a program mixing rand() and random() has one
// sequence and one seed.
// rand() gives 17 bits (RAND_MAX 0377777).
// arc4random() joins two draws for 34, the most a draw here holds.
//
// 16-Dec-2026 claude - comments cleaned for the release.

#include <stdlib.h>
#include <time.h>

#define RAND_BITS 17                            // bits in one rand() value
#define RAND_RANGE ((unsigned long)RAND_MAX + 1L)

// Returns rand()'s next value, 0 to RAND_MAX.
long
random(void)
{
    return (long)rand();
}

// Seeds rand() and random() with seed's low 18 bits.
void
srandom(unsigned long seed)
{
    srand((unsigned)seed);
}

// Seeds them from the time of day, there being no device of random bits.
void
srandomdev(void)
{
    srand((unsigned)time(NULL));
}

// Returns two draws joined, 0 to 2**34-1.
unsigned long
arc4random(void)
{
unsigned long high;

    high = (unsigned long)rand();
    return ((high << RAND_BITS) | (unsigned long)rand());
}

// Returns a value uniform in 0 to bound-1, or 0 for a bound under 2.
// A draw at or past the largest multiple of bound in the draw's range is
// drawn again, so no value is favored.
// Notes:
// - A bound past 2**34 is beyond any draw, and its values stop at 2**34-1.
unsigned long
arc4random_uniform(unsigned long bound)
{
unsigned long range;
unsigned long limit;
unsigned long r;

    if( bound < 2 )
    {
        return 0;
    }
    range = RAND_RANGE;
    if( bound > range )
    {
        range = (RAND_RANGE * RAND_RANGE);
        if( bound > range )
        {
            bound = range;
        }
    }
    limit = (range - (range % bound));
    do
    {
        if( range == RAND_RANGE )
        {
            r = (unsigned long)rand();
        }
        else
        {
            r = arc4random();
        }
    }
    while( r >= limit );
    return (r % bound);
}
