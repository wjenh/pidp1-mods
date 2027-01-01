// Tests the host display library's Type 340.
//
// usage: testType340 test port [control]
//        testType340 H7c port [seconds]
//        testType340 H9 port [control | lost]
//        testType340 H9b port sample
//        testType340 H17 port sample
//
// Each test is its own process, since the library opens one port for the life of a program.
// With "control" a test sets up the one condition that must make it fail.
// Exits 0 if every check passed, 1 if one failed.
//
// 01-Jan-2027 Claude - initial version

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

#include <pdp1/host.h>
#include <pdp1/type30.h>
#include <pdp1/type340.h>

#include "client.h"

#define BOX_POINTS 400
#define BOX_LOW 400
#define BOX_HIGH 500
#define SETTLE_US 30000             // for words that should not have been sent
#define STOP_MS 1000                // far longer than any list here that stops

// The time of one round of the looping box, in us.
// A word is 5, its setup 0.5 in the vector and subroutine modes, an X word 35 more, and a side is
// 127 pulses of 1.5.
// There are three words up to the X word, four sides, a parameter word and the jump.
#define LOOP_US ((3 * 5) + 35 + (4 * (5.5 + (127 * 1.5))) + 5 + 5.5)

#define LISTS 9                     // one more than the library's windows
#define RACE_WORDS 4000
#define RACE_ROUNDS 20000
#define SLEEP_SECONDS 4.0

// The Type 30's points, in rows above the 340's box.
#define POINT_US 50
#define CHUNKS 10
#define CHUNK_POINTS 1000
#define ROW_POINTS 1000
#define ROWS_X 12
#define ROWS_Y 700
#define ROWS_LEVEL 3

// The sample's Type 33 text, four lines of 30, 32, 25 and 32 characters, all above the 340's.
// A character at size 2 is 35 dot positions of 2 us and 12 us to move on, and a dot is 3 us more.
#define TEXT33_LOW 650
#define TEXT33_CHARS (30 + 32 + 25 + 32)
#define TEXT33_LEFT 32
#define TEXT33_TOP 812
#define TEXT33_BOTTOM 692
#define CHAR_US ((35 * 2) + 12)
#define DOT_US 3
#define SAMPLE_WORDS 300000

// A box of 100 units, from 400, 400.
#define BOX(settings) \
    T340_SCALE(0) | T340_INTENSITY(5) | (settings) | T340_NEXT(T340_POINT), \
    T340_Y(BOX_LOW) | T340_NEXT(T340_POINT), \
    T340_X(BOX_LOW) | T340_NEXT(T340_VECTOR), \
    T340_DELTAX(100) | T340_RIGHT | T340_VISIBLE, \
    T340_DELTAY(100) | T340_UP | T340_VISIBLE, \
    T340_DELTAX(100) | T340_LEFT | T340_VISIBLE, \
    T340_DELTAY(100) | T340_DOWN | T340_VISIBLE | T340_END

#define STEPS(a, b, c, d) (T340_SET1(a) | T340_SET2(b) | T340_SET3(c) | T340_SET4(d))
#define JITTER (T340_VISIBLE | STEPS(T340_INCUP, T340_INCDOWN, T340_INCUP, T340_INCDOWN))
#define TRAP (T340_VISIBLE | STEPS(T340_INCRIGHT, T340_INCRIGHT, T340_INCRIGHT, T340_INCRIGHT))

static Client client;

static int plain[] = { BOX(0), T340_HALT };
static int penBox[] = { BOX(T340_LPON), T340_HALT };
static int looped[] T340_LIST = { BOX(0), T340_NEXT(T340_SUBROUTINE), 0 };
static int caller[] T340_LIST = { T340_NEXT(T340_SUBROUTINE), 0, T340_HALT };
static int depositor[] T340_LIST = { 0, BOX(0), T340_NEXT(T340_SUBROUTINE), 0 };
static int escaper[] T340_LIST = { BOX(0), T340_HALT };

static unsigned int picked[MAXWORDS];   // the words of one display, in the order they came

static int longList[RACE_WORDS];
static int shortLists[LISTS][RACE_WORDS];

