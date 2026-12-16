// switches.c - read the front panel test and sense switches, read and set the program flags
// 
// Includes/pdp1/switches.h declares the functions.
//
// 09-Dec-2026 wje - initial version

#include <pdp1/switches.h>

// Just execute an lat and save the results.
unsigned int
getTestSwitches(void)
{
int val;

    __asm("lat; dac %val");
    return( val );
}

// Construct an szs instruction, execute via xct, return 1 if the switch is on, 0 if off,
// 0 is returned if the switch number isn't valid.
int
getSenseSwitch(int num)
{
unsigned int val;

    if( (num < 1) || (num > 6) )
    {
        return(0);
    }

    // construct the correct szs i instruction
    val = 0650000 | (num << 3);
    __asm("xct %val; dzm %val");
    return( (val)?1:0 );
}

// Construct an szf instruction, execute via xct, return 1 if the flag is on, 0 if off,
// 0 is returned if the flag  number isn't valid.
int
getProgramFlag(int flag)
{
unsigned int val;

    if( (flag < 1) || (flag > 6) )
    {
        return(0);
    }

    // construct the correct szs i instruction
    val = 0650000 | flag;
    __asm("xct %val; dzm %val");
    return( (val)?1:0 );
}

// Construct a stf instruction, execute via xct.
// A flag value of 7 sets all flags.
// Does nothing if the flag number isn't 1-7.
void
setProgramFlag(int flag)
{
unsigned int inst;

    if( (flag < 1) || (flag > 7) )
    {
        return;
    }

    // construct the correct instruction
    inst = 0760010 | flag ;
    __asm("xct %inst");
}

// Construct a ctf instruction, execute via xct.
// A flag value of 7 clears all flags.
// Does nothing if the flag number isn't 1-7.
void
clearProgramFlag(int flag)
{
unsigned int inst;

    if( (flag < 1) || (flag > 7) )
    {
        return;
    }

    // construct the correct instruction
    inst = 0760000 | flag ;
    __asm("xct %inst");
}
