// Tests the host display library's Type 33.
//
// usage: testType33 test port [control]
//        testType33 H16 port sample [control]
//
// Each test is its own process, since the library opens one port for the life of a program.
// With "control" a test sets up the one condition that must make it fail.
// GLYPHTABLE, a string given by the compile, is the table the library's glyphs are made from.
// It is read here by other code than the library's Makefile, and checked against its comments.
// Exits 0 if every check passed, 1 if one failed.
//
// 01-Jan-2027 Claude - initial version

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

#include <pdp1/host.h>
#include <pdp1/type30.h>
#include <type30/type30utils.h>

#include "client.h"

#define CHARS 96
#define COLUMNS 5
#define ROWS 7
#define MAXEXPECTED 8000
#define SETTLE_US 30000             // for words that should not have been sent
#define CENTER 512

typedef struct
{
    unsigned int left;
    unsigned int right;
    bool dot[COLUMNS][ROWS];        // the left column and the bottom row are 0
} Symbol;

typedef struct
{
    int count;
    unsigned int words[MAXEXPECTED];
} Expected;

static Client client;
static int seen;                    // how many of the client's words have been checked
static Expected expected;
static Symbol symbols[CHARS];

// As they look, the top row first.
static const struct
{
    char c;
    const char *rows[ROWS];
} pictures[] =
{
    { 'A', { ".###.", "#...#", "#...#", "#...#", "#####", "#...#", "#...#" } },
    { 'F', { "#####", "#....", "#....", "###..", "#....", "#....", "#...." } },
    { 'L', { "#....", "#....", "#....", "#....", "#....", "#....", "#####" } },
    { '4', { "...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#." } }
};

// Sets a symbol's dots from its two words.
static void
decode(Symbol *sP)
{
int i;
bool lit;

    for( i = 0; i < (COLUMNS * ROWS); ++i )
    {
        if( i < 17 )
        {
            lit = ((sP->left & (0400000u >> i)) != 0);
        }
        else
        {
            lit = ((sP->right & (0400000u >> (i - 17))) != 0);
        }

        sP->dot[i / ROWS][i % ROWS] = lit;
    }
}

// Reads the glyph table, whose comment on each line is the character.
static void
readTable(void)
{
FILE *fP;
char line[200];
char *commentP;
Symbol symbol;
int count;
int named;
int c;

    count = 0;
    named = 0;
    if( (fP = fopen(GLYPHTABLE, "r")) )
    {
        while( fgets(line, sizeof(line), fP) )
        {
            if( sscanf(line, " %o; %o", &(symbol.left), &(symbol.right)) != 2 )
            {
                continue;
            }

            if( count < CHARS )
            {
                c = ' ' + count;
                symbols[count] = symbol;
                decode(&symbols[count]);
                commentP = strstr(line, "// ");
                named += (commentP && ((commentP[3] == c) || (c == ' ') || (c == '\\')));
            }
            ++count;
        }
        fclose(fP);
    }

    check((count == CHARS) && (named == CHARS), "the table has 96 characters in order");
}

// Adds the dots of a symbol to what should arrive.
static void
expectSymbol(const Symbol *sP, int screenX, int screenY, int pitch, int level)
{
int column;
int row;

    for( column = 0; column < COLUMNS; ++column )
    {
        for( row = 0; row < ROWS; ++row )
        {
            if( sP->dot[column][row] && (expected.count < MAXEXPECTED) )
            {
                expected.words[expected.count++] = (unsigned int)((screenX + (column * pitch)) |
                    ((screenY + (row * pitch)) << 10) | (level << 20));
            }
        }
    }
}

static void
expectChar(int c, int screenX, int screenY, int pitch, int level)
{
    expectSymbol(&symbols[c - ' '], screenX, screenY, pitch, level);
}

