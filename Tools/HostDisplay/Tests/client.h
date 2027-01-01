// A stand-in for t30dpy, for the host display library's tests.
// It is a thread that connects to the library's port and keeps every word.
//
// 01-Jan-2027 Claude - initial version

#ifndef CLIENT_H
#define CLIENT_H

#include <pthread.h>
#include <stdbool.h>

#define MAXWORDS 400000

#define WORD_X(w) ((int)((w) & 1023))
#define WORD_Y(w) ((int)(((w) >> 10) & 1023))
#define WORD_LEVEL(w) ((int)(((w) >> 20) & 7))

typedef struct
{
    int fd;
    pthread_t thread;
    bool stop;                  // atomic
    int count;                  // atomic, words kept
    unsigned int words[MAXWORDS];
} Client;

extern int failures;            // how many checks have failed

void check(bool passed, const char *whatP);
double seconds(void);
bool clientOpen(Client *cP, int port);
void clientClose(Client *cP);
int clientCount(Client *cP, int wanted);
bool blocksSigpipe(int thread);
int libraryThreads(int *blockedP);
void clientPen(Client *cP, int x, int y, bool lifted);

#endif
