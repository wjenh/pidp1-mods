// malloc.c - c1's heap, malloc, calloc, realloc and free, and
// <pdp1/heap.h>'s heap_free, over the runs of words c1 sets aside and
// lists in __c1_hruns, which the compiler's banks.c writes.
// It is linked only when the program reaches one of them, and only then
// is a heap set aside.
//
// 06-Dec-2026 claude - comments cleaned for the release.
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <stdlib.h>
#include <errno.h>
#include <limits.h>
#include <pdp1/heap.h>

// The heap's runs, written by c1 in bank 0, each run's first word and the
// word after its last, in address order, then 0.
// The banks' addresses are consecutive in extend mode, so a run may cross
// a bank's end.
// Unsigned, so a run viewed as Blocks is no signed word viewed otherwise,
// which would make every signed word read through a pointer a possible -0.
extern unsigned *__c1_hruns[];

// A block is a header word, its size in words with the header, then its
// words.
// The pointer returned is the byte address of the first.
// A run is below 0200000 words, so the sign bit is free to mark a free
// block, whose first word then links the next free block.
// A free block needs both, so no block is smaller than MIN_WORDS, and a
// piece that would be is given away with the block it was cut from.
#define FREE 0400000u
#define MIN_WORDS 2u

// Under -heapcheck c1 compiles the library with __C1_HEAPCHECK.
// The header's next bit, free too since a run's size fits in 16 bits,
// then marks a block handed out and not yet freed, and free and realloc
// check the pointer they are given.
// One that is not a live block stops the program in the run-time's fault
// 7 at the program's call, whose address is the caller's return word,
// which c1's built-in __c1_caller() reads.
#ifdef __C1_HEAPCHECK
#define LIVE 0200000u
#define SIZE_BITS 0177777u
unsigned __c1_caller(void);
void __c1_heapfault(unsigned at);
#else
#define LIVE 0u
#define SIZE_BITS 0377777u
#endif

typedef struct Block
{
    unsigned size;              // words, the header's included, and FREE
    struct Block *nextP;        // a free block's next, in address order
} Block;

// The free list is circular and in address order, but for the one place
// where it wraps from its highest block to its lowest, as in K&R's malloc.
// gBase is its sentinel, of size 0, so no request takes it, and it is never
// joined.
// A search starts at the block after gRoveP, where the last one ended, so
// the small pieces at the front are not searched every time.
static Block gBase;
static Block *gRoveP;
// The start-up code zeroes this on every start, so the list is built from
// the runs at the first call, and a restarted program's heap is empty.
static int gReady;

// Built with __C1_HEAP_NOJOIN, the library never joins free blocks, which
// shows the join is what lets a large request fit after a pattern of
// frees.
#ifdef __C1_HEAP_NOJOIN
#define JOIN 0
#else
#define JOIN 1
#endif

// Returns the block n words past bP.
static Block *
wordsPast(Block *bP, unsigned n)
{
    return (Block *)((unsigned *)bP + n);
}

// Returns the words a request of n chars takes, its header's included, two
// chars a word, rounded up, and never fewer than MIN_WORDS.
// It is written so that n at UINT_MAX does not carry out of the word.
static unsigned
wordsFor(size_t n)
{
unsigned words;

    words = ((n >> 1) + (n & 1u) + 1u);
    if( words < MIN_WORDS )
    {
        return MIN_WORDS;
    }
    return words;
}

// Returns the free block after which b belongs in address order.
// It is the one below b with the next above it, or the list's highest
// block when b is above them all or below them all.
static Block *
freeBefore(Block *bP)
{
Block *pP;

    pP = gRoveP;
    while( !((bP > pP) && (bP < pP->nextP)) )
    {
        if( (pP >= pP->nextP) && ((bP > pP) || (bP < pP->nextP)) )
        {
            break;
        }
        pP = pP->nextP;
    }
    return pP;
}

