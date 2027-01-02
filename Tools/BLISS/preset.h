// preset.h - the PRESET attribute.

#ifndef _PRESET_H
#define _PRESET_H

#include "tree.h"

InitItem *parsePreset(struct Compiler *compP, const Symbol *symbolP, bool isPermanent, NodeList *storesP);

#endif
