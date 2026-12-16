// string.c - c1's string and memory functions, in C over byte addresses,
// two chars a word.
// The mem functions count chars, not words, as C requires.
// A void pointer is a byte address, so each is walked as a char pointer,
// and by words where both ends allow.
// A byte address is twice its word's address, plus 1 for the low half, so
// a char pointer made an unsigned pointer names its word.
// Comparisons are of unsigned chars, which plain char is.
//
// The loops walk pointers, never a size_t count.
// A size_t has 18 bits, and a count with no known bound takes the long
// sequences for its ++ and --, while a byte address steps by idx.
// A count given is made an end pointer once.
// A count of 2^17 chars or more, past any object, wraps the end pointer.
//
// The locale is always "C", so strcoll is strcmp and strxfrm a copy.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <errno.h>
#include <string.h>

// Where strtok's next search starts.
// It is NULL once a string is used up, or before the first call.
// The start-up code zeroes it on every start.
static char *gTokNextP;

#ifndef __C1_OPT_SPEED
static void copyUp(char *dP, const char *sP, char *endP);
#endif

// Returns the length of s, its terminator not counted.
// It is found a word at a time, the high half tested before the low, since
// a byte load is a call and a word load one instruction.
// Notes:
// - An odd start's low half is tested alone first.
size_t
strlen(const char *sP)
{
const char *pP;
const unsigned *wP;
unsigned w;

    pP = sP;
    if( ((unsigned)pP & 1u) != 0 )
    {
        if( *pP == '\0' )
        {
            return 0;
        }
        pP++;
    }
    wP = (const unsigned *)pP;
    for( ;; )
    {
        w = *wP;
        if( (w & 0777000u) == 0 )
        {
            pP = (const char *)wP;
            break;
        }
        if( (w & 0777u) == 0 )
        {
            pP = ((const char *)wP + 1);
            break;
        }
        wP++;
    }
    // A count is below 0400000.
    // The mask lets c1 see the result is never all ones, so a caller's int
    // or short of it is never -0 and its tests need no add [0].
    return ((pP - sP) & 0377777);
}

#ifdef __C1_OPT_SPEED
// Copies src, its terminator included, to dst, a word at a time, at -O.
// Returns dst.
// Notes:
// - Each word's high half is tested for the terminator before its low, as
//   strlen tests them.
//   A terminator in the high half is stored alone, so nothing past it is
//   stored.
// - An odd dst's char is copied alone first.
//   When src and dst start in different halves, each word is made of two
//   src words' halves.
char *
strcpy(char *dstP, const char *srcP)
{
char *dP;
unsigned *wP;
const unsigned *vP;
unsigned w;
unsigned n;

    // An odd dst's char goes alone first, so dst is then on a word.
    dP = dstP;
    if( ((unsigned)dP & 1u) != 0 )
    {
        if( (*dP = *srcP) == '\0' )
        {
            return dstP;
        }
        dP++;
        srcP++;
    }
    wP = (unsigned *)dP;
    vP = (const unsigned *)srcP;
    if( ((unsigned)srcP & 1u) == 0 )
    {
        for( ;; )
        {
            w = *vP;
            if( (w & 0777000u) == 0 )
            {
                *(char *)wP = '\0';
                return dstP;
            }
            *wP = w;
            if( (w & 0777u) == 0 )
            {
                return dstP;
            }
            wP++;
            vP++;
        }
    }
    // In different halves each dst word is one src word's low half and the
    // next one's high half.
    // The next word is read only when the low half before it was not the
    // terminator, so no word past the string is read.
    // An unsigned's << clears the high half, so no and is needed before it.
    w = *vP;
    for( ;; )
    {
        if( (w & 0777u) == 0 )
        {
            *(char *)wP = '\0';
            return dstP;
        }
        vP++;
        n = *vP;
        *wP = ((w << 9) | (n >> 9));
        if( (n & 0777000u) == 0 )
        {
            return dstP;
        }
        w = n;
        wP++;
    }
}
#else
// Copies src, its terminator included, to dst, at the default and -Os.
// Returns dst.
// strlen's word loop finds the length, and copyUp copies a word at a time
// when the two start in the same half of a word.
char *
strcpy(char *dstP, const char *srcP)
{
    copyUp(dstP, srcP, (dstP + strlen(srcP) + 1));
    return dstP;
}
#endif