// Puts block b, its size in its header, on the free list, joined with a
// free block that ends where it starts or starts where it ends.
static void
release(Block *bP)
{
Block *pP;
Block *nP;
unsigned words;

    words = (bP->size & SIZE_BITS);
#ifdef __C1_HEAPCHECK
    // Not live from here on, even when joined into the block below, so a
    // second free of it is caught.
    bP->size = (FREE | words);
#endif
    pP = freeBefore(bP);
    nP = pP->nextP;
    if( JOIN && (nP != &gBase) && (wordsPast(bP, words) == nP) )
    {
        words = (words + (nP->size & SIZE_BITS));
        nP = nP->nextP;
    }
    if( JOIN && (pP != &gBase) && (wordsPast(pP, (pP->size & SIZE_BITS)) == bP) )
    {
        pP->size = (FREE | ((pP->size & SIZE_BITS) + words));
        pP->nextP = nP;
    }
    else
    {
        bP->size = (FREE | words);
        bP->nextP = nP;
        pP->nextP = bP;
    }
    gRoveP = pP;
}

// Makes the free list from the runs, each run of MIN_WORDS or more one free
// block, put on the list as free puts a block back.
static void
heapStart(void)
{
Block *bP;
int k;
int words;

    gBase.size = FREE;
    gBase.nextP = &gBase;
    gRoveP = &gBase;
    for( k = 0; __c1_hruns[k]; k += 2 )
    {
        words = (__c1_hruns[k + 1] - __c1_hruns[k]);
        if( words >= (int)MIN_WORDS )
        {
            bP = (Block *)__c1_hruns[k];
            bP->size = (unsigned)words;
            release(bP);
        }
    }
    // release leaves the search's start before the last run put back, so
    // the first request would not search from the lowest block.
    gRoveP = &gBase;
    gReady = 1;
}

// Allocates a block of at least n chars, first fit from the roving start.
// Returns its first char, or NULL with errno ENOMEM when no free block is
// large enough.
void *
malloc(size_t n)
{
Block *prevP;
Block *pP;
Block *restP;
unsigned need;
unsigned words;

    if( !gReady )
    {
        heapStart();
    }
    need = wordsFor(n);
    prevP = gRoveP;
    pP = prevP->nextP;
    for( ;; )
    {
        words = (pP->size & SIZE_BITS);
        if( words >= need )
        {
            if( (words - need) < MIN_WORDS )
            {
                prevP->nextP = pP->nextP;
                need = words;
            }
            else
            {
                // The block is taken from the head of the free block, so
                // that realloc can grow the last block taken into what
                // follows it.
                restP = wordsPast(pP, need);
                restP->size = (FREE | (words - need));
                restP->nextP = pP->nextP;
                prevP->nextP = restP;
            }
            pP->size = (LIVE | need);
            gRoveP = prevP;
            return (void *)((unsigned *)pP + 1);
        }
        if( pP == gRoveP )
        {
            errno = ENOMEM;
            return NULL;
        }
        prevP = pP;
        pP = pP->nextP;
    }
}

#ifdef __C1_HEAPCHECK
// Checks a pointer, not NULL, given to free or realloc under -heapcheck.
// A pointer that is not a live block's stops the program in fault 7 at the
// call at, the return word of free's or realloc's caller.
// Notes:
// - A live block's pointer is an even byte address whose header word is in
//   one of the heap's runs, live and not free, of MIN_WORDS or more, the
//   block ending inside that run.
static void
heapCheck(void *ptrP, unsigned at)
{
Block *bP;
unsigned *endP;
unsigned size;
int k;

    bP = (Block *)((unsigned *)ptrP - 1);
    if( !((unsigned)ptrP & 1u) && ((bP->size & (FREE | LIVE)) == LIVE) )
    {
        size = (bP->size & SIZE_BITS);
        for( k = 0; __c1_hruns[k]; k += 2 )
        {
            endP = (unsigned *)__c1_hruns[k + 1];
            if( ((unsigned *)bP >= (unsigned *)__c1_hruns[k]) && ((unsigned *)bP < endP) )
            {
                if( (size >= MIN_WORDS) && (size <= (unsigned)(endP - (unsigned *)bP)) )
                {
                    return;
                }
                break;
            }
        }
    }
    __c1_heapfault(at);
}
#endif

