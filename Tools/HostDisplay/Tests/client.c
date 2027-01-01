// A stand-in for t30dpy, for the host display library's tests.
//
// 01-Jan-2027 Claude - initial version

#include <dirent.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "client.h"

#define PEN_SETTLE_MS 60        // the worker reads the pen within 10 ms, its filters settle in 25
#define MASK_SETTLE_US 100000

int failures;

void
check(bool passed, const char *whatP)
{
    printf("  %s: %s\n", (passed)?"ok":"FAIL", whatP);
    if( !passed )
    {
        ++failures;
    }
}

double
seconds(void)
{
struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return( (double)now.tv_sec + ((double)now.tv_nsec / 1e9) );
}

// Keeps what arrives until told to stop or the library closes the connection.
static void *
reader(void *argP)
{
Client *cP;
struct pollfd poller;
int have;
int got;
char *bytesP;

    cP = argP;
    bytesP = (char *)cP->words;
    have = 0;
    poller.fd = cP->fd;
    poller.events = POLLIN;
    while( !__atomic_load_n(&(cP->stop), __ATOMIC_ACQUIRE) && (have < (int)sizeof(cP->words)) )
    {
        if( poll(&poller, 1, 10) <= 0 )
        {
            continue;
        }

        if( (got = read(cP->fd, (bytesP + have), (sizeof(cP->words) - (size_t)have))) <= 0 )
        {
            break;
        }

        have += got;
        __atomic_store_n(&(cP->count), (have / 4), __ATOMIC_RELEASE);
    }

    return(NULL);
}

// Connects as t30dpy does.
// Returns false if the port refuses.
bool
clientOpen(Client *cP, int port)
{
struct sockaddr_in address;

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons((unsigned short)port);
    cP->fd = socket(AF_INET, SOCK_STREAM, 0);
    cP->stop = false;
    cP->count = 0;
    if( connect(cP->fd, (struct sockaddr *)&address, sizeof(address)) < 0 )
    {
        close(cP->fd);
        return(false);
    }

    pthread_create(&(cP->thread), NULL, reader, cP);
    return(true);
}

void
clientClose(Client *cP)
{
    __atomic_store_n(&(cP->stop), true, __ATOMIC_RELEASE);
    pthread_join(cP->thread, NULL);
    close(cP->fd);
}

// Waits for a number of words, up to 2 seconds.
// Returns how many there are.
int
clientCount(Client *cP, int wanted)
{
double end;

    end = seconds() + 2.0;
    while( (__atomic_load_n(&(cP->count), __ATOMIC_ACQUIRE) < wanted) && (seconds() < end) )
    {
        usleep(1000);
    }

    return( __atomic_load_n(&(cP->count), __ATOMIC_ACQUIRE) );
}

static unsigned int
ones(int value)
{
    return( (unsigned int)((value < 0)?(value - 1):value) & 1023 );
}

// Lifts the pen and, unless lifted is set, puts it down again at a place.
void
clientPen(Client *cP, int x, int y, bool lifted)
{
unsigned int word;

    word = 0xFF100000;
    if( write(cP->fd, &word, 4) != 4 )
    {
        check(false, "pen up sent");
    }

    if( !lifted )
    {
        word = (0xFF000000 | (ones(x) << 10) | ones(y));
        if( write(cP->fd, &word, 4) != 4 )
        {
            check(false, "pen position sent");
        }
    }

    usleep(PEN_SETTLE_MS * 1000);
}

// Returns whether a thread of this process has SIGPIPE blocked.
bool
blocksSigpipe(int thread)
{
char name[300];
char line[200];
unsigned long long mask;
FILE *fP;

    mask = 0;
    snprintf(name, sizeof(name), "/proc/self/task/%d/status", thread);
    if( (fP = fopen(name, "r")) )
    {
        while( fgets(line, sizeof(line), fP) )
        {
            sscanf(line, "SigBlk: %llx", &mask);
        }
        fclose(fP);
    }

    return( ((mask >> (SIGPIPE - 1)) & 1) != 0 );
}

// Counts this process's threads other than the first, and those of them that have SIGPIPE blocked.
// Returns how many there are.
int
libraryThreads(int *blockedP)
{
DIR *dirP;
struct dirent *entryP;
int thread;
int others;

    // glibc starts a thread with every signal blocked, and gives it its mask a moment later.
    usleep(MASK_SETTLE_US);
    *blockedP = 0;
    others = 0;
    dirP = opendir("/proc/self/task");
    while( (entryP = readdir(dirP)) )
    {
        thread = atoi(entryP->d_name);
        if( thread && (thread != getpid()) )
        {
            ++others;
            *blockedP += blocksSigpipe(thread);
        }
    }
    closedir(dirP);
    printf("    %d library threads, %d block SIGPIPE\n", others, *blockedP);
    return(others);
}