// Copies at most n chars of src to dst, padding with zeros to n.
// Returns dst, which is not terminated when src is n chars or longer.
// At -O the padding goes by memset's word loop, at the default and -Os a
// char at a time, since memset would be linked for it.
char *
strncpy(char *dstP, const char *srcP, size_t n)
{
char *dP;
char *endP;

    dP = dstP;
    endP = dP + n;
    while( (dP != endP) && *srcP )
    {
        *dP = *srcP;
        dP++;
        srcP++;
    }
#ifdef __C1_OPT_SPEED
    memset(dP, 0, (size_t)(endP - dP));
#else
    while( dP != endP )
    {
        *dP = '\0';
        dP++;
    }
#endif
    return dstP;
}

// Appends src, its terminator included, to the string in dst, by strcpy
// at dst's end, which strlen's word loop finds.
// Returns dst.
char *
strcat(char *dstP, const char *srcP)
{
    strcpy((dstP + strlen(dstP)), srcP);
    return dstP;
}

#ifdef __C1_OPT_SPEED
// Compares two strings, by words where it can, at -O.
// Returns less than, equal to or greater than 0 as a is below, equal to
// or above b.
// Notes:
// - When the two start in the same half of a word, the equal words with no
//   terminator, after an odd first char, are passed over whole.
//   They are compared as bit patterns, as memcmp compares them.
// - The char loop then finds the difference or the terminator within the
//   next two chars.
int
strcmp(const char *aP, const char *bP)
{
const unsigned *wP;
const unsigned *vP;
unsigned w;
int a;
int b;

    if( (((unsigned)aP ^ (unsigned)bP) & 1u) == 0 )
    {
        if( ((unsigned)aP & 1u) != 0 )
        {
            a = *aP;
            b = *bP;
            if( (a != b) || (a == 0) )
            {
                return (a - b);
            }
            aP++;
            bP++;
        }
        wP = (const unsigned *)aP;
        vP = (const unsigned *)bP;
        for( ;; )
        {
            w = *wP;
            if( (w != *vP) || ((w & 0777000u) == 0) || ((w & 0777u) == 0) )
            {
                break;
            }
            wP++;
            vP++;
        }
        aP = (const char *)wP;
        bP = (const char *)vP;
    }
    // Each char is loaded once, since a byte load is a call.
    for( ;; )
    {
        a = *aP;
        b = *bP;
        if( (a != b) || (a == 0) )
        {
            return (a - b);
        }
        aP++;
        bP++;
    }
}

