// string.c - c1's string and memory functions, in C over byte addresses,
// two chars a word.
// The mem functions count chars, not words, as C requires; a void pointer
// is a byte address, so each is walked as a char pointer, and by words
// where both ends allow.
// A byte address is twice its word's address, plus 1 for the low half, so
// a char pointer made an unsigned pointer names its word.
// Comparisons are of unsigned chars, which plain char is.
//
// The loops walk pointers, never a size_t count.
// A size_t has 18 bits and a count with no known bound takes the long
// sequences for its ++ and --, while a byte address steps by idx.
// A count given is made an end pointer once; one of 2^17 chars or more,
// past any object, wraps it.
//
// The locale is always "C", so strcoll is strcmp and strxfrm a copy.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

#include <errno.h>
#include <string.h>

// Where strtok's next search starts; NULL once a string is used up, or
// before the first call.
// The start-up code zeroes it on every start.
static char *gTokNextP;

// The length of s, its terminator not counted.
// It is found a word at a time, the high half tested before the low, since
// a byte load is a call and a word load one instruction.
// An odd start's low half is tested alone first.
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
    // A count is below 0400000; the mask lets c1 see the result is never
    // all ones, so a caller's int or short of it is never -0 and its tests
    // need no add [0].
    return ((pP - sP) & 0377777);
}

// Copy src, its terminator included, to dst.
// Returns dst.
char *
strcpy(char *dstP, const char *srcP)
{
char *dP;

    dP = dstP;
    while( (*dP = *srcP) != '\0' )
    {
        dP++;
        srcP++;
    }
    return dstP;
}

// Copy at most n chars of src to dst, padding with zeros to n; dst is
// not terminated when src is n chars or longer.
// Returns dst.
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
    while( dP != endP )
    {
        *dP = '\0';
        dP++;
    }
    return dstP;
}

// Append src, its terminator included, to the string in dst.
// Returns dst.
char *
strcat(char *dstP, const char *srcP)
{
char *dP;

    dP = dstP;
    while( *dP )
    {
        dP++;
    }
    while( (*dP = *srcP) != '\0' )
    {
        dP++;
        srcP++;
    }
    return dstP;
}

// Compare two strings.
// Returns less than, equal to or greater than 0 as a is below, equal to
// or above b.
int
strcmp(const char *aP, const char *bP)
{
int a;
int b;

    // Each char loaded once, since a byte load is a call.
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

// Compare at most n chars of two strings.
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
    // The last char a may compare; n is not 0, so n-- needs no wrap.
    n--;
    lastP = aP + n;
    // Each char loaded once, as in strcmp.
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

// The first c in s, its terminator included, so c of 0 finds the end.
// Returns a pointer to it, or NULL when there is none.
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

// Copy the chars from src up to dst's end, the first char first, for
// memcpy and memmove.
static void
copyUp(char *dP, const char *sP, char *endP)
{
unsigned *wP;
unsigned *wEndP;
const unsigned *vP;

    // When the two start in the same half of a word, the words between an
    // odd first char and an odd last one are copied whole, a word load and
    // store where a char is two calls, and the char loop takes the odd
    // last char; else the char loop takes them all.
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

// Copy n chars from src to dst; the two must not overlap.
// Returns dst.
void *
memcpy(void *dstP, const void *srcP, size_t n)
{
    copyUp(dstP, srcP, ((char *)dstP + n));
    return dstP;
}

// Set n chars of dst to c, made a char, the words between an odd first
// char and an odd last one stored whole, the char in both halves.
// Returns dst.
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

// Compare n chars of a and b.
// Returns as strcmp does; 0 when n is 0.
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
    // between an odd first char and the end are passed over whole, then
    // the char loop finds the difference within the next two chars, or
    // takes the odd last char; else the char loop takes them all.
    // Words are compared as unsigned, bit patterns, since to a signed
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
    // Each char loaded once; unsigned, as a char is, so no minus zero.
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

// Copy n chars from src to dst, which may overlap.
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
    // Back, as copyUp goes forward, by words when the two start in the same
    // half of a word, the odd last char first, and the char loop takes the
    // odd first char last.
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
        // The first whole word, the one after an odd start's.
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

// The first c, made a char, in the n chars at s.
// Returns a pointer to it, or NULL when there is none.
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

// Append at most n chars of src to the string in dst, then a terminator,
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

// The last c in s, its terminator included, so c of 0 finds the end.
// Returns a pointer to it, or NULL when there is none.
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

// The first place in s where sub's chars appear in order.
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

    // Each char loaded once, sub's first char once for the whole search,
    // since a byte load is a call.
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

// Nonzero when c is one of the chars of set, its terminator not counted.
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

// The length of s's first stretch made only of chars in accept.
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

// The length of s's first stretch made only of chars not in reject.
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

// The first char of s that is in accept.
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

// The next token of s, a stretch of chars not in delim, its end written
// over with a terminator; a NULL s goes on from the last call's string.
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

// Compare two strings in the locale's order, which in "C" is strcmp's.
// Returns as strcmp does.
int
strcoll(const char *aP, const char *bP)
{
    return strcmp(aP, bP);
}

// Transform src for strcmp to give strcoll's order, in "C" a copy, made
// only when it fits in n chars with its terminator.
// Returns src's length; dst holds the copy only when that is below n.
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

// The text of the error number errnum, one short text for each value
// <errno.h> defines, glibc's where it is short; the strings are in the
// program's data only when it reaches strerror or perror.
// Returns the text, which the program must not change.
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