static bool
onBox(unsigned int word, int low, int high)
{
int x;
int y;

    x = WORD_X(word);
    y = WORD_Y(word);
    return( (x >= BOX_LOW) && (x <= BOX_HIGH) && (y >= low) && (y <= high) &&
        ((x == BOX_LOW) || (x == BOX_HIGH) || (y == low) || (y == high)) );
}

// Counts the client's words from one on that are not on the box.
static int
offBox(int from, int to)
{
int i;
int off;

    off = 0;
    for( i = from; i < to; ++i )
    {
        off += !onBox(client.words[i], BOX_LOW, BOX_HIGH);
    }

    return(off);
}

// Waits for a flag, but not for ever as t340_wait() does.
static int
waitFlags(int ms)
{
double end;

    end = seconds() + (ms / 1000.0);
    while( !t340_flags() && (seconds() < end) )
    {
        usleep(100);
    }

    return(t340_flags());
}

// Waits for a flag without giving up the processor, for the tests that need to be quick to see it.
// Returns the flags.
static int
waitSpinning(double limit)
{
double end;

    end = seconds() + limit;
    while( !t340_flags() && (seconds() < end) )
    {
    }

    return(t340_flags());
}

// Returns how many words the client has once no more are coming.
static int
settled(void)
{
    usleep(SETTLE_US);
    return(clientCount(&client, 0));
}

// H6. Lists of each kind, through the public calls.
// The control builds a jump with (int), as a c1 program does.
static void
testLists(int port, bool control)
{
static int fromWindow[] = { T340_NEXT(T340_SUBROUTINE), 0, T340_HALT };
static int text[8];
int from;
int count;
int i;
int before;
double rate;
double best;
double start;

    pdp1_display_open(port);
    check((t340_where() == NULL) && (t340_flags() == 0), "nothing has run");
    clientOpen(&client, port);
    pdp1_display_wait(2000);

    t340_start(plain);
    check(t340_wait() == T340_STOPPED, "an ordinary list stops");
    count = settled();
    printf("    %d points, %d off the box\n", count, offBox(0, count));
    check((count == BOX_POINTS) && (offBox(0, count) == 0), "its box is drawn once");
    check(WORD_LEVEL(client.words[0]) == 5, "at its intensity");
    check(t340_where() == &plain[8], "the 340 is one past the halt");
    t340_clear();
    check(t340_flags() == 0, "the flags are cleared");

    // A list that loops.
    looped[8] = (T340_JUMP | T340_NEXT(T340_PARAMETER) |
        ((control)?(int)(intptr_t)looped:T340_ADDR(looped)));
    from = count;
    t340_start(looped);

    // A busy machine can only slow it, so the best of several short times is the one that counts.
    best = 0;
    for( i = 0; i < 10; ++i )
    {
        before = clientCount(&client, 0);
        start = seconds();
        usleep(30000);
        count = clientCount(&client, 0);
        rate = ((count - before) / (seconds() - start));
        best = (rate > best)?rate:best;
    }
    printf("    looping, %.0f points a second of %.0f, %d off the box\n", best,
        ((BOX_POINTS * 1e6) / LOOP_US), offBox(from, count));
    check((count > (from + (10 * BOX_POINTS))) && (offBox(from, count) == 0), "a list loops");
    check(t340_flags() == 0, "and has no flag set");
    best = (best / ((BOX_POINTS * 1e6) / LOOP_US));
    check((best > 0.95) && (best < 1.05), "at the 340's speed");

    // The word with the box's Y coordinate is changed while it loops.
    looped[1] = (T340_Y(600) | T340_NEXT(T340_POINT));
    usleep(SETTLE_US);
    from = clientCount(&client, 0);
    count = clientCount(&client, (from + 2000));
    for( i = from; (i < count) && onBox(client.words[i], 600, 700); ++i )
    {
    }
    check((count >= (from + 2000)) && (i == count), "a change shows while it runs");

    t340_stop();
    check(waitFlags(STOP_MS) == T340_STOPPED, "it is stopped");
    from = settled();
    check(settled() == from, "and draws no more");
    check(t340_where() != NULL, "the 340 is in a list");

    // A subroutine that returns by a jump the 340 deposits at its end.
    depositor[0] = (T340_DEPOSIT | T340_NEXT(T340_PARAMETER) | T340_ADDR(&depositor[9]));
    caller[1] = (T340_SAVE | T340_NEXT(T340_SUBROUTINE) | T340_ADDR(depositor));
    t340_start(caller);
    check(waitFlags(STOP_MS) == T340_STOPPED, "a subroutine with a deposit returns");
    count = settled();
    check((count == (from + BOX_POINTS)) && (offBox(from, count) == 0), "and has drawn its box");
    check(t340_where() == &caller[3], "to its caller");
    check(depositor[9] == (T340_JUMP | T340_ADDR(&caller[2])), "the jump is in the program's list");

    // A subroutine called from an ordinary list, which returns when its vectors end.
    from = count;
    fromWindow[1] = (T340_SAVE | T340_NEXT(T340_PARAMETER) | T340_ADDR(escaper));
    t340_start(fromWindow);
    check(waitFlags(STOP_MS) == T340_STOPPED, "a subroutine called from an ordinary list returns");
    count = settled();
    check((count == (from + BOX_POINTS)) && (offBox(from, count) == 0), "and has drawn its box");
    check(t340_where() == &fromWindow[3], "to its caller");

    // The shift, two letters and the start of a third code in the first bit of a word.
    check((t340_text(text, "AA ") == 2) && ((text[0] & 0777777) == 0350101) && ((text[1] & 0777777) == 0403700) &&
        (text[1] < 0), "t340_text packs its words");
    check((t340_text(text, "Ab") == 2) && (text[0] == 0350136) && (text[1] == 0023700), "and shifts");
}