// Compares at most n chars of two strings, at -O.
// Returns as strcmp does.
// It goes by words as strcmp does, over the words whose two chars are both
// within the n.
int
strncmp(const char *aP, const char *bP, size_t n)
{
const char *lastP;
const unsigned *wP;
const unsigned *wEndP;
const unsigned *vP;
unsigned w;
int a;
int b;

    if( n == 0 )
    {
        return 0;
    }
    // lastP is the last char of a to compare.
    // n is not 0, so n-- needs no wrap.
    n--;
    lastP = aP + n;
    if( (((unsigned)aP ^ (unsigned)bP) & 1u) == 0 )
    {
        if( ((unsigned)aP & 1u) != 0 )
        {
            a = *aP;
            b = *bP;
            if( (a != b) || (a == 0) || (aP == lastP) )
            {
                return (a - b);
            }
            aP++;
            bP++;
        }
        // The words before lastP's word are whole within the n.
        // lastP's word, in either half, is left to the char loop, which
        // stops at lastP.
        wP = (const unsigned *)aP;
        wEndP = (const unsigned *)lastP;
        vP = (const unsigned *)bP;
        while( wP != wEndP )
        {
            w = *wP;
            if( (w != *vP) || ((w & 0777000u) == 0) || ((w & 0777u) == 0) )
            {
                break;
            }
            wP++;
            vP++;
        }
        aP = (const char *)wP;
        bP = (const char *)vP;
    }
    // Each char is loaded once, as in strcmp.
    for( ;; )
    {
        a = *aP;
        b = *bP;
        if( (a != b) || (a == 0) || (aP == lastP) )
        {
            return (a - b);
        }
        aP++;
        bP++;
    }
}
#else
// Compares two strings a char at a time, at the default and -Os.
// Returns less than, equal to or greater than 0 as a is below, equal to
// or above b.
int
strcmp(const char *aP, const char *bP)
{
int a;
int b;

    // Each char is loaded once, since a byte load is a call.
    for( ;; )
    {
        a = *aP;
        b = *bP;
        if( (a != b) || (a == 0) )
        {
            return (a - b);
        }
        aP++;
        bP++;
    }
}

// Compares at most n chars of two strings a char at a time, at the default
// and -Os.
// Returns as strcmp does.
int
strncmp(const char *aP, const char *bP, size_t n)
{
const char *lastP;
int a;
int b;

    if( n == 0 )
    {
        return 0;
    }
    // lastP is the last char of a to compare.
    // n is not 0, so n-- needs no wrap.
    n--;
    lastP = aP + n;
    // Each char is loaded once, as in strcmp.
    for( ;; )
    {
        a = *aP;
        b = *bP;
        if( (a != b) || (a == 0) || (aP == lastP) )
        {
            return (a - b);
        }
        aP++;
        bP++;
    }
}
#endif

#ifdef __C1_OPT_SPEED
// Finds the first c in s, its terminator included, so c of 0 finds the end.
// Returns a pointer to it, or NULL when there is none.
// At -O it goes a word at a time after an odd first char, testing each
// half for c before testing it for the terminator.
char *
strchr(const char *sP, int c)
{
const unsigned *wP;
unsigned ch;
unsigned hi;
unsigned w;

    ch = (unsigned char)c;
    if( ((unsigned)sP & 1u) != 0 )
    {
        w = (unsigned char)*sP;
        if( w == ch )
        {
            return (char *)sP;
        }
        if( w == 0 )
        {
            return NULL;
        }
        sP++;
    }
    hi = (ch << 9);
    wP = (const unsigned *)sP;
    for( ;; )
    {
        w = *wP;
        if( (w & 0777000u) == hi )
        {
            return (char *)wP;
        }
        if( (w & 0777000u) == 0 )
        {
            return NULL;
        }
        if( (w & 0777u) == ch )
        {
            return ((char *)wP + 1);
        }
        if( (w & 0777u) == 0 )
        {
            return NULL;
        }
        wP++;
    }
}
#else
// Finds the first c in s, its terminator included, so c of 0 finds the end.
// Returns a pointer to it, or NULL when there is none.
// At the default and -Os it goes a char at a time.
char *
strchr(const char *sP, int c)
{
char ch;

    ch = c;
    while( *sP != ch )
    {
        if( *sP == '\0' )
        {
            return NULL;
        }
        sP++;
    }
    return (char *)sP;
}
#endif

