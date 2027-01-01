// The port t30dpy connects to, and the light pen's aperture.
//
// A listener thread accepts each connection and gives it to the emulator's display.c, whose
// worker thread writes the points and reads the pen.
//

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <pdp1/host.h>
#include <pdp1/lightpen.h>

#include "display.h"
#include "hostDisplay.h"

#define PORT_VARIABLE "PDP1_DISPLAY_PORT"
#define PORT_MAX 65535
#define BACKLOG 4
#define WAIT_STEP_MS 5          // how often pdp1_display_wait() looks
#define ACCEPT_RETRY_MS 100     // the delay after an accept() that failed

#define APERTURE_MASK 077       // the aperture IOT uses 6 bits
#define APERTURE_MIN 6          // and takes a smaller value as 6

#define RADIUS2(aperture) (((aperture) / 2) * ((aperture) / 2))

typedef struct
{
    pthread_mutex_t lock;       // for every field but port, which is also read without it
    int port;                   // the port listened on, 0 for none
    int listenFd;
    bool defaultFailed;         // the first point could not open the default port
    int penRadius2;
} Connection;

// The aperture starts as the one in the emulator's example configuration.
static Connection connection = { PTHREAD_MUTEX_INITIALIZER, 0, -1, false, RADIUS2(PEN_APERTURE200) };

static int openPort(Connection *cP, int port);
static int defaultPort(void);
static int listenOn(int port);
static void startWorker(void);
static bool startListener(Connection *cP);
static void *listener(void *argP);
static void sleepMs(int ms);

// Listens for t30dpy on a port, 0 for the default.
// Returns 1 if the library is listening on it, 0 if it is not.
int
pdp1_display_open(int port)
{
int opened;

    pthread_mutex_lock(&(connection.lock));
    opened = openPort(&connection, port);
    pthread_mutex_unlock(&(connection.lock));
    return(opened);
}

// Waits up to ms milliseconds for t30dpy, without a limit if ms is negative.
// Returns 1 if it is connected, 0 if it is not.
int
pdp1_display_wait(int ms)
{
int waited;

    ensureOpen();
    if( !__atomic_load_n(&(connection.port), __ATOMIC_ACQUIRE) )
    {
        return(0);              // nothing can connect
    }

    waited = 0;
    while( getDisplayFD(SCREEN) < 0 )
    {
        if( (ms >= 0) && (waited >= ms) )
        {
            return(0);
        }

        sleepMs(WAIT_STEP_MS);
        waited += WAIT_STEP_MS;
    }

    return(1);
}

// Sets the pen's aperture, as the emulator's aperture IOT does.
void
pen_aperture(int diameter)
{
    diameter &= APERTURE_MASK;
    if( diameter < APERTURE_MIN )
    {
        diameter = APERTURE_MIN;
    }

    pthread_mutex_lock(&(connection.lock));
    connection.penRadius2 = RADIUS2(diameter);

    // Any call into display.c starts its worker thread, which only startWorker() may do.
    if( connection.port )
    {
        setLightpenRadius2(SCREEN, connection.penRadius2);
    }
    pthread_mutex_unlock(&(connection.lock));
}

// Opens the default port if the program has not opened one.
// A failure is reported once, and the program runs on with nothing shown.
void
ensureOpen(void)
{
int port;

    // This is called for every point, so the usual case takes no lock.
    if( __atomic_load_n(&(connection.port), __ATOMIC_ACQUIRE) )
    {
        return;
    }

    pthread_mutex_lock(&(connection.lock));
    if( !connection.port && !connection.defaultFailed )
    {
        if( !openPort(&connection, 0) )
        {
            connection.defaultFailed = true;
            if( (port = defaultPort()) < 0 )
            {
                fprintf(stderr, "pdp1 display: %s is not a port number, nothing will be shown\n", PORT_VARIABLE);
            }
            else
            {
                fprintf(stderr, "pdp1 display: can't listen on port %d, nothing will be shown\n", port);
            }
        }
    }
    pthread_mutex_unlock(&(connection.lock));
}

