// Tests the host display library's port, Type 30 and light pen.
//
// usage: testType30 test port [control]
//
// Each test is its own process, since the library opens one port for the life of a program.
// With "control" a test sets up the one condition that must make it fail.
// Exits 0 if every check passed, 1 if one failed.
//
// 01-Jan-2027 Claude - initial version

#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

#include <pdp1/host.h>
#include <pdp1/type30.h>
#include <type30/type30utils.h>

#include "client.h"

#define PACED_POINTS 200000     // 10 seconds of them
#define ROUNDS 10

static Client clients[2];
static int ownDisplayCalls;

// Two names the emulator's display.c also has.
// A program can have its own, and the library must not call them.
int
display(void)
{
    return(++ownDisplayCalls);
}

int
checkLightpen(void)
{
    return(++ownDisplayCalls);
}

// H1. Coordinates and levels, with the port opened by the first point.
static void
testPoints(int port)
{
static const int places[][4] = {
    { -511, -511, 1, 1 }, { 511, 511, 1023, 1023 }, { -511, 511, 1, 1023 }, { 511, -511, 1023, 1 },
    { 0, 0, 512, 512 }, { -1, -1, 511, 511 }
};
Client *cP;
char name[16];
int i;
int wanted;
bool right;

    cP = &clients[0];
    snprintf(name, sizeof(name), "%d", port);
    setenv("PDP1_DISPLAY_PORT", name, 1);
    __dpy(0, 0);
    check(clientOpen(cP, port), "the first point opens the port in PDP1_DISPLAY_PORT");
    check(pdp1_display_wait(2000) == 1, "pdp1_display_wait sees the client");

    for( i = 0; i < 6; ++i )
    {
        __dpy(places[i][0], places[i][1]);
    }

    for( i = 0; i < 8; ++i )
    {
        __dpy(i, 0, i);
    }

    __dpyi(7, -7);
    __dpyi(7, -7, 6);

    wanted = 16;
    check(clientCount(cP, wanted) == wanted, "every point arrives, and only those");
    right = true;
    for( i = 0; i < 6; ++i )
    {
        if( (WORD_X(cP->words[i]) != places[i][2]) || (WORD_Y(cP->words[i]) != places[i][3]) )
        {
            printf("    (%d, %d) drawn at %d, %d\n", places[i][0], places[i][1],
                WORD_X(cP->words[i]), WORD_Y(cP->words[i]));
            right = false;
        }
    }
    check(right, "corners, center and -1 in place");

    right = (WORD_LEVEL(cP->words[0]) == T30_LEVEL);
    for( i = 0; i < 8; ++i )
    {
        right = right && (WORD_LEVEL(cP->words[6 + i]) == i);
    }
    check(right, "levels 0 to 7, and T30_LEVEL when left out");
    check((WORD_LEVEL(cP->words[14]) == T30_LEVEL) && (WORD_LEVEL(cP->words[15]) == 6) &&
        (WORD_X(cP->words[14]) == 519) && (WORD_Y(cP->words[14]) == 505), "__dpyi");
    check(ownDisplayCalls == 0, "the program's own display() is not called");
}

// H2. The pace, and that no point is lost at it.
static void
testPace(int port)
{
Client *cP;
double start;
double took;
int i;
int count;
bool inOrder;

    cP = &clients[0];
    pdp1_display_open(port);
    clientOpen(cP, port);
    pdp1_display_wait(2000);
    start = seconds();
    for( i = 0; i < PACED_POINTS; ++i )
    {
        __dpyi((i % 1023) - 511, ((i / 1023) % 1023) - 511);
    }
    took = seconds() - start;
    printf("    %d points in %.3f s, %.0f a second\n", PACED_POINTS, took, PACED_POINTS / took);
    check((took > 9.8) && (took < 10.2), "20,000 points a second to 2%");

    count = clientCount(cP, PACED_POINTS);
    inOrder = (count == PACED_POINTS);
    for( i = 0; inOrder && (i < PACED_POINTS); ++i )
    {
        inOrder = (WORD_X(cP->words[i]) == ((i % 1023) + 1)) && (WORD_Y(cP->words[i]) == (((i / 1023) % 1023) + 1));
    }
    check(inOrder, "every point arrives in order");
}

// H3. __dpy's value, and the aperture. The control keeps the pen lifted.
static void
testPen(int port, bool control)
{
Client *cP;

    cP = &clients[0];
    pen_aperture(PEN_APERTURE050);      // before the port is open
    pdp1_display_open(port);
    clientOpen(cP, port);
    pdp1_display_wait(2000);
    clientPen(cP, 100, -100, control);
    check(__dpy(100, -100) == 1, "a point under the pen is a hit");
    check(__dpy(110, -100) == 0, "one 10 away is not, at 0.05 inch");
    pen_aperture(PEN_APERTURE300);
    check(__dpy(110, -100) == 1, "one 10 away is, at 0.30 inch");
    check(__dpy(120, -100) == 0, "one 20 away is not");
    clientPen(cP, 0, 0, true);
    check(__dpy(100, -100) == 0, "nothing is a hit with the pen lifted");
}

// H3b. An aperture set while no client is connected applies to the next one.
static void
testAperture(int port)
{
    pdp1_display_open(port);
    clientOpen(&clients[0], port);
    pdp1_display_wait(2000);
    pen_aperture(PEN_APERTURE050);
    clientClose(&clients[0]);
    usleep(100000);
    check(pdp1_display_wait(0) == 0, "the client has gone");
    pen_aperture(PEN_APERTURE300);
    clientOpen(&clients[1], port);
    pdp1_display_wait(2000);
    clientPen(&clients[1], 100, 100, false);
    check(__dpy(110, 100) == 1, "the aperture set between clients is used");
}