#ifdef __C1_OPT_SPEED
// Copies the chars from src up to dst's end, the first char first, for
// memcpy and memmove.
// At -O it goes a word at a time in either pairing of halves.
static void
copyUp(char *dP, const char *sP, char *endP)
{
unsigned *wP;
unsigned *wEndP;
const unsigned *vP;
unsigned w;
unsigned n;
int k;

    // An odd dst's char goes alone first, so dst is on a word.
    // In the same half, the words up to an odd last char are then copied
    // whole, a word load and store where a char is two calls.
    // In different halves each dst word is one src word's low half and the
    // next one's high half.
    // The char loop takes the odd last char.
    // The word paths need a char to copy, since from an odd start with none
    // they would copy the char before it.
    if( dP != endP )
    {
        if( ((unsigned)dP & 1u) != 0 )
        {
            *dP = *sP;
            dP++;
            sP++;
        }
        wP = (unsigned *)dP;
        wEndP = (unsigned *)endP;
        vP = (const unsigned *)sP;
        if( ((unsigned)sP & 1u) == 0 )
        {
            // Four words go per pass, so the end test, a third of a word's
            // time, is paid once for four.
            // The words short of a multiple of four go first, one per pass.
            for( k = ((int)(wEndP - wP) & 3); k != 0; k-- )
            {
                *wP = *vP;
                wP++;
                vP++;
            }
            while( wP != wEndP )
            {
                *wP = *vP;
                wP++;
                vP++;
                *wP = *vP;
                wP++;
                vP++;
                *wP = *vP;
                wP++;
                vP++;
                *wP = *vP;
                wP++;
                vP++;
            }
            sP = (const char *)vP;
        }
        else
        {
            // The first word read holds a char copied or to copy, never
            // one past the end.
            w = *vP;
            while( wP != wEndP )
            {
                vP++;
                n = *vP;
                *wP = ((w << 9) | (n >> 9));
                w = n;
                wP++;
            }
            sP = ((const char *)vP + 1);
        }
        dP = (char *)wP;
    }
    while( dP != endP )
    {
        *dP = *sP;
        dP++;
        sP++;
    }
}
#else
// Copies the chars from src up to dst's end, the first char first, for
// memcpy and memmove.
// At the default and -Os it goes a char at a time in different halves.
static void
copyUp(char *dP, const char *sP, char *endP)
{
unsigned *wP;
unsigned *wEndP;
const unsigned *vP;

    // When the two start in the same half of a word, the words between an
    // odd first char and an odd last one are copied whole, a word load and
    // store where a char is two calls.
    // The char loop takes the odd last char.
    // Otherwise the char loop takes them all.
    // The word path needs a char to copy, since from an odd start with
    // none it would copy the char before it.
    if( (dP != endP) && ((((unsigned)dP ^ (unsigned)sP) & 1u) == 0) )
    {
        if( ((unsigned)dP & 1u) != 0 )
        {
            *dP = *sP;
            dP++;
            sP++;
        }
        wP = (unsigned *)dP;
        wEndP = (unsigned *)endP;
        vP = (const unsigned *)sP;
        while( wP != wEndP )
        {
            *wP = *vP;
            wP++;
            vP++;
        }
        dP = (char *)wP;
        sP = (const char *)vP;
    }
    while( dP != endP )
    {
        *dP = *sP;
        dP++;
        sP++;
    }
}
#endif

// Copies n chars from src to dst, which must not overlap.
// Returns dst.
void *
memcpy(void *dstP, const void *srcP, size_t n)
{
    copyUp(dstP, srcP, ((char *)dstP + n));
    return dstP;
}

// Sets n chars of dst to c, made a char.
// Returns dst.
// The words between an odd first char and an odd last one are stored whole,
// with the char in both halves.
void *
memset(void *dstP, int c, size_t n)
{
char *dP;
char *endP;
unsigned *wP;
unsigned *wEndP;
unsigned ch;
unsigned w;

    dP = dstP;
    endP = dP + n;
    // With no char to set, the odd start's store below would be one too
    // many.
    if( n == 0 )
    {
        return dstP;
    }
    ch = (unsigned char)c;
    if( ((unsigned)dP & 1u) != 0 )
    {
        *dP = ch;
        dP++;
    }
    wP = (unsigned *)dP;
    wEndP = (unsigned *)endP;
    w = ((ch << 9) | ch);
    while( wP != wEndP )
    {
        *wP = w;
        wP++;
    }
    if( ((unsigned)endP & 1u) != 0 )
    {
        *(char *)wP = ch;
    }
    return dstP;
}