// Checks that what was expected has arrived, in order, and nothing else, and starts again.
static void
checkArrived(const char *whatP)
{
int i;
int wrong;
unsigned int word;

    clientCount(&client, (seen + expected.count));
    usleep(SETTLE_US);
    wrong = (clientCount(&client, 0) != (seen + expected.count));
    if( wrong )
    {
        printf("    %d arrived, not %d\n", (clientCount(&client, 0) - seen), expected.count);
    }

    for( i = 0; !wrong && (i < expected.count); ++i )
    {
        word = client.words[seen + i] & 037777777;
        if( word != expected.words[i] )
        {
            printf("    dot %d at %d, %d level %d, not %d, %d level %d\n", i, WORD_X(word), WORD_Y(word),
                WORD_LEVEL(word), WORD_X(expected.words[i]), WORD_Y(expected.words[i]),
                WORD_LEVEL(expected.words[i]));
            wrong = 1;
        }
    }

    check(!wrong, whatP);
    seen = clientCount(&client, 0);
    expected.count = 0;
}

static void
connectClient(int port)
{
    pdp1_display_open(port);
    clientOpen(&client, port);
    pdp1_display_wait(2000);
}

// H10. Every character's dots. The control exchanges two columns of what is expected.
static void
testGlyphs(int port, bool control)
{
Symbol symbol;
bool saved[ROWS];
int size;
int i;
int j;
int x;
int y;
int column;
int row;

    connectClient(port);
    if( control )
    {
        for( i = 0; i < CHARS; ++i )
        {
            memcpy(saved, symbols[i].dot[1], sizeof(saved));
            memcpy(symbols[i].dot[1], symbols[i].dot[2], sizeof(saved));
            memcpy(symbols[i].dot[2], saved, sizeof(saved));
        }
    }

    for( size = 0; size <= 3; size += 3 )
    {
        t33_format(T33_SIZE(size));
        for( i = 0; i < CHARS; ++i )
        {
            x = ((i % 16) * 60) - 480;
            y = ((i / 16) * 60) - 190;
            t33_at(x, y, 0);
            t33_putc(' ' + i);
            expectChar((' ' + i), (x + CENTER), (y + CENTER), (2 + size), 4);
        }
        checkArrived((size)?"96 characters at size 3":"96 characters at size 0");
    }

    for( i = 0; i < (int)(sizeof(pictures) / sizeof(pictures[0])); ++i )
    {
        for( column = 0; column < COLUMNS; ++column )
        {
            for( row = 0; row < ROWS; ++row )
            {
                symbol.dot[column][row] = (pictures[i].rows[(ROWS - 1) - row][column] == '#');
            }
        }

        t33_at(10, 10, 0);
        t33_putc(pictures[i].c);
        expectSymbol(&symbol, (CENTER + 10), (CENTER + 10), 5, 4);
    }
    checkArrived("A, F, L and 4 as they look");

    // The character after a subscript is back on the line.
    i = 'A' - ' ';
    j = 'F' - ' ';
    t33_at(100, 100, 0);
    t33_glyph((symbols[i].left | T33_SUBSCRIPT), symbols[i].right);
    t33_glyph(symbols[j].left, symbols[j].right);
    expectChar('A', (CENTER + 100), (CENTER + 90), 5, 4);
    expectChar('F', (CENTER + 125), (CENTER + 100), 5, 4);
    checkArrived("a subscript is two dot pitches down");
}

