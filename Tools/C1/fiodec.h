// fiodec.h - FIODEC for c1, the ASCII-to-FIODEC table and the packing of a
// __fiodec literal.

#ifndef FIODEC_H
#define FIODEC_H

#define FIO_LOWER 072       // the lower-case shift
#define FIO_UPPER 074       // the upper-case shift
#define FIO_STOP 013        // the stop code, which pads a block and ends it

int fiodecBadChar(const unsigned short *charsP, int len);
int fiodecPack(const unsigned short *charsP, int len, unsigned int *wordsP);

#endif
