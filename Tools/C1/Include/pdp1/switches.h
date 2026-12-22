/* pdp1/switches.h - the panel test switches, sense switches, and program flags
 * unsigned int getTestSwitches(void)  read the test switches as an 18 bit unsigned int value
 * int getSenseSwitch(int num)         return 1 if sense switch num, 1 to 6, is on, else 0
 * int getProgramFlag(int flag)        return 1 if program flag flag, 1 to 6, is set, else 0
 * void setProgramFlag(int flag)       set program flag flag, 1 to 6, or all of them for 7
 * void clearProgramFlag(int flag)     clear program flag flag, 1 to 6, or all of them for 7
 *
 * 09-Dec-2026 wje - initial version
 * 22-Dec-2026 claude - the comment names the functions declared here.
*/

#ifndef _C1_PDP1_SWITCHES_H
#define _C1_PDP1_SWITCHES_H

unsigned int getTestSwitches(void);
int getSenseSwitch(int num);
int getProgramFlag(int flag);
void setProgramFlag(int flag);
void clearProgramFlag(int flag);

#endif
