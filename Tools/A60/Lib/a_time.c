// a_time.c - what -timing and -wait add to a program.
//
// The time is the emulator's simulated microseconds from IOT 2232.
// On Linux the time is the actual microseconds from Linux's clock.
// With NOTIME the clock is not read, used for a compiler with no am1 and every
// time is 0.

#include <stdio.h>
#include <stdlib.h>

#include "algol.h"

// Reads the clock into the variables low and high.
#if defined(A_LINUX)
#define READ_CLOCK() a_readClock(&high, &low)
#define TICKS unsigned long long
#elif defined(NOTIME)
#define READ_CLOCK()
#else
#define READ_CLOCK() __asm("iot 2232\n" "dac %low\n" "dio %high")
#endif

// The type for a time.
// c1's long has the clock's 36 bits, and Linux's has 32 on some machines.
#ifndef TICKS
#define TICKS unsigned long
#endif

// The halves of the clock at the start.
// A variable in an __asm must be in the bank of its function, and c1 can place
// a static in another.
// A local is always here.
static unsigned gStartHigh;
static unsigned gStartLow;

// Prints a number from 0 to 999 as three digits.
static void
putThree(int value)
{
    putchar('0' + (value / 100));
    putchar('0' + ((value / 10) % 10));
    putchar('0' + (value % 10));
}

// Prints the time since a_startTiming, on a separate line.
// Notes:
// - The clock is read first so that printing is not timed.
// - printf is not used since it is far larger.
static void
endTiming(void)
{
TICKS taken;
TICKS part;
unsigned low;
unsigned high;

    // With NOTIME nothing else sets these.
    low = 0;
    high = 0;
    READ_CLOCK();
    // The difference is right even if the clock has started again from 0.
    taken = (((TICKS)high << 18) | low) - (((TICKS)gStartHigh << 18) | gStartLow);
    part = taken % 1000000;
    fputs("\ntime: ", stdout);
    a_putInteger((int)(taken / 1000000));
    putchar('.');
    // The part can be too large for an integer, so it is printed in halves.
    putThree((int)(part / 1000));
    putThree((int)(part % 1000));
    fputs(" seconds\n", stdout);
}

// Starts the clock.
// Only storing the clock comes after it is read to minimize timing error.
void
a_startTiming(void)
{
unsigned low;
unsigned high;

    atexit(endTiming);
    // With NOTIME nothing else sets these.
    low = 0;
    high = 0;
    READ_CLOCK();
    gStartLow = low;
    gStartHigh = high;
}

// Prints "Waiting..." and waits for a return.
// The entire line is read and dropped so that nothing in it is seen by the program.
void
a_wait(void)
{
int c;

    fputs("Waiting...", stdout);
    do
    {
        c = getchar();
    } while( (c != '\n') && (c != EOF) );
}