// Listens on a port, 0 for the default, and starts the threads.
// Returns 1 if the library is listening on it, 0 if it is not.
// Called with the lock held.
static int
openPort(Connection *cP, int port)
{
    if( port == 0 )
    {
        if( cP->port )
        {
            return(1);          // any port will do
        }

        port = defaultPort();
    }

    if( cP->port )
    {
        return( cP->port == port );
    }

    // A program whose port is refused can go on drawing, so the worker is started first.
    startWorker();
    if( (port < 1) || (port > PORT_MAX) )
    {
        return(0);
    }

    if( (cP->listenFd = listenOn(port)) < 0 )
    {
        return(0);
    }

    if( !startListener(cP) )
    {
        close(cP->listenFd);
        cP->listenFd = -1;
        return(0);
    }

    __atomic_store_n(&(cP->port), port, __ATOMIC_RELEASE);
    return(1);
}

// Returns the port the environment gives, or the library's default.
// A value that is not a number is returned as -1, which no port matches.
static int
defaultPort(void)
{
const char *valueP;
char *endP;
long port;

    valueP = getenv(PORT_VARIABLE);
    if( !valueP || !*valueP )
    {
        return(PDP1_DISPLAY_PORT_DEFAULT);
    }

    port = strtol(valueP, &endP, 10);
    if( *endP || (port < 1) || (port > PORT_MAX) )
    {
        return(-1);
    }

    return((int)port);
}

// Opens a listening socket on every interface, since t30dpy can run on another machine.
// Returns its fd, or -1 if the port is not available.
static int
listenOn(int port)
{
int fd;
int on;
struct sockaddr_in address;

    if( (fd = socket(AF_INET, (SOCK_STREAM | SOCK_CLOEXEC), 0)) < 0 )
    {
        return(-1);
    }

    // Without this a program cannot be run again until its last connection has timed out.
    // It does not let two programs listen on one port.
    on = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons((uint16_t)port);
    if( (bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0) || (listen(fd, BACKLOG) < 0) )
    {
        close(fd);
        return(-1);
    }

    return(fd);
}

// Starts display.c's worker with every signal blocked, if it is not running.
// Notes:
// - A write to a t30dpy that has gone raises SIGPIPE in the worker, which would end the program.
// - A thread starts with the mask of the one that creates it, and display.c creates its worker in
//   the first call it gets, so that call is made here.
static void
startWorker(void)
{
sigset_t all;
sigset_t saved;

    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &saved);
    getDisplayFD(SCREEN);
    pthread_sigmask(SIG_SETMASK, &saved, NULL);
}

// Starts the listener with every signal blocked, which leaves them for the program's threads.
// Returns false if it cannot be started.
static bool
startListener(Connection *cP)
{
sigset_t all;
sigset_t saved;
pthread_t thread;
bool started;

    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &saved);
    started = (pthread_create(&thread, NULL, listener, cP) == 0);
    pthread_sigmask(SIG_SETMASK, &saved, NULL);

    if( started )
    {
        pthread_detach(thread);
    }

    return(started);
}

// Gives each connection to display.c, which closes the one it replaces.
static void *
listener(void *argP)
{
Connection *cP;
int listenFd;
int fd;

    cP = argP;
    pthread_mutex_lock(&(cP->lock));
    listenFd = cP->listenFd;
    pthread_mutex_unlock(&(cP->lock));

    while( true )
    {
        if( (fd = accept4(listenFd, NULL, NULL, SOCK_CLOEXEC)) < 0 )
        {
            if( (errno != EINTR) && (errno != ECONNABORTED) )
            {
                sleepMs(ACCEPT_RETRY_MS);   // out of descriptors, most likely
            }

            continue;
        }

        // display.c keeps a new aperture only for a screen that is connected.
        // One set while none was is passed on here, under the lock so that it is the latest.
        pthread_mutex_lock(&(cP->lock));
        setDisplayFD(SCREEN, fd);
        setLightpenRadius2(SCREEN, cP->penRadius2);
        pthread_mutex_unlock(&(cP->lock));
    }

    return(NULL);
}

// Sleeps for ms milliseconds, signals or not.
static void
sleepMs(int ms)
{
struct timespec left;

    left.tv_sec = ms / 1000;
    left.tv_nsec = (ms % 1000) * 1000000L;
    while( (nanosleep(&left, &left) < 0) && (errno == EINTR) )
    {
    }
}