// Compares n chars of a and b.
// Returns as strcmp does, or 0 when n is 0.
int
memcmp(const void *aP, const void *bP, size_t n)
{
const char *pP;
const char *endP;
const char *qP;
const unsigned *wP;
const unsigned *wEndP;
const unsigned *vP;
unsigned a;
unsigned b;

    pP = aP;
    endP = pP + n;
    qP = bP;
    // When the two start in the same half of a word, the equal words
    // between an odd first char and the end are passed over whole.
    // The char loop then finds the difference within the next two chars,
    // or takes the odd last char.
    // Otherwise the char loop takes them all.
    // Words are compared as unsigned bit patterns, since to a signed
    // compare 0777777 is minus zero and equal to 0.
    // The word path needs a char, as copyUp's does.
    if( (pP != endP) && ((((unsigned)pP ^ (unsigned)qP) & 1u) == 0) )
    {
        if( ((unsigned)pP & 1u) != 0 )
        {
            a = *pP;
            b = *qP;
            if( a != b )
            {
                return ((int)a - (int)b);
            }
            pP++;
            qP++;
        }
        wP = (const unsigned *)pP;
        wEndP = (const unsigned *)endP;
        vP = (const unsigned *)qP;
        while( (wP != wEndP) && (*wP == *vP) )
        {
            wP++;
            vP++;
        }
        pP = (const char *)wP;
        qP = (const char *)vP;
    }
    // Each char is loaded once, as unsigned, as a char is, so there is no
    // minus zero.
    while( pP != endP )
    {
        a = *pP;
        b = *qP;
        if( a != b )
        {
            return ((int)a - (int)b);
        }
        pP++;
        qP++;
    }
    return 0;
}

#ifdef __C1_OPT_SPEED
// Copies n chars from src to dst, which can overlap.
// Returns dst.
// At -O the backward copy goes a word at a time in either pairing of halves.
void *
memmove(void *dstP, const void *srcP, size_t n)
{
char *dP;
char *startP;
const char *sP;
unsigned *wP;
unsigned *wEndP;
const unsigned *vP;
unsigned w;
unsigned m;

    // The copy goes forward when dst is below src, else from the end back,
    // so no char is overwritten before it is read.
    dP = dstP;
    sP = srcP;
    if( dP < sP )
    {
        copyUp(dP, sP, (dP + n));
        return dstP;
    }
    // The copy goes back as copyUp goes forward.
    // An odd last char goes alone first, so dst ends on a word.
    // In the same half, the words down to the first whole one are then
    // copied whole.
    // In different halves each dst word is one src word's low half and the
    // next one's high half, with the src words read from the end back.
    // The char loop takes an odd first char last.
    // The word paths need a char to copy, since with none an odd end's
    // char would be one before dst.
    startP = dP;
    dP = dP + n;
    sP = sP + n;
    if( n != 0 )
    {
        if( ((unsigned)dP & 1u) != 0 )
        {
            dP--;
            sP--;
            *dP = *sP;
        }
        wP = (unsigned *)dP;
        vP = (const unsigned *)sP;
        // wEndP is the first whole word, the one after an odd start's.
        wEndP = (unsigned *)(startP + 1);
        if( ((unsigned)sP & 1u) == 0 )
        {
            while( wP != wEndP )
            {
                wP--;
                vP--;
                *wP = *vP;
            }
            sP = (const char *)vP;
        }
        else
        {
            // The first word read holds the last char to copy in its high
            // half, never a word past the end.
            m = *vP;
            while( wP != wEndP )
            {
                vP--;
                w = *vP;
                wP--;
                *wP = ((w << 9) | (m >> 9));
                m = w;
            }
            sP = ((const char *)vP + 1);
        }
        dP = (char *)wP;
    }
    while( dP != startP )
    {
        dP--;
        sP--;
        *dP = *sP;
    }
    return dstP;
}
#else
// Copies n chars from src to dst, which can overlap.
// Returns dst.
void *
memmove(void *dstP, const void *srcP, size_t n)
{
char *dP;
char *startP;
const char *sP;
unsigned *wP;
unsigned *wEndP;
const unsigned *vP;

    // The copy goes forward when dst is below src, else from the end back,
    // so no char is overwritten before it is read.
    dP = dstP;
    sP = srcP;
    if( dP < sP )
    {
        copyUp(dP, sP, (dP + n));
        return dstP;
    }
    // The copy goes back as copyUp goes forward, by words when the two
    // start in the same half of a word, the odd last char first.
    // The char loop takes the odd first char last.
    startP = dP;
    dP = dP + n;
    sP = sP + n;
    if( (n != 0) && ((((unsigned)dP ^ (unsigned)sP) & 1u) == 0) )
    {
        if( ((unsigned)dP & 1u) != 0 )
        {
            dP--;
            sP--;
            *dP = *sP;
        }
        wP = (unsigned *)dP;
        vP = (const unsigned *)sP;
        // wEndP is the first whole word, the one after an odd start's.
        wEndP = (unsigned *)(startP + 1);
        while( wP != wEndP )
        {
            wP--;
            vP--;
            *wP = *vP;
        }
        dP = (char *)wP;
        sP = (const char *)vP;
    }
    while( dP != startP )
    {
        dP--;
        sP--;
        *dP = *sP;
    }
    return dstP;
}
#endif

