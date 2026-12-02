#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

#include "fortune.h"

// #define DEBUG

char buffer[256];

int
main(void)
{
unsigned int count, pick, len;
long loc;
FILE *txt, *dat;
long bounds[2]; // bounds[0] = start byte, bounds[1] = end byte

    fputs("My crystal ball says...\n", stdout);

    #pragma device(ufs(2))
    txt = fopen(TXTFILE, "r");
    dat = fopen(IDXFILE, "rb");
    if(!dat || !txt)
    {
        printf("Can't open fortune files.\n");
        return(1);
    }

    // 1. Read total quote count
    if( (fread(&count, sizeof(unsigned int), 1, dat) != 1) || (count == 0) )
    {
        printf("Can't read fortune index.\n");
        return(1);
    }

#ifdef DEBUG
    printf("%u fortunes.\n", count);
#endif

    // 2. Pick a random index and jump straight to its offset in the .dat file
    srand(time(NULL));
    pick = rand() % count;

    loc = (long)((pick * sizeof(long)) + sizeof(unsigned int));
    fseek(dat, loc, SEEK_SET);
    fread(bounds, sizeof(long), 2, dat);
    fclose(dat);

    len = bounds[1] - bounds[0];

#ifdef DEBUG
    printf("picked %u, offset %lu bounds %lu,%lu length %u.\n", pick, loc, bounds[0], bounds[1], len);
#endif

    // 4. Jump straight to the quote in the text file and print it
    fseek(txt, bounds[0], SEEK_SET);
    fread(buffer, 1, len, txt);
    buffer[len] = '\0';

    fputs(buffer, stdout);

    fclose(txt);
    return(0);
}