// H6b. A list that leads to an address where there is none.
static void
testOutside(int port)
{
static int lost[] = { T340_NEXT(T340_SUBROUTINE), 0 };
int mode;
int stopped;

    pdp1_display_open(port);
    clientOpen(&client, port);
    pdp1_display_wait(2000);
    stopped = 0;
    for( mode = 0; mode < 8; ++mode )
    {
        lost[1] = (T340_JUMP | T340_NEXT(mode) | 017000);
        t340_start(lost);
        stopped += (waitFlags(STOP_MS / 4) == T340_STOPPED);
    }
    printf("    stopped in %d of 8 modes, %d points\n", stopped, settled());
    check(stopped == 8, "the 340 stops, whatever its mode");
    check(settled() == 0, "and has drawn nothing");
    check(t340_where() == NULL, "it is in no list");
    check(T340_ADDR(plain) == 017777, "an ordinary array has no T340_ADDR");
}

// H7. More ordinary lists than the library has windows, each in turn.
static void
testWindows(int port)
{
static int lists[LISTS][5];
int i;
int round;
int count;
int right;
int where;

    pdp1_display_open(port);
    clientOpen(&client, port);
    pdp1_display_wait(2000);
    where = 0;
    for( round = 0; round < 2; ++round )
    {
        for( i = 0; i < LISTS; ++i )
        {
            lists[i][0] = (T340_SCALE(0) | T340_INTENSITY(5) | T340_NEXT(T340_POINT));
            lists[i][1] = (T340_Y(100 * (i + 1)) | T340_NEXT(T340_POINT));
            lists[i][2] = (T340_X(10 + round) | T340_SHOW | T340_NEXT(T340_PARAMETER));
            lists[i][3] = T340_HALT;
            t340_start(lists[i]);
            waitFlags(STOP_MS);
            where += (t340_where() == &lists[i][4]);
        }
    }

    count = settled();
    right = 0;
    for( i = 0; i < count; ++i )
    {
        right += ((WORD_X(client.words[i]) == (10 + (i / LISTS))) &&
            (WORD_Y(client.words[i]) == (100 * ((i % LISTS) + 1))));
    }
    check((count == (2 * LISTS)) && (right == count), "each list is drawn in turn");
    check(where == (2 * LISTS), "and t340_where is in it");
}

