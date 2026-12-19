#ifndef HSCCORE_H
#define HSCCORE_H
// What highSpeedChannels.c gives the emulator's main loop and not the plugins. Kept out of
// highSpeedChannels.h, which plugins include, so a change here rebuilds only the emulator.
// highSpeedChannels.c includes it too, so the compiler checks the declaration against its
// definition.

#include <stdbool.h>

// One pass of the channel scan, given whether the CPU may give up its cycle and the bank its
// next cycle addresses. Returns true if a channel took the CPU's memory cycle.
bool processHSCchannels(bool mayTake, int cpuBank);

// The PDP-1D's memory crosspoint support, enabled via the configuration file..
void HSCsetCrosspoint(bool on);
bool HSCcrosspoint(void);
#endif
