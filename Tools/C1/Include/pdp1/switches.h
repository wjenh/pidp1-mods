/* pdp1/switches.h - the panel test switches, sense switches, and program flags
 * unsigned int getTestSwitches(void)  read the test switches as an 18 bit unsigned int value
 * int getSenseSwitches(void)          read the sense switches as the low 6 bits in an int
 * int getProgramFlags(void)           read the program flags as the low 6 bits in an int
 * void setProgramFlabs(int flags)     set the program flags from the low 6 bits in an int
 *
 * 09-Dec-2026 wje - initial version
*/

#ifndef _C1_PDP1_SWITCHES_H
#define _C1_PDP1_SWITCHES_H

unsigned int getTestSwitches(void);
int getSenseSwitch(int num);
int getProgramFlag(int flag);
void setProgramFlag(int flag);
void clearProgramFlag(int flag);

#endif