// H7b. A list started while another runs, many times over.
// The one running never reads the new one's words.
// Each short list has words after its halt, at the places where the long one is running, that would
// draw to the right of both.
static void
testRace(int port)
{
unsigned int spin;
int i;
int j;
int count;
int drawn;
int trapped;
double end;

    longList[0] = (T340_SCALE(0) | T340_INTENSITY(5) | T340_NEXT(T340_POINT));
    longList[1] = (T340_Y(500) | T340_NEXT(T340_POINT));
    longList[2] = (T340_X(300) | T340_NEXT(T340_INCREMENT));
    for( i = 0; i < LISTS; ++i )
    {
        memcpy(shortLists[i], longList, (3 * sizeof(int)));
        shortLists[i][2] = (T340_X(600) | T340_NEXT(T340_INCREMENT));
        shortLists[i][3] = (JITTER | T340_END);
        shortLists[i][4] = T340_HALT;
        for( j = 5; j < RACE_WORDS; ++j )
        {
            shortLists[i][j] = TRAP;
        }
    }
    for( j = 3; j < RACE_WORDS; ++j )
    {
        longList[j] = JITTER;
    }

    pdp1_display_open(port);
    clientOpen(&client, port);
    pdp1_display_wait(2000);
    spin = 1;
    for( i = 0; i < RACE_ROUNDS; ++i )
    {
        t340_start(longList);

        // Long enough for the long list to be past the short one's halt, and never the same.
        spin = ((spin * 1103515245u) + 12345u);
        end = seconds() + 110e-6 + (((spin >> 16) & 15) * 1e-6);
        while( seconds() < end )
        {
        }
        t340_start(shortLists[i % LISTS]);
        waitSpinning(1.0);
    }

    count = settled();
    drawn = 0;
    trapped = 0;
    for( i = 0; i < count; ++i )
    {
        drawn += (WORD_X(client.words[i]) == 300);
        trapped += ((WORD_X(client.words[i]) != 300) && (WORD_X(client.words[i]) != 600));
    }
    printf("    %d points, %d of the long list, %d of words it should not read\n", count, drawn, trapped);
    check(count < MAXWORDS, "the client had room");
    check(drawn > RACE_ROUNDS, "the long list was running");
    check(trapped == 0, "it read only its own words");
}

// H7c. A list started as the one before it stops and the 340's thread goes to sleep.
// The program does not wait for the flag, since a start after it is always late enough.
// The second start comes while the thread is awake and leaves it a wakeup it has not used, so it
// looks for a command once more before it sleeps.
// A flag must be the new list's, and one that is cleared must stay clear.
// A lost wakeup can be as rare as 1 list in 40,000 here.
// That takes a minute of this test to see, so it can be given a longer time.
static void
testSleep(int port, double length)
{
// Vectors, in which the thread looks for a command every 1.5 microseconds and never sleeps.
static int vectors[] = { T340_SCALE(0) | T340_NEXT(T340_VECTOR), T340_DELTAX(100) | T340_RIGHT,
    T340_DELTAX(100) | T340_LEFT, T340_DELTAX(100) | T340_RIGHT, T340_DELTAX(100) | T340_LEFT | T340_END,
    T340_HALT };
unsigned int spin;
int rounds;
int stuck;
int stale;
int again;
double end;
double until;

    pdp1_display_open(port);
    spin = 1;
    rounds = 0;
    stuck = 0;
    stale = 0;
    again = 0;
    end = seconds() + length;
    while( seconds() < end )
    {
        t340_start(vectors);
        until = seconds() + 100e-6;
        while( seconds() < until )
        {
        }
        t340_start(plain + 7);

        // The halt takes 5 microseconds, and the thread is asleep a little after that.
        spin = ((spin * 1103515245u) + 12345u);
        until = seconds() + 3e-6 + (((spin >> 16) & 1023) * 6e-9);
        while( seconds() < until )
        {
        }
        t340_start(plain + 7);
        until = seconds() + 0.02;
        while( !t340_flags() && (seconds() < until) )
        {
        }

        // A flag left from the list before is gone when the new one begins.
        if( seconds() >= until )
        {
            ++stuck;
        }
        else if( t340_flags() != T340_STOPPED )
        {
            ++stale;
        }
        else
        {
            t340_clear();
            until = seconds() + 15e-6;
            while( seconds() < until )
            {
            }
            again += (t340_flags() != 0);
        }
        ++rounds;
    }
    printf("    %d rounds, %d lists not run, %d flags of the list before, %d set again after a clear\n", rounds,
        stuck, stale, again);
    check((rounds > 1000) && (stuck == 0), "every list is run");
    check(stale == 0, "each flag is the new list's");
    check(again == 0, "a flag that is cleared stays clear");
}

