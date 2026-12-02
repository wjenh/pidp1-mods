/*
 * Create an index of fortunes from quotes.txt in quotes.dat.
 * This is used by the fortune program to quickly select a fortune.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "fortune.h"

// #define DEBUG

static char line[256];

int
main(void)
{
unsigned int count;
long offset;
FILE *txt, *dat;

    printf("Indexing.\n");

    #pragma device(ufs(2))
    txt = fopen(TXTFILE, "r");
    dat = fopen(IDXFILE, "wb");
    if(!txt || !dat)
    {
        printf("File open failed.\n");
        return(1);
    }

    // Write a placeholder for the count
    count = 0;
    fwrite(&count, sizeof(unsigned int), 1, dat);

    // The first quote always starts at 0
    offset = 0;
    fwrite(&offset, sizeof(long), 1, dat);

    while( fgets(line, sizeof(line), txt) )
    {
        offset = ftell(txt);
        fwrite(&offset, sizeof(long), 1, dat);
        ++count;
#ifdef DEBUG
        printf("count %d offset %u\n", count, offset);
#endif
    }

    // Write the actual count
    fseek(dat, 0, SEEK_SET);

    fwrite(&count, sizeof(unsigned int), 1, dat);

    fclose(txt);
    fclose(dat);
    printf("Indexed %u quotes.\n", count);
    return(0);
}