#ifdef __C1_OPT_SPEED
// Finds the first c, made a char, in the n chars at s.
// Returns a pointer to it, or NULL when there is none.
// At -O it goes a word at a time after an odd first char, over the words
// whose two chars are both within the n, then takes an odd last char alone,
// so nothing past the n is read.
void *
memchr(const void *sP, int c, size_t n)
{
const char *pP;
const char *endP;
const unsigned *wP;
const unsigned *wEndP;
unsigned ch;
unsigned hi;
unsigned w;

    ch = (unsigned char)c;
    pP = sP;
    endP = pP + n;
    if( pP == endP )
    {
        return NULL;
    }
    if( ((unsigned)pP & 1u) != 0 )
    {
        if( (unsigned char)*pP == ch )
        {
            return (void *)pP;
        }
        pP++;
    }
    hi = (ch << 9);
    wP = (const unsigned *)pP;
    wEndP = (const unsigned *)endP;
    while( wP != wEndP )
    {
        w = *wP;
        if( (w & 0777000u) == hi )
        {
            return (char *)wP;
        }
        if( (w & 0777u) == ch )
        {
            return ((char *)wP + 1);
        }
        wP++;
    }
    pP = (const char *)wP;
    if( (pP != endP) && ((unsigned char)*pP == ch) )
    {
        return (void *)pP;
    }
    return NULL;
}
#else
// Finds the first c, made a char, in the n chars at s.
// Returns a pointer to it, or NULL when there is none.
// At the default and -Os it goes a char at a time.
void *
memchr(const void *sP, int c, size_t n)
{
const char *pP;
const char *endP;
char ch;

    ch = c;
    pP = sP;
    endP = pP + n;
    while( pP != endP )
    {
        if( *pP == ch )
        {
            return (void *)pP;
        }
        pP++;
    }
    return NULL;
}
#endif

// Appends at most n chars of src to the string in dst, then a terminator,
// which strncat always writes.
// Returns dst.
char *
strncat(char *dstP, const char *srcP, size_t n)
{
char *dP;
const char *endP;

    dP = dstP;
    while( *dP )
    {
        dP++;
    }
    endP = srcP + n;
    while( (srcP != endP) && *srcP )
    {
        *dP = *srcP;
        dP++;
        srcP++;
    }
    *dP = '\0';
    return dstP;
}

