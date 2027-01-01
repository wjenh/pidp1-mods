// The Type 340 display, implements the calls in <pdp1/type340.h>.
//
// The emulator's type340emu.c runs the display lists in a thread it starts.
// It reads a list through a high speed channel by bank and an address in the bank.
// The channel here reads the program's arrays instead of the PDP-1's memory.
// Banks 0 to 7 are the linker section that holds the T340_LIST arrays.
// Each of the others is a window into one ordinary array.
//

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include <pdp1/host.h>
#include <pdp1/type340.h>

#include "pdp1.h"
#include "highSpeedChannels.h"
#include "type340emu.h"
#include "hostDisplay.h"

#define WORD_MASK 0777777
#define BANK_WORDS 4096
#define BANK_SHIFT 12
#define JUMP_WORDS 8192             // what the 13 bits of a jump word reach
#define JUMP_MASK (JUMP_WORDS - 1)

#define FIRST_WINDOW 8              // the bank of the first window
#define WINDOWS 8
#define SECTION_WORDS (FIRST_WINDOW * BANK_WORDS)

#define WAIT_STEP_NS 20000          // how often t340_wait() looks

// What the 340 reads where there is no list, this word and then a halt.
// In each of the modes that draw, this word draws nothing and ends the mode.
#define ESCAPE_WORD 0404037

typedef struct
{
    pthread_mutex_t lock;           // for the windows, and for the command queue, which takes one producer
    PDP1 pdp;                       // its core holds only the words the 340 deposits
    HSCChannel channel;
    int *windows[WINDOWS];          // atomic, the array each one is on, NULL for none
    int nextWindow;                 // the next one to use
    int lastWindow;                 // the one last started, -1 for none

    // Atomic, both are counts of commands, and together they tell if the last list has begun.
    unsigned int startCommand;      // the last start, as the queue counts it
    unsigned int takenCommand;      // the last one the 340 had taken when it read a word

    // Used only by the 340's thread.
    int lastWord;                   // the word it read last
    bool escaped;                   // ESCAPE_WORD was the last one
    bool reported;
} Type340;

static Type340 type340 = { .lock = PTHREAD_MUTEX_INITIALIZER, .pdp = { .run = 1 }, .lastWindow = -1 };

// The list that stops the 340.
// It also makes sure that there is a section, which the linker's two names below need.
static int haltList[] T340_LIST = { T340_HALT, T340_HALT };

extern int __start_t340lists[];
extern int __stop_t340lists[];

extern bool predictLightpen(int screenNo, int *xP, int *yP);    // the emulator's display.c

static void startList(Type340 *tP, int *listP);
static void startThread(Type340 *tP);
static void sendCommand(int command, int address);
static int listAddress(Type340 *tP, int *listP);
static int sectionOffset(const int *wordP);
static void waitForQueue(void);
static int *wordAt(Type340 *tP, int address);
static void moveDeposit(Type340 *tP);
static int outsideWord(Type340 *tP, int address);

// Runs a list from its first word, in place of any that is running.
void
t340_start(int *list)
{
    ensureOpen();
    pthread_mutex_lock(&(type340.lock));
    startList(&type340, list);
    pthread_mutex_unlock(&(type340.lock));
}

// Stops the 340, which has T340_STOPPED set when it has stopped.
void
t340_stop(void)
{
    t340_start(haltList);
}

// Continues a list after a pen hit.
// The flags are cleared here as well as by the 340's thread, or a program that looks at them
// before the thread has run would count one hit twice.
void
t340_resume(void)
{
    pthread_mutex_lock(&(type340.lock));
    if( emuIsPaused() || (emuGetFlags() & FLAG_LP) )
    {
        emuClearFlags();
    }
    sendCommand(EMU_CMD_RESUME, 0);
    pthread_mutex_unlock(&(type340.lock));
}

// Clears the flags, and the 340 neither starts nor stops.
void
t340_clear(void)
{
    emuClearFlags();
}

// Returns the flags, T340_PENHIT, T340_STOPPED, T340_VEDGE and T340_HEDGE.
// Notes:
// - Until the 340 has read a word of the list started last, the flags can be the list before's.
// - The 340 sets its stop flag at the halt, and has stopped only when the halt's time is up.
//   The flag is not given before then, so once it is cleared it stays clear until the next stop.
int
t340_flags(void)
{
int flags;
int result;

    if( (int)(__atomic_load_n(&(type340.takenCommand), __ATOMIC_ACQUIRE) -
        __atomic_load_n(&(type340.startCommand), __ATOMIC_ACQUIRE)) < 0 )
    {
        return(0);
    }

    flags = emuGetFlags();
    if( !atomic_load_explicit(&(getEmuControlP()->responseSent), memory_order_acquire) )
    {
        flags &= ~FLAG_STOP;
    }

    result = 0;
    if( flags & FLAG_LP )
    {
        result |= T340_PENHIT;
    }
    if( flags & FLAG_STOP )
    {
        result |= T340_STOPPED;
    }
    if( flags & FLAG_VEDGE )
    {
        result |= T340_VEDGE;
    }
    if( flags & FLAG_HEDGE )
    {
        result |= T340_HEDGE;
    }

    return(result);
}

