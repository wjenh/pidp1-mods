// main.c - SNOBOL4 for the PDP-1.
// It starts the system then compiles the program and runs it.
//
// usage: snobol [-s] [file] [unit=file ...]
//
// The program is in the file or is typed on the console when no file is given.
// The other words give files to units, from 1 to 99, as in 5=data.txt for INPUT.
// -s writes the statistics of the run when it ends.

// On the host these options can come before -s, but not after it:
//     -v        prints the version and exits
//     -heap N   gives the heap N words, up to 65534
//     -code     lists the compiled code and does not run it
//     -nodes    writes the nodes of a pattern assigned to OUTPUT
//     -typewriter   exchanges characters on the console as on the PDP-1's typewriter
//
// 1-Jan-2027 wje initial version
// 2-Jan-2027 wje/claude various optimizations for tables and code generation, add -v for version
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snobol.h"

#define VERSION "v1.2 2-Jan-27"

#define HEAP 23598              // the words the heap has on the PDP-1, in the standard build
#define LARGEST_HEAP 65534      // all the addresses of 16 bits but 0 and 1, which are never a block's

// Compiles the program and runs it, or lists its code.
// Returns 1 when the start line is wrong, 2 when an option is, or 0 after a listing.
// A run ends by exit.
int
main(int argc, char **argv)
{
int heap;
int listing;
#ifndef __c1__
long asked;
#endif

    heap = HEAP;
    listing = 0;
#ifndef __c1__
    while( (argc > 1) && (argv[1][0] == '-') && (strcmp(argv[1], "-s") != 0) )
    {
        if( (strcmp(argv[1], "-heap") == 0) && (argc > 2) )
        {
            asked = strtol(argv[2], NULL, 10);
            if( asked > LARGEST_HEAP )
            {
                fprintf(stderr, "snobol: -heap can be at most %d\n", LARGEST_HEAP);
                return( 2 );
            }
            heap = (int)asked;
            argc--;
            argv++;
        }
        else if( strcmp(argv[1], "-v") == 0 )
        {
            printf("%s\n", VERSION);
            exit(0);
        }
        else if( strcmp(argv[1], "-code") == 0 )
        {
            listing = 1;
        }
        else if( strcmp(argv[1], "-nodes") == 0 )
        {
            listingNodes = 1;
        }
        else if( strcmp(argv[1], "-typewriter") == 0 )
        {
            typewriterConsole = 1;
        }
        else
        {
            fprintf(stderr,
                "usage: snobol [-v] [-heap N] [-code] [-nodes] [-typewriter] [-s] [file] [unit=file ...]\n");
            return( 2 );
        }
        argc--;
        argv++;
    }
#endif
#ifdef __c1__
    atexit(cutRun);
#endif
    machine.started = milliseconds();
    machine.compiled = -1;
    startConsole();
    startHeap(heap);
    startTables();
    if( !startUnits(argc - 1, argv + 1) )
    {
        return( 1 );
    }
    compileProgram();
#ifndef __c1__
    if( listing )
    {
        listProgram();
        return( 0 );
    }
#endif
    // Code that is not run again can be collected, so nothing keeps all of it.
    machine.root[FIRST_CODE] = 0;
    machine.root[LAST_CODE] = 0;
    endProgram();
    machine.compiled = milliseconds();
    run();
    return( 0 );
}
