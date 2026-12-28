// devices.h - the devices a program's files are on.

#ifndef _DEVICES_H
#define _DEVICES_H

#include "tree.h"

bool isDevice(const char *nameP);
bool isOnDevice(const char *fileNameP, const char *deviceP);
bool isRaw(const char *fileNameP);
void needDevice(Compiler *compP, const char *nameP, const char *argumentsP);
void needFileDevices(Compiler *compP, const char *fileNameP);

#endif
