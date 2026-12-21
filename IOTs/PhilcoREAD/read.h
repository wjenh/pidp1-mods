// The Philco READ display system's entry points.
// READ shares devices 36 and 46 with the IBM 1301 disk's 131D channel so it is built into
// the disk's IOT 10 plugin.
// It delegates READ's IOTs when philcoread is on.
// Every call is made on the emulator thread except readUpdate(), which runs in the SIGHUP handler.
//
// 21-Dec-2026 wje - STSS review and cleanup.

#ifndef READ_H
#define READ_H

#include <stdbool.h>
#include "pdp1.h"

// The devices READ handles and the IOT subcodes, (MB >> 6) & 037, that are READ's.
#define READ_DEV_SWM 046                // sim 720346, swm+5000 725546
#define READ_DEV_RLM 036                // rlm 720036
#define READ_DEV_RKB 037                // rkb 720037
#define READ_SUB_SIM 003
#define READ_SUB_SWM 015
#define READ_SUB_RLM 000
#define READ_SUB_RKB 000

bool readEnabled(void);
bool readClaims(int dev, int sub);
void readIot(PDP1 *pdp1P, int dev, int sub);
void readStart(void);
void readStop(void);
void readUpdate(void);
void readPowerClear(void);
void readPoll(PDP1 *pdp1P);

#endif