// H11. Where characters go, and their levels, with the port opened by the first one.
static void
testPlaces(int port)
{
static const int levels[][2] = { { 0, 4 }, { 3, 7 }, { 4, 0 } };
char name[16];
int i;
bool cross;
int low[2];
int high[2];
int place[2];

    snprintf(name, sizeof(name), "%d", port);
    setenv("PDP1_DISPLAY_PORT", name, 1);
    t33_putc('A');
    check(clientOpen(&client, port), "the first character opens the port in PDP1_DISPLAY_PORT");
    pdp1_display_wait(2000);

    // Both lines cross the center of the screen.
    t33_format(T33_SIZE(1));
    t33_at(-20, 100, 0);
    t33_puts("AFL");
    expectChar('A', 492, 612, 3, 4);
    expectChar('F', 507, 612, 3, 4);
    expectChar('L', 522, 612, 3, 4);
    checkArrived("t33_puts with no gaps");

    t33_format(T33_SIZE(1) | T33_AUTOSPACE);
    t33_at(-20, 100, 0);
    t33_puts("AFL");
    expectChar('A', 492, 612, 3, 4);
    expectChar('F', 512, 612, 3, 4);
    expectChar('L', 532, 612, 3, 4);
    checkArrived("and with them");

    t33_at(200, -100, 0);
    t33_putc('A');
    t33_space();
    t33_putc('F');
    t33_format(T33_SIZE(1));
    t33_space();
    t33_putc('L');
    expectChar('A', 712, 412, 3, 4);
    expectChar('F', 752, 412, 3, 4);
    expectChar('L', 787, 412, 3, 4);
    checkArrived("t33_space, with a gap and without");

    t33_at(200, -100, 0);
    t33_putc('A');
    __dpy(-50, 60, 6);
    t33_putc('F');
    expectChar('A', 712, 412, 3, 4);
    expected.words[expected.count++] = (462 | (572 << 10) | (6 << 20));
    expectChar('F', 462, 572, 3, 6);
    checkArrived("a __dpy moves the next character and sets its level");

    for( i = 0; i < 3; ++i )
    {
        t33_at(0, 0, levels[i][0]);
        t33_putc('A');
        expectChar('A', CENTER, CENTER, 3, levels[i][1]);
    }
    checkArrived("t33_at's levels 0, 3 and 4");

    t33_at(0, 0, 0);
    check(!t33_putc('\n') && !t33_putc(037) && !t33_putc(0200) && !t33_putc(-1) && !t33_puts("\t\303\251") &&
        !t33_puts(""), "a character with no glyph is no hit");
    t33_putc('A');
    expectChar('A', CENTER, CENTER, 3, 4);
    checkArrived("and neither draws nor moves");

    targetCross(-100, 50, 3);
    clientCount(&client, (seen + 1));
    usleep(SETTLE_US);
    cross = (clientCount(&client, 0) > seen);
    low[0] = low[1] = 1023;
    high[0] = high[1] = 0;
    for( i = seen; i < clientCount(&client, 0); ++i )
    {
        place[0] = WORD_X(client.words[i]);
        place[1] = WORD_Y(client.words[i]);
        cross = cross && ((place[0] == 412) || (place[1] == 562));
        low[0] = (place[0] < low[0])?place[0]:low[0];
        high[0] = (place[0] > high[0])?place[0]:high[0];
        low[1] = (place[1] < low[1])?place[1]:low[1];
        high[1] = (place[1] > high[1])?place[1]:high[1];
    }
    printf("    the cross is %d to %d by %d to %d\n", low[0], high[0], low[1], high[1]);
    check(cross && (low[0] < 400) && (high[0] > 424) && (low[1] < 550) && (high[1] > 574),
        "targetCross draws a cross centered on its place");
}

// H12. The time a line of text takes.
static void
testTextPace(int port)
{
static const char line[] = "The quick brown fox, 0123456789.";
double lineTime;
double wanted;
double start;
double took;
int i;
int j;
int column;
int row;

    connectClient(port);
    lineTime = 0;
    for( i = 0; line[i]; ++i )
    {
        for( column = 0; column < COLUMNS; ++column )
        {
            for( row = 0; row < ROWS; ++row )
            {
                lineTime += (symbols[line[i] - ' '].dot[column][row])?5e-6:2e-6;
            }
        }
        lineTime += 12e-6;              // six cycles at size 2
    }

    t33_format(T33_SIZE(2) | T33_AUTOSPACE);
    wanted = 0;
    start = seconds();
    for( j = 0; wanted < 10.0; ++j )
    {
        t33_at(-500, 0, 0);
        t33_puts(line);
        wanted += lineTime;
    }
    took = seconds() - start;
    printf("    %d lines in %.3f s, %.3f s on the PDP-1\n", j, took, wanted);
    check((took > (wanted * 0.98)) && (took < (wanted * 1.02)), "the time of its dots to 2%");
}