// H8. A pen hit, its place, and going on after it. The control does not go on.
static void
testPen(int port, bool control)
{
int x;
int y;
int first;
int count;

    pdp1_display_open(port);
    clientOpen(&client, port);
    pdp1_display_wait(2000);

    // The middle of the box's right side, in the Type 30's coordinates, which the client sends.
    clientPen(&client, (BOX_HIGH - 512), (450 - 512), false);
    t340_start(penBox);
    check(waitFlags(STOP_MS) == T340_PENHIT, "the pen is seen");
    first = settled();
    printf("    %d points before the hit\n", first);
    check((first > 100) && (first < 150), "on the side it is on");
    x = -1;
    y = -1;
    check(t340_pen(&x, &y) == 1, "t340_pen says so");
    printf("    at %d, %d\n", x, y);
    check((abs(x - BOX_HIGH) <= 2) && (abs(y - 450) <= 2), "and where");
    check(t340_pen(NULL, NULL) == 1, "or only that");

    if( !control )
    {
        t340_resume();
        check((t340_flags() & T340_PENHIT) == 0, "the hit is not seen twice");
    }
    check(waitFlags(STOP_MS) == T340_STOPPED, "the list goes on to its halt");
    count = settled();
    check((count == BOX_POINTS) && (offBox(0, count) == 0), "and all of its box is drawn");
    check(t340_pen(&x, &y) == 0, "the pen flag is clear");
}

// H18. The library's threads, with the 340's.
static void
testThreads(int port)
{
int blocked;
int others;

    pdp1_display_open(port);
    t340_start(plain);
    others = libraryThreads(&blocked);
    check((others == 3) && (blocked == 3), "the library's threads block the program's signals");
}

// Copies the client's words that are at or above a height, or those below it, to picked.
// Returns how many there are.
static int
pickWords(int from, int to, int height, bool above)
{
int i;
int count;

    count = 0;
    for( i = from; i < to; ++i )
    {
        if( (WORD_Y(client.words[i]) >= height) == above )
        {
            picked[count++] = client.words[i];
        }
    }

    return(count);
}

// Takes one word out of picked, as if it had been lost.
static void
loseWord(int count, int index)
{
    if( count > index )
    {
        memmove(&picked[index], &picked[index + 1], ((size_t)((count - index) - 1) * sizeof(picked[0])));
    }
}

// Counts the words of picked that differ from the word one round before.
static int
offRound(int count, int round)
{
int i;
int off;

    off = 0;
    for( i = round; i < count; ++i )
    {
        off += (picked[i] != picked[i - round]);
    }

    return(off);
}

// Returns the length of picked's first round, up to where its first two words come again.
// Returns 0 if they do not.
static int
roundLength(int count)
{
int i;

    for( i = 2; i < (count - 1); ++i )
    {
        if( (picked[i] == picked[0]) && (picked[i + 1] == picked[1]) )
        {
            return(i);
        }
    }

    return(0);
}

