// a_linux.c - what only a program that gcc builds for Linux needs of the
// library.
//
// A program made with -native runs as a thread, whose C stack is memory that
// main() maps, and ALGOL's stack is also mapped.
// Raising the limit of the stack that Linux gives is not enough, since other
// memory can be mapped not far below it, as it is under gdb.

#include <time.h>
#ifdef A_NATIVE
#include <pthread.h>
#include <sys/mman.h>
#else
#include <sys/auxv.h>
#include <sys/resource.h>
#endif

#include "algol.h"

#undef fopen
#undef fclose

// What is left of the C stack when a recursion is stopped, for the library
// and for printing the fault.
#define STACK_LEFT 65536
#ifdef A_NATIVE
// A mapped stack is a multiple of this, which every size of page divides.
#define STACK_UNIT 65536
// The C stack, 256 MB.
#define STACK_SIZE (4096 * STACK_UNIT)
// The smallest stack worth having.
#define LEAST_STACK (16 * STACK_UNIT)
// What the stacks leave for the buffers of files, when memory is limited.
#define KEPT_FREE (16 * 1024 * 1024)
#else
// The stack a recursion can use when Linux sets no limit.
#define NO_LIMIT (64 * 1024 * 1024)
#endif

// The most streams open at one time, c1's FOPEN_MAX, and those of the console.
#define MOST_STREAMS 8
#define CONSOLE_STREAMS 3

// a60 recognizes a program that it made by this text, and can replace the program.
// The text is LINUX_MARK in a60.c.
__attribute__((used)) const char a_madeBy[] = "Made by a60 for Linux";

char *a_deepestP;
static int gStreams = CONSOLE_STREAMS;
static unsigned long long gStart;     // microseconds, when the program began

// Returns Linux's clock, in microseconds.
static unsigned long long
microseconds(void)
{
struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return( (now.tv_sec * 1000000ULL) + (now.tv_nsec / 1000) );
}

#ifdef A_NATIVE
// Records when the program began.
// It is called before main().
__attribute__((constructor)) static void
beginProgram(void)
{
    gStart = microseconds();
}