#ifdef __C1_OPT_SPEED
// Finds the last c in s, its terminator included, so c of 0 finds the end.
// Returns a pointer to it, or NULL when there is none.
// At -O it goes a word at a time after an odd first char, as strchr goes.
char *
strrchr(const char *sP, int c)
{
const char *lastP;
const unsigned *wP;
unsigned ch;
unsigned hi;
unsigned w;

    ch = (unsigned char)c;
    lastP = NULL;
    if( ((unsigned)sP & 1u) != 0 )
    {
        w = (unsigned char)*sP;
        if( w == ch )
        {
            lastP = sP;
        }
        if( w == 0 )
        {
            return (char *)lastP;
        }
        sP++;
    }
    hi = (ch << 9);
    wP = (const unsigned *)sP;
    for( ;; )
    {
        w = *wP;
        if( (w & 0777000u) == hi )
        {
            lastP = (const char *)wP;
        }
        if( (w & 0777000u) == 0 )
        {
            return (char *)lastP;
        }
        if( (w & 0777u) == ch )
        {
            lastP = ((const char *)wP + 1);
        }
        if( (w & 0777u) == 0 )
        {
            return (char *)lastP;
        }
        wP++;
    }
}

// Finds the first place in s where sub's chars appear in order.
// Returns a pointer to it, s itself when sub is empty, or NULL when there
// is none.
// Notes:
// - At -O strchr's word loop finds each place sub's first char can start.
//   The rest of sub is compared there a char at a time.
char *
strstr(const char *sP, const char *subP)
{
const char *pP;
const char *qP;
int first;
int q;

    // sub's first char is loaded once for the whole search, since a byte
    // load is a call.
    first = *subP;
    if( first == '\0' )
    {
        return (char *)sP;
    }
    for( ;; )
    {
        sP = strchr(sP, first);
        if( sP == NULL )
        {
            return NULL;
        }
        pP = (sP + 1);
        qP = (subP + 1);
        for( ;; )
        {
            q = *qP;
            if( q == '\0' )
            {
                return (char *)sP;
            }
            if( *pP != q )
            {
                break;
            }
            pP++;
            qP++;
        }
        sP++;
    }
}
#else
// Finds the last c in s, its terminator included, so c of 0 finds the end.
// Returns a pointer to it, or NULL when there is none.
// At the default and -Os it goes a char at a time.
char *
strrchr(const char *sP, int c)
{
const char *lastP;
char ch;

    ch = c;
    lastP = NULL;
    for( ;; )
    {
        if( *sP == ch )
        {
            lastP = sP;
        }
        if( *sP == '\0' )
        {
            break;
        }
        sP++;
    }
    return (char *)lastP;
}

// Finds the first place in s where sub's chars appear in order, a char at a
// time, at the default and -Os.
// Returns a pointer to it, s itself when sub is empty, or NULL when there
// is none.
char *
strstr(const char *sP, const char *subP)
{
const char *pP;
const char *qP;
int first;
int c;
int q;

    // Each char is loaded once, and sub's first char once for the whole
    // search, since a byte load is a call.
    first = *subP;
    if( first == '\0' )
    {
        return (char *)sP;
    }
    for( ;; )
    {
        c = *sP;
        if( c == '\0' )
        {
            return NULL;
        }
        if( c == first )
        {
            pP = (sP + 1);
            qP = (subP + 1);
            for( ;; )
            {
                q = *qP;
                if( q == '\0' )
                {
                    return (char *)sP;
                }
                if( *pP != q )
                {
                    break;
                }
                pP++;
                qP++;
            }
        }
        sP++;
    }
}
#endif

