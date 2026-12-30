// devices.h - the devices a program's files are on.

#ifndef _DEVICES_H
#define _DEVICES_H

#include "tree.h"

// The most characters of c1's options for a file, with the comma before each.
// The library has storage for MAX_MODE characters in a_file.c.
#define MAX_OPTIONS 40

bool isDevice(const char *nameP);
bool isOnDevice(const char *fileNameP, const char *deviceP);
bool isRaw(const char *fileNameP);
bool isOnlyPdp1(const char *fileNameP);
bool isDeviceHeader(const char *headerP);
void needDevice(Compiler *compP, const char *nameP, const char *argumentsP);
void addFileDevices(Compiler *compP, const char *fileNameP);
void bufferHostFiles(Compiler *compP);
void needFileDevices(Compiler *compP, SourcePos pos, const char *fileNameP);

#endif