// H13. The pen on characters. The control keeps the pen lifted.
static void
testTextPen(int port, bool control)
{
    connectClient(port);
    pen_aperture(PEN_APERTURE050);
    t33_format(T33_SIZE(3) | T33_AUTOSPACE);     // 32 units a character

    clientPen(&client, 132, -100, control);
    t33_at(100, -100, 0);
    check(t33_putc('A') == 1, "the pen at the next character's corner is a hit");
    t33_at(132, -100, 0);
    check(t33_putc('A') == 0, "at the character's left corner it is not");
    t33_at(100, -100, 0);
    check(t33_glyph((symbols['A' - ' '].left | T33_SUBSCRIPT), symbols['A' - ' '].right) == 1,
        "a subscript is seen at the same place");
    t33_at(68, -100, 0);
    check(t33_puts("ABC") == 1, "t33_puts gives a hit on its second character");
    t33_at(132, -100, 0);
    check(t33_puts("ABC") == 0, "and none past the pen");
    t33_at(68, -60, 0);
    check(t33_puts("ABC") == 0, "nor above it");
}

// H16. A sample program, run as it is. The control keeps the pen lifted.
static void
testSample(int port, const char *sampleP, bool control)
{
pid_t child;
char name[16];
int i;
int j;
int count;
bool reset;
bool cross;
const char *textP;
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
    usleep(100000);
    clientPen(&client, 200, -300, control);
    usleep(1000000);
    kill(child, SIGKILL);
    waitpid(child, NULL, 0);

    // "Reset" at -500, -450, size 1 with no gaps, as targetCross leaves the format.
    textP = "Reset";
    for( i = 0; textP[i]; ++i )
    {
        expectChar(textP[i], (12 + (15 * i)), 62, 3, 6);
    }

    reset = false;
    cross = false;
    count = clientCount(&client, 0);
    for( i = 0; i < count; ++i )
    {
        for( j = 0; !reset && (j < expected.count) && ((i + j) < count) &&
            ((client.words[i + j] & 037777777) == expected.words[j]); ++j )
        {
        }
        reset = reset || (j == expected.count);
        cross = cross || ((abs(WORD_X(client.words[i]) - 712) < 11) && (abs(WORD_Y(client.words[i]) - 212) < 11) &&
            (WORD_LEVEL(client.words[i]) == 7));
    }
    printf("    %d points\n", count);
    check(count > 1000, "it draws");
    check(reset, "it finds the pen, and then draws Reset");
    check(cross, "with the cross at the pen");
}

int
main(int argc, char **argv)
{
const char *testP;
int port;
bool control;

    if( argc < 3 )
    {
        fprintf(stderr, "usage: testType33 test port [control]\n       testType33 H16 port sample [control]\n");
        return(2);
    }

    setvbuf(stdout, NULL, _IONBF, 0);   // H16 forks
    testP = argv[1];
    port = atoi(argv[2]);
    control = !strcmp(argv[argc - 1], "control");
    readTable();
    if( !strcmp(testP, "H10") )
    {
        testGlyphs(port, control);
    }
    else if( !strcmp(testP, "H11") )
    {
        testPlaces(port);
    }
    else if( !strcmp(testP, "H12") )
    {
        testTextPace(port);
    }
    else if( !strcmp(testP, "H13") )
    {
        testTextPen(port, control);
    }
    else if( !strcmp(testP, "H16") && (argc > 3) )
    {
        testSample(port, argv[3], control);
    }
    else
    {
        fprintf(stderr, "no test %s\n", testP);
        return(2);
    }

    return( (failures)?1:0 );
}