// H9. Both displays at once, a list that loops and points from the program.
// Every point of each arrives, in its order, and each display keeps its speed.
// One control does not start the 340, and the other takes out one word of each display's.
static void
testBoth(int port, bool control, bool lost)
{
int chunk;
int i;
int point;
int from;
int before;
int count;
int points;
int boxes;
int wrong;
double start;
double took;
double shortest;
double rate;
double best;

    pdp1_display_open(port);
    clientOpen(&client, port);
    pdp1_display_wait(2000);

    // One box alone is what each round of the loop must be.
    t340_start(plain);
    waitFlags(STOP_MS);
    from = settled();
    check((from == BOX_POINTS) && (offBox(0, from) == 0), "the box alone is drawn");

    looped[8] = (T340_JUMP | T340_NEXT(T340_PARAMETER) | T340_ADDR(looped));
    if( !control )
    {
        t340_start(looped);
    }

    // A busy machine can only slow either one, so the best of several short times counts.
    point = 0;
    shortest = 1e9;
    best = 0;
    for( chunk = 0; chunk < CHUNKS; ++chunk )
    {
        before = clientCount(&client, 0);
        start = seconds();
        for( i = 0; i < CHUNK_POINTS; ++i )
        {
            __dpy((((point % ROW_POINTS) + ROWS_X) - 512), ((ROWS_Y + (point / ROW_POINTS)) - 512), ROWS_LEVEL);
            ++point;
        }
        took = (seconds() - start);
        rate = (((clientCount(&client, 0) - before) - CHUNK_POINTS) / took);
        shortest = (took < shortest)?took:shortest;
        best = (rate > best)?rate:best;
    }
    t340_stop();
    waitFlags(STOP_MS);
    count = settled();
    check(count < MAXWORDS, "the client had room");

    points = pickWords(from, count, ROWS_Y, true);
    if( lost )
    {
        loseWord(points, 500);
    }
    wrong = 0;
    for( i = 0; i < points; ++i )
    {
        wrong += ((WORD_X(picked[i]) != ((i % ROW_POINTS) + ROWS_X)) ||
            (WORD_Y(picked[i]) != (ROWS_Y + (i / ROW_POINTS))) || (WORD_LEVEL(picked[i]) != ROWS_LEVEL));
    }
    printf("    %d points of the Type 30's, %d out of place, %d of them in %.1f ms\n", points, wrong,
        CHUNK_POINTS, (shortest * 1000));
    check((points == point) && (wrong == 0), "every point of the Type 30's is there, in order");
    shortest = (shortest / (CHUNK_POINTS * POINT_US * 1e-6));
    check((shortest > 0.95) && (shortest < 1.05), "at the Type 30's speed");

    boxes = pickWords(0, count, ROWS_Y, false);
    if( lost )
    {
        loseWord(boxes, 1000);
    }
    wrong = offRound(boxes, BOX_POINTS);
    printf("    %d points of the 340's, %d out of place, %.0f a second of %.0f\n", boxes, wrong, best,
        ((BOX_POINTS * 1e6) / LOOP_US));
    check((boxes > (100 * BOX_POINTS)) && (wrong == 0), "every point of the 340's is there, in order");
    best = (best / ((BOX_POINTS * 1e6) / LOOP_US));
    check((best > 0.95) && (best < 1.05), "at the 340's speed");
}

// Starts a sample on a port, and connects to it.
// Returns its process.
static pid_t
startSample(int port, const char *sampleP)
{
pid_t child;
char name[16];
double end;

    if( !(child = fork()) )
    {
        snprintf(name, sizeof(name), "%d", port);
        setenv("PDP1_DISPLAY_PORT", name, 1);
        execl(sampleP, sampleP, (char *)NULL);
        _exit(3);
    }

    end = seconds() + 2.0;
    while( !clientOpen(&client, port) && (seconds() < end) )
    {
        usleep(10000);
    }

    return(child);
}

// H9b. The sample with both displays. The control is another sample.
static void
testDual(int port, const char *sampleP)
{
pid_t child;
int first;
int count;
int words;
int round;
int i;
int low;
int high;
int left;
double start;
double took;
double rounds;
double expected;

    child = startSample(port, sampleP);
    usleep(SETTLE_US);
    first = clientCount(&client, 0);
    start = seconds();
    while( (clientCount(&client, 0) < SAMPLE_WORDS) && (seconds() < (start + 1.0)) )
    {
        usleep(1000);
    }
    took = (seconds() - start);
    count = clientCount(&client, 0);
    kill(child, SIGKILL);
    waitpid(child, NULL, 0);

    // The first word can be in the middle of a round, and every later round is the same from there.
    words = pickWords(first, count, TEXT33_LOW, true);
    round = roundLength(words);
    low = 1023;
    high = 0;
    left = 1023;
    for( i = 0; i < round; ++i )
    {
        low = (WORD_Y(picked[i]) < low)?WORD_Y(picked[i]):low;
        high = (WORD_Y(picked[i]) > high)?WORD_Y(picked[i]):high;
        left = (WORD_X(picked[i]) < left)?WORD_X(picked[i]):left;
    }
    rounds = (round)?((double)words / round):0;
    expected = (took / (((TEXT33_CHARS * CHAR_US) + (round * DOT_US)) * 1e-6));
    printf("    the Type 33's text, %d points, %d a round, from %d, %d up to %d, %d out of place\n", words, round,
        left, low, high, offRound(words, round));
    printf("    %.2f rounds of %.2f in %.3f s\n", rounds, expected, took);
    check((round > 1000) && (offRound(words, round) == 0), "the Type 33's text is drawn over and over");
    check((left == TEXT33_LEFT) && (low == TEXT33_BOTTOM) && (high == (TEXT33_TOP + (6 * T33_DOT(2)))),
        "at its place");
    check((rounds > (0.9 * expected)) && (rounds < (1.1 * expected)), "at its speed");

    words = pickWords(first, count, TEXT33_LOW, false);
    round = roundLength(words);
    printf("    the 340's text, %d points, %d a round, %d out of place, %.1f rounds\n", words, round,
        offRound(words, round), (round)?((double)words / round):0.0);
    check((round > 1000) && (offRound(words, round) == 0), "and so is the 340's");
}