// Waits for a flag to be set.
// Returns the flags.
int
t340_wait(void)
{
struct timespec step;
int flags;

    step.tv_sec = 0;
    step.tv_nsec = WAIT_STEP_NS;
    while( !(flags = t340_flags()) )
    {
        nanosleep(&step, NULL);
    }

    return(flags);
}

// Returns the place of the next word the 340 will read, which is one past a halt.
// Returns NULL if no list has been started, or if the place is in none.
int *
t340_where(void)
{
int *wordP;

    wordP = NULL;
    pthread_mutex_lock(&(type340.lock));
    if( emuIsInitialized() )
    {
        wordP = wordAt(&type340, emuGetAddress());
    }
    pthread_mutex_unlock(&(type340.lock));
    return(wordP);
}

// Gets the pen's place, as predicted from its motion, without its lowest bit.
// A NULL pointer's coordinate is not stored.
// Returns 1 if the pen flag is set, 0 if not.
int
t340_pen(int *x, int *y)
{
int screen;
int penX;
int penY;

    ensureOpen();
    emuGetXY(&screen, &penX, &penY);
    predictLightpen(screen, &penX, &penY);
    if( x )
    {
        *x = (penX & SCREEN_MASK & ~1);
    }
    if( y )
    {
        *y = (penY & SCREEN_MASK & ~1);
    }

    return( (t340_flags() & T340_PENHIT)?1:0 );
}

// Returns the address of a word of a T340_LIST array, for a jump, save or deposit word.
// A word that no jump can reach is reported, and the address returned is one where the 340 stops.
int
pdp1_t340_address(const int *wordP)
{
int offset;

    offset = sectionOffset(wordP);
    if( (offset < 0) || (offset >= JUMP_WORDS) )
    {
        fprintf(stderr, "pdp1 display: T340_ADDR was given a word that is not in the first %d of the "
            "T340_LIST arrays\n", JUMP_WORDS);
        return(JUMP_MASK);
    }

    return(offset);
}

// Clears the flags and queues a list for the 340's thread.
// Called with the lock held.
static void
startList(Type340 *tP, int *listP)
{
int address;

    if( !emuIsInitialized() )
    {
        startThread(tP);
    }

    address = listAddress(tP, listP);
    emuClearFlags();
    sendCommand(EMU_CMD_RUN, address);
    __atomic_store_n(&(tP->startCommand), atomic_load_explicit(&(getEmuControlP()->head), memory_order_relaxed),
        __ATOMIC_RELEASE);
}

// Queues a command for the 340's thread and makes sure that the thread is awake to take it.
// Called with the lock held.
// Notes:
// - emuCommandSet() wakes the thread too.
//   This wakeup comes after a fence, so the thread that takes it sees the command, in whatever
//   order emuCommandSet() does the two.
static void
sendCommand(int command, int address)
{
EmuControlP ctlP;

    ctlP = getEmuControlP();
    emuCommandSet(ctlP, command, address);
    atomic_thread_fence(memory_order_seq_cst);
    if( emuIsInitialized() )
    {
        emuWakeup(ctlP);
    }
}

// Starts the 340's thread, with every signal blocked so that the program's threads handle them.
static void
startThread(Type340 *tP)
{
sigset_t all;
sigset_t saved;

    if( (__stop_t340lists - __start_t340lists) > BANK_WORDS )
    {
        fprintf(stderr, "pdp1 display: the T340_LIST arrays are more than %d words, and a list that "
            "crosses a multiple of that will not run correctly\n", BANK_WORDS);
    }

    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &saved);
    emuInitialize(&(tP->pdp));
    pthread_sigmask(SIG_SETMASK, &saved, NULL);

    if( !emuIsInitialized() )
    {
        fprintf(stderr, "pdp1 display: can't start the 340's thread\n");
    }
}

// Returns the address at which the 340 finds a list, giving the list a window if it needs one.
// Notes:
// - The 340 can still be reading the list that was started last, so its window is never reused.
// - It is on that list, and on no earlier one, once it has taken every command.
static int
listAddress(Type340 *tP, int *listP)
{
int offset;
int i;

    offset = sectionOffset(listP);
    if( (offset >= 0) && (offset < SECTION_WORDS) )
    {
        return(offset);
    }

    for( i = 0; (i < WINDOWS) && (tP->windows[i] != listP); ++i )
    {
    }

    if( i == WINDOWS )
    {
        if( tP->nextWindow == tP->lastWindow )
        {
            tP->nextWindow = ((tP->nextWindow + 1) % WINDOWS);
        }

        i = tP->nextWindow;
        tP->nextWindow = ((i + 1) % WINDOWS);
        if( tP->windows[i] )
        {
            waitForQueue();
        }
        __atomic_store_n(&(tP->windows[i]), listP, __ATOMIC_RELEASE);
    }

    tP->lastWindow = i;
    return( (FIRST_WINDOW + i) << BANK_SHIFT );
}