// Maps memory for a stack and returns its low end.
// *sizeP is the bytes wanted, and is halved until Linux gives them.
// Ends the program if it gives none.
// Notes:
// - Linux takes memory for a page only when it is first used.
static char *
mapStack(size_t *sizeP)
{
void *keptP;
void *lowP;

    keptP = mmap(NULL, KEPT_FREE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    while( (lowP = mmap(NULL, *sizeP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0))
        == MAP_FAILED )
    {
        *sizeP = *sizeP / 2 / STACK_UNIT * STACK_UNIT;
        if( *sizeP < LEAST_STACK )
        {
            fputs("fault: there is no memory for the stack\n", stdout);
            exit(1);
        }
    }
    if( keptP != MAP_FAILED )
    {
        munmap(keptP, KEPT_FREE);
    }
    return( lowP );
}

// Makes ALGOL's stack, of as many words as are given.
void
a_startStack(int words)
{
size_t size;

    size = (size_t)words * sizeof(int);
    a_topP = (int *)mapStack(&size);
    a_limitP = a_topP + (size / sizeof(int));
}

// Runs the program, as the thread that has the mapped C stack.
static void *
runProgram(void *noneP)
{
    (void)noneP;
    exit(a_program());
}

// Maps the C stack and runs the program on it.
// Notes:
// - ALGOL's stack can be mapped just below the C stack, and A_DEEP() is only in
//   ALGOL's recursive procedures.
//   The unit at the low end cannot be used, so C that goes too deep is
//   stopped there by a signal.
int
main(void)
{
pthread_attr_t attributes;
pthread_t thread;
size_t size;
char *lowP;
int problem;

    size = STACK_SIZE;
    lowP = mapStack(&size);
    mprotect(lowP, STACK_UNIT, PROT_NONE);
    a_deepestP = lowP + STACK_UNIT + STACK_LEFT;
    pthread_attr_init(&attributes);
    pthread_attr_setstack(&attributes, lowP, size);
    if( (problem = pthread_create(&thread, &attributes, runProgram, NULL)) )
    {
        printf("fault: the program cannot start, %s\n", strerror(problem));
        return( 1 );
    }
    pthread_join(thread, NULL);
    return( 0 );
}
#else
// Records when the program began, and finds how far down the C stack can go.
// It is called before main().
// Notes:
// - Linux counts the environment and the arguments as part of the stack.
//   They are at its top, and the name of the program is above them all.
__attribute__((constructor)) static void
beginProgram(void)
{
struct rlimit limit;
size_t size;
char *topP;

    gStart = microseconds();
    size = NO_LIMIT;
    if( !getrlimit(RLIMIT_STACK, &limit) && (limit.rlim_cur != RLIM_INFINITY) )
    {
        size = limit.rlim_cur;
    }
    if( !(topP = (char *)getauxval(AT_EXECFN)) )
    {
        topP = (char *)__builtin_frame_address(0);
    }
    a_deepestP = topP - size + STACK_LEFT;
}
#endif

// Prints a fault that has no value, and ends the program.
__attribute__((noreturn)) static void
endWith(const char *textP, int line)
{
    fputs(textP, stdout);
    a_endFault(line);
    abort();
}

// Reports a result that is too large for a PDP-1's integer.
void
a_integerOverflow(int line)
{
    endWith("fault: an integer is too large", line);
}

// Reports a result that is too large for a PDP-1's real.
void
a_realOverflow(int line)
{
    endWith("fault: a real is too large", line);
}

// Reports a division by 0.
void
a_zeroDivide(int line)
{
    endWith("fault: division by 0", line);
}

// Reports a recursion that has filled the C stack.
void
a_tooDeep(int line)
{
    endWith("fault: the recursion is too deep", line);
}

// Returns the value of what an integer parameter by name refers to.
int
a_loadIntegerLine(const int *atP, int type, int line)
{
    return( (type & A_REAL)?a_roundLine(*(const double *)atP, line):*atP );
}

// Returns the value of what a real parameter by name refers to.
double
a_loadRealLine(const int *atP, int type, int line)
{
    if( (type & A_REAL) && !(type & A_ROUNDED) )
    {
        return( *(const double *)atP );
    }
    return( a_loadIntegerLine(atP, type, line) );
}

// Copies elements of one arithmetic type to another.
void
a_copyMixedLine(int *toP, int toType, const int *fromP, int fromType, int count, int line)
{
    while( count )
    {
        if( toType & A_REAL )
        {
            a_storeReal(toP, toType, a_loadRealLine(fromP, fromType, line), line);
        }
        else
        {
            *toP = a_loadIntegerLine(fromP, fromType, line);
        }
        toP = toP + a_wordsOf(toType);
        fromP = fromP + a_wordsOf(fromType);
        count--;
    }
}

// Reads a clock of microseconds as IOT 2232 gives it, the low 18 bits and
// those above them.
void
a_readClock(unsigned *highP, unsigned *lowP)
{
unsigned long long now;

    now = microseconds();
    *lowP = now & 0777777;
    *highP = now >> 18;
}

// Returns the seconds since the program began.
double
a_sinceStart(void)
{
    return( (microseconds() - gStart) / 1e6 );
}

// Opens a file by the name c1 has for it.
// Returns NULL for a device that Linux does not have, or if as many streams
// are open as a PDP-1 can have, or with -native as Linux allows.
// Notes:
// - A mode's options are c1's, and are left out.
//   glibc would take their letters for its options.
// - The printer is not buffered, since devctl() writes to its descriptor.
FILE *
a_linuxOpen(const char *nameP, const char *modeP)
{
static const char *const absent[] = { "drum", "microtape", "disk", "dcs" };
char mode[8];
const char *pathP;
FILE *fileP;
size_t length;
size_t i;

    length = strcspn(nameP, ":");
    for( i = 0; i < (sizeof(absent) / sizeof(absent[0])); i++ )
    {
        if( (strlen(absent[i]) == length) && !memcmp(absent[i], nameP, length) )
        {
            errno = ENODEV;
            return( NULL );
        }
    }
#ifndef A_NATIVE
    if( gStreams == MOST_STREAMS )
    {
        errno = EMFILE;
        return( NULL );
    }
#endif
    snprintf(mode, sizeof(mode), "%.*s", (int)strcspn(modeP, ","), modeP);
    pathP = nameP;
    if( !strcmp(nameP, "tty") )
    {
        pathP = "/dev/tty";
    }
    else if( !strncmp(nameP, "ufs:", 4) || !strncmp(nameP, "lpt:", 4) )
    {
        pathP = nameP + 4;
    }
    if( !(fileP = fopen(pathP, mode)) )
    {
        return( NULL );
    }
    gStreams++;
    if( !strcmp(nameP, "lpt") || !strncmp(nameP, "lpt:", 4) )
    {
        setvbuf(fileP, NULL, _IONBF, 0);
    }
    return( fileP );
}

// Closes a file that a_linuxOpen() opened.
// Returns 0, or EOF if what was written could not be kept.
int
a_linuxClose(FILE *fileP)
{
    gStreams--;
    return( fclose(fileP) );
}