// H17. The sample, a ball that falls to a floor. The control is another sample.
static void
testSample(int port, const char *sampleP)
{
static bool floorAt[1024];
pid_t child;
int i;
int count;
int floorPoints;
int centers;
int advances;
int x;
int lastX;

    child = startSample(port, sampleP);
    usleep(1000000);
    kill(child, SIGKILL);
    waitpid(child, NULL, 0);

    // A frame is the ball's center, its circle and then the floor.
    count = clientCount(&client, 0);
    floorPoints = 0;
    centers = 0;
    advances = 0;
    lastX = -1;
    for( i = 0; i < (count - 1); ++i )
    {
        x = WORD_X(client.words[i]);
        if( (WORD_Y(client.words[i]) == 20) && (WORD_LEVEL(client.words[i]) == 2) && !floorAt[x] )
        {
            floorAt[x] = true;
            ++floorPoints;
        }

        // The floor's last point comes before the next center.
        if( (i > 0) && (WORD_LEVEL(client.words[i]) == 6) && (WORD_LEVEL(client.words[i - 1]) == 2) )
        {
            ++centers;
            advances += (x == (lastX + 5));
            lastX = x;
        }
    }
    printf("    %d points, %d of the floor, %d frames, the ball 5 units on in %d\n", count, floorPoints, centers,
        advances);
    check(floorPoints == 512, "the floor is drawn");
    check((centers > 50) && (centers < 170), "the frames are paced");
    check(advances > ((centers * 8) / 10), "the ball moves");
}

int
main(int argc, char **argv)
{
const char *testP;
int port;
bool control;

    if( argc < 3 )
    {
        fprintf(stderr, "usage: testType340 test port [control]\n");
        return(2);
    }

    setvbuf(stdout, NULL, _IONBF, 0);   // H9b and H17 fork
    testP = argv[1];
    port = atoi(argv[2]);
    control = (argc > 3);
    if( !strcmp(testP, "H6") )
    {
        testLists(port, control);
    }
    else if( !strcmp(testP, "H6b") )
    {
        testOutside(port);
    }
    else if( !strcmp(testP, "H7") )
    {
        testWindows(port);
    }
    else if( !strcmp(testP, "H7b") )
    {
        testRace(port);
    }
    else if( !strcmp(testP, "H7c") )
    {
        testSleep(port, (argc > 3)?atof(argv[3]):SLEEP_SECONDS);
    }
    else if( !strcmp(testP, "H8") )
    {
        testPen(port, control);
    }
    else if( !strcmp(testP, "H9") )
    {
        testBoth(port, (control && !strcmp(argv[3], "control")), (control && !strcmp(argv[3], "lost")));
    }
    else if( !strcmp(testP, "H9b") && (argc > 3) )
    {
        testDual(port, argv[3]);
    }
    else if( !strcmp(testP, "H17") && (argc > 3) )
    {
        testSample(port, argv[3]);
    }
    else if( !strcmp(testP, "H18") )
    {
        testThreads(port);
    }
    else
    {
        fprintf(stderr, "no test %s\n", testP);
        return(2);
    }

    return( (failures)?1:0 );
}