// Returns a word's place in the section, or -1 if it is not in it.
static int
sectionOffset(const int *wordP)
{
    // Two pointers can be compared only within one array, but their values always can.
    if( ((uintptr_t)wordP < (uintptr_t)__start_t340lists) || ((uintptr_t)wordP >= (uintptr_t)__stop_t340lists) )
    {
        return(-1);
    }

    return( (int)(wordP - __start_t340lists) );
}

// Waits until the 340's thread has taken every command.
static void
waitForQueue(void)
{
EmuControlP ctlP;

    ctlP = getEmuControlP();
    while( atomic_load_explicit(&(ctlP->head), memory_order_relaxed) !=
        atomic_load_explicit(&(ctlP->tail), memory_order_acquire) )
    {
        sched_yield();
    }
}

// Returns where the word at one of the 340's addresses is, or NULL if no list is there.
// The length of an ordinary array is not known, so its entire window is taken to be in it.
static int *
wordAt(Type340 *tP, int address)
{
int bank;
int *listP;

    bank = (address >> BANK_SHIFT);
    if( bank < FIRST_WINDOW )
    {
        return( (address < (__stop_t340lists - __start_t340lists))?(__start_t340lists + address):NULL );
    }

    listP = __atomic_load_n(&(tP->windows[bank - FIRST_WINDOW]), __ATOMIC_ACQUIRE);
    return( (listP)?(listP + (address & (BANK_WORDS - 1))):NULL );
}

// Reads a word of a list for the 340.
// Returns 1, since there is always a word to give it.
int
HSCexecute(HSCChannelP channelP, HSCRequestP requestP)
{
Type340 *tP;
int address;
int *wordP;
int word;

    (void)channelP;
    tP = &type340;

    // The 340 has cleared the flags by the time it reads a list's first word.
    __atomic_store_n(&(tP->takenCommand), atomic_load_explicit(&(getEmuControlP()->tail), memory_order_relaxed),
        __ATOMIC_RELEASE);
    moveDeposit(tP);
    address = ((requestP->memBank << BANK_SHIFT) | requestP->memAddr);
    if( (wordP = wordAt(tP, address)) )
    {
        // The program can change a list while it runs.
        word = (__atomic_load_n(wordP, __ATOMIC_ACQUIRE) & WORD_MASK);
        tP->escaped = false;
    }
    else
    {
        word = outsideWord(tP, address);
    }

    tP->lastWord = word;
    requestP->fromBufferP[0] = (uint32_t)word;
    return(1);
}

// Moves a word the 340 has deposited from the core to the program's list.
// The last word read gives the only address at which there can be one.
// A word that was not a deposit gives an address too, but its core is 0, and a jump never is.
static void
moveDeposit(Type340 *tP)
{
int address;
int word;
int *wordP;

    address = (tP->lastWord & JUMP_MASK);
    if( !(word = (int)tP->pdp.core[address]) )
    {
        return;
    }

    tP->pdp.core[address] = 0;
    if( (wordP = wordAt(tP, address)) )
    {
        // T340_JUMP sets every bit above the 17th, and a program can compare the two.
        __atomic_store_n(wordP, (word | T340_JUMP), __ATOMIC_RELEASE);
    }
}

// Returns the word the 340 reads at an address where there is no list.
// Notes:
// - A halt is one only in parameter mode, so the mode the 340 is in is ended first.
// - Without the two words the 340 would run through the empty addresses forever.
static int
outsideWord(Type340 *tP, int address)
{
    if( !tP->reported )
    {
        tP->reported = true;
        fprintf(stderr, "pdp1 display: the 340 was sent to address %o, where there is no list, and was stopped\n",
            (unsigned int)address);
    }

    tP->escaped = !tP->escaped;
    return( (tP->escaped)?ESCAPE_WORD:T340_HALT );
}

// Returns the one channel, which needs no allocation.
HSCChannelP
HSCallocateChannel(int chanNo)
{
    (void)chanNo;
    return( &(type340.channel) );
}

// Returns 1 at once.
// The 340 counts the 5 microseconds of each word in the time it waits out after the word.
int
HSCwait(HSCChannelP channelP)
{
    (void)channelP;
    return(1);
}

// Does nothing, since a host program has no sequence breaks and looks at the flags instead.
void
initiateBreak(int channel)
{
    (void)channel;
}