// Gives back the block at ptr, from malloc, calloc or realloc.
// A NULL ptr is ignored.
void
free(void *ptrP)
{
#ifdef __C1_HEAPCHECK
unsigned at;

    at = __c1_caller();
#endif
    if( !ptrP )
    {
        return;
    }
#ifdef __C1_HEAPCHECK
    heapCheck(ptrP, at);
#endif
    release((Block *)((unsigned *)ptrP - 1));
}

// Allocates a block of count objects of size chars, every word zeroed.
// Returns its first char, or NULL with errno ENOMEM when the product
// passes size_t or no free block is large enough.
void *
calloc(size_t count, size_t size)
{
unsigned *wP;
unsigned *endP;
void *ptrP;
size_t n;

    if( (size != 0) && (count > (UINT_MAX / size)) )
    {
        errno = ENOMEM;
        return NULL;
    }
    n = (count * size);
    ptrP = malloc(n);
    if( ptrP )
    {
        wP = ptrP;
        // wP steps a word to endP exactly, and != is a word shorter than <
        endP = (wP + ((n >> 1) + (n & 1u)));
        while( wP != endP )
        {
            *wP = 0;
            wP++;
        }
    }
    return ptrP;
}

// Resizes the block at ptr to n chars, its contents kept up to the smaller
// size, as malloc(n) for a NULL ptr and as free for n 0.
// Returns the block's first char, or NULL for n 0 or with errno ENOMEM.
// Notes:
// - ENOMEM means the block could not grow and is unchanged.
void *
realloc(void *ptrP, size_t n)
{
Block *bP;
Block *pP;
Block *nP;
Block *afterP;
Block *restP;
unsigned *fromP;
unsigned *toP;
unsigned *endP;
void *newP;
unsigned need;
unsigned words;
unsigned total;
#ifdef __C1_HEAPCHECK
unsigned at;

    at = __c1_caller();
#endif
    if( !ptrP )
    {
        return malloc(n);
    }
#ifdef __C1_HEAPCHECK
    heapCheck(ptrP, at);
#endif
    // The block is shrunk in place, the words left over freed, grown in
    // place when the block after it is free and large enough, or else
    // moved to a new block and the old one freed.
    // Its frees go to release, not free, so that under -heapcheck only the
    // program's call is checked and named.
    bP = (Block *)((unsigned *)ptrP - 1);
    if( n == 0 )
    {
        release(bP);
        return NULL;
    }
    words = (bP->size & SIZE_BITS);
    need = wordsFor(n);
    if( need <= words )
    {
        if( (words - need) >= MIN_WORDS )
        {
            restP = wordsPast(bP, need);
            restP->size = (words - need);
            bP->size = (LIVE | need);
            release(restP);
        }
        return ptrP;
    }
    pP = freeBefore(bP);
    nP = pP->nextP;
    if( (nP != &gBase) && (wordsPast(bP, words) == nP) )
    {
        total = (words + (nP->size & SIZE_BITS));
        if( total >= need )
        {
            // The rest's header may fall on nP's link, so read it first.
            afterP = nP->nextP;
            if( (total - need) < MIN_WORDS )
            {
                pP->nextP = afterP;
                need = total;
            }
            else
            {
                restP = wordsPast(bP, need);
                restP->size = (FREE | (total - need));
                restP->nextP = afterP;
                pP->nextP = restP;
            }
            bP->size = (LIVE | need);
            gRoveP = pP;
            return ptrP;
        }
    }
    newP = malloc(n);
    if( !newP )
    {
        return NULL;
    }
    fromP = ptrP;
    toP = newP;
    endP = (fromP + (words - 1u));
    while( fromP != endP )
    {
        *toP = *fromP;
        fromP++;
        toP++;
    }
    release(bP);
    return newP;
}

// Returns the words of the free blocks, their headers' included.
unsigned
heap_free(void)
{
Block *pP;
unsigned total;

    if( !gReady )
    {
        heapStart();
    }
    total = 0;
    for( pP = gBase.nextP; pP != &gBase; pP = pP->nextP )
    {
        total = (total + (pP->size & SIZE_BITS));
    }
    return total;
}