// H4. A client leaving, and another taking its place, with the program drawing all the time.
static void
testReconnect(int port)
{
int blocked;
int others;
int i;
int j;
int arrived;
double end;

    pdp1_display_open(port);

    // The clients' threads do not exist yet, so every thread but this one is the library's.
    others = libraryThreads(&blocked);
    check((others == 2) && (blocked == 2), "the library's threads block SIGPIPE");
    check(!blocksSigpipe(getpid()), "the program's thread does not");

    arrived = 0;
    for( i = 0; i < ROUNDS; ++i )
    {
        clientOpen(&clients[i & 1], port);
        pdp1_display_wait(2000);
        for( j = 0; j < 4000; ++j )
        {
            __dpy(i, j & 511);
        }
        arrived += (clientCount(&clients[i & 1], 4000) == 4000);

        // Points are on their way when the client goes.
        for( j = 0; j < 400; ++j )
        {
            __dpy(i, j & 511);
        }
        clientClose(&clients[i & 1]);
        end = seconds() + 0.1;
        while( seconds() < end )
        {
            __dpy(i, 0);
        }
    }
    printf("    %d of %d clients got all their points\n", arrived, ROUNDS);
    check(arrived == ROUNDS, "each new client is drawn on");
}

// H5. A port another program has. The control asks for a free one.
static void
testPortInUse(int port, bool control)
{
int ready[2];
char byte;
pid_t child;
double end;

    if( pipe(ready) < 0 )
    {
        check(false, "pipe");
        return;
    }

    if( !(child = fork()) )
    {
        byte = (char)pdp1_display_open(port);
        if( write(ready[1], &byte, 1) != 1 )
        {
            _exit(1);
        }

        end = seconds() + 1.5;
        while( seconds() < end )
        {
            __dpy(33, 44);
        }
        _exit(0);
    }

    byte = 0;
    check((read(ready[0], &byte, 1) == 1) && (byte == 1), "the first program has the port");
    check(pdp1_display_open((control)?(port + 1):port) == 0, "the second is refused it");
    check(clientOpen(&clients[0], port), "a client can still connect to the first");
    check(clientCount(&clients[0], 1000) >= 1000, "and gets its points");
    check((WORD_X(clients[0].words[500]) == 545) && (WORD_Y(clients[0].words[500]) == 556), "the right ones");
    if( !control )
    {
        check(pdp1_display_open(port + 1) == 1, "the second can have another port");
        check(pdp1_display_open(port + 2) == 0, "but not two");
    }
    waitpid(child, NULL, 0);
}

// H5b. A program that has drawn with no port to be had, and then opens another one.
static void
testSecondPort(int port)
{
char name[16];
int blocked;
int others;
pid_t child;

    if( !(child = fork()) )
    {
        pdp1_display_open(port);
        sleep(2);
        _exit(0);
    }

    usleep(200000);
    snprintf(name, sizeof(name), "%d", port);
    setenv("PDP1_DISPLAY_PORT", name, 1);
    __dpy(0, 0);
    check(pdp1_display_wait(0) == 0, "the default port is refused");
    check(pdp1_display_open(port + 1) == 1, "another one is opened");
    others = libraryThreads(&blocked);
    check((others == 2) && (blocked == 2), "the library's threads block SIGPIPE");
    kill(child, SIGKILL);
    waitpid(child, NULL, 0);
}

// H15. The Type 30's tools. The control keeps the pen lifted.
static void
testTools(int port, bool control)
{
Client *cP;
int x;
int y;

    cP = &clients[0];
    pdp1_display_open(port);
    clientOpen(cP, port);
    pdp1_display_wait(2000);

    clientPen(cP, 110, 100, control);
    x = 100;
    y = 100;
    check(trackPen(&x, &y) == 1, "trackPen sees a pen that moved by 10");
    check((abs(x - 110) <= 16) && (abs(y - 100) <= 16) && ((x != 100) || (y != 100)), "and gives its new place");

    clientPen(cP, 0, 0, true);
    x = 100;
    y = 100;
    check((trackPen(&x, &y) == 0) && (x == 100) && (y == 100), "trackPen leaves the place with the pen lifted");

    if( !control )                      // findPen does not return until there is a hit
    {
        clientPen(cP, 200, -300, false);
        findPen(&x, &y);
        printf("    pen at 200, -300, found at %d, %d\n", x, y);
        check((((x - 200) * (x - 200)) + ((y + 300) * (y + 300))) < 121, "findPen finds the pen");
    }
}

int
main(int argc, char **argv)
{
const char *testP;
int port;
bool control;

    if( argc < 3 )
    {
        fprintf(stderr, "usage: testType30 test port [control]\n");
        return(2);
    }

    setvbuf(stdout, NULL, _IONBF, 0);   // H5 forks
    testP = argv[1];
    port = atoi(argv[2]);
    control = (argc > 3);
    if( !strcmp(testP, "H1") )
    {
        testPoints(port);
    }
    else if( !strcmp(testP, "H2") )
    {
        testPace(port);
    }
    else if( !strcmp(testP, "H3") )
    {
        testPen(port, control);
    }
    else if( !strcmp(testP, "H3b") )
    {
        testAperture(port);
    }
    else if( !strcmp(testP, "H4") )
    {
        testReconnect(port);
    }
    else if( !strcmp(testP, "H5") )
    {
        testPortInUse(port, control);
    }
    else if( !strcmp(testP, "H5b") )
    {
        testSecondPort(port);
    }
    else if( !strcmp(testP, "H15") )
    {
        testTools(port, control);
    }
    else
    {
        fprintf(stderr, "no test %s\n", testP);
        return(2);
    }

    return( (failures)?1:0 );
}