// Returns nonzero when c is one of the chars of set, its terminator not
// counted.
static int
inSet(char c, const char *setP)
{
    while( *setP )
    {
        if( *setP == c )
        {
            return 1;
        }
        setP++;
    }
    return 0;
}

// Returns the length of s's first stretch made only of chars in accept.
size_t
strspn(const char *sP, const char *acceptP)
{
const char *pP;

    pP = sP;
    while( *pP && inSet(*pP, acceptP) )
    {
        pP++;
    }
    return (pP - sP);
}

// Returns the length of s's first stretch made only of chars not in reject.
size_t
strcspn(const char *sP, const char *rejectP)
{
const char *pP;

    pP = sP;
    while( *pP && !inSet(*pP, rejectP) )
    {
        pP++;
    }
    return (pP - sP);
}

// Finds the first char of s that is in accept.
// Returns a pointer to it, or NULL when there is none.
char *
strpbrk(const char *sP, const char *acceptP)
{
    while( *sP )
    {
        if( inSet(*sP, acceptP) )
        {
            return (char *)sP;
        }
        sP++;
    }
    return NULL;
}

// Finds the next token of s, a stretch of chars not in delim, and writes a
// terminator over its end.
// A NULL s goes on from the last call's string.
// Returns the token, or NULL when only delimiters, or nothing, are left.
char *
strtok(char *sP, const char *delimP)
{
char *tokP;
char *endP;

    if( !sP )
    {
        sP = gTokNextP;
        if( !sP )
        {
            return NULL;
        }
    }
    tokP = (sP + strspn(sP, delimP));
    if( *tokP == '\0' )
    {
        gTokNextP = NULL;
        return NULL;
    }
    endP = (tokP + strcspn(tokP, delimP));
    if( *endP )
    {
        *endP = '\0';
        gTokNextP = (endP + 1);
    }
    else
    {
        gTokNextP = NULL;
    }
    return tokP;
}

// Compares two strings in the locale's order, which in "C" is strcmp's.
// Returns as strcmp does.
int
strcoll(const char *aP, const char *bP)
{
    return strcmp(aP, bP);
}

// Transforms src so strcmp gives strcoll's order, which in "C" is a copy,
// made only when it fits in n chars with its terminator.
// Returns src's length, and dst holds the copy only when that is below n.
size_t
strxfrm(char *dstP, const char *srcP, size_t n)
{
size_t len;

    len = strlen(srcP);
    if( len < n )
    {
        strcpy(dstP, srcP);
    }
    return len;
}

// Returns the text of the error number errnum, which the program must not
// change.
// Each value <errno.h> defines has one short text, glibc's where it is short.
// The strings are in the program's data only when it reaches strerror or
// perror.
char *
strerror(int errnum)
{
    switch( errnum )
    {
    case 0:
        return "Success";
    case ENOENT:
        return "No such file or directory";
    case EIO:
        return "Input/output error";
    case ENXIO:
        return "No such device or address";
    case EBADF:
        return "Bad file descriptor";
    case EAGAIN:
        return "Resource temporarily unavailable";
    case EACCES:
        return "Permission denied";
    case EBUSY:
        return "Device or resource busy";
    case EEXIST:
        return "File exists";
    case ENODEV:
        return "No such device";
    case EINVAL:
        return "Invalid argument";
    case EMFILE:
        return "Too many open files";
    case ENOTTY:
        return "Inappropriate ioctl for device";
    case EFBIG:
        return "File too large";
    case ENOSPC:
        return "No space left on device";
    case ESPIPE:
        return "Illegal seek";
    case EROFS:
        return "Read-only file system";
    case EPIPE:
        return "Broken pipe";
    case EDOM:
        return "Numerical argument out of domain";
    case ERANGE:
        return "Numerical result out of range";
    case EOVERFLOW:
        return "Value too large";
    case EILSEQ:
        return "Illegal byte sequence";
    }
    return "Unknown error";
}
