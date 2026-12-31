/*
 * BetterRotate - an improved version of the original rotate program.
 * This uses the Type 340 display to allow picking a set of games from the drum,
 * then rotating through them.
 *
 * This version lives wholly in bank HOMEBAANK, 1, and runs the programs in bank 0.
 * It's also an example of using sbs breaks in C.
 *
*/
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <time.h>
#include <pdp1/type340.h>
#include <pdp1/lightpen.h>
#include <pdp1/sbs.h>

#define HOMEBANK 1          // This is where the selection code runs

#pragma device(drum)
#pragma console(none)       // no console code is linked
#pragma homebank(1)         // must match HOMEBANK
#pragma interrupt(tick)

#define TEXT_SCALE 1        // Scale used for text, lines are always scale 0
#define INTENSITY 4         // Intensity used for everything unless selected
#define SELECTED 6          // Selected items
#define TOP_X 50            // Position of the first row of text
#define TOP_Y 1000
#define LIST_Y 970          // Where the drum listing goes
#define LIST_SPACING 10     // Extra spacing between lines
#define CMD_Y 25            // The 2 command positions
#define GO_X 300
#define CLEAR_X 400         // Must be greater than GO_X

#define PENDELAY 100        // At least this many ms must elapse with no pen hit before the next will be seen
#define COUNTDOWN 5         // We count down from this before starting the first selected program

#define MAX_TRACKS 32        // The total number of tracks on the drum

#define DRUM_ADDR 07751     // Address on the drum of the file descriptor block
#define LABELSIZE 17        // 17 decimal words, packed ascii, 34 characters, of program name
#define INITIALIZED 0707070 // this is a program track, the value of the markers

#define TRACKSIZE 4096

#define DL_SIZE 500         // max display words in the dynamic display list
#define LINE_TO_Y(line) (LIST_Y - (((T340_CHAR_VSIZE * (1 << TEXT_SCALE)) + LIST_SPACING) * line))
#define WORD_AT(a) (*(unsigned *)(a))

// What is on the drum for each track directory, starting at 07751 on the track.
// This has to match what drumupdater writes.
typedef struct {
    unsigned int label[LABELSIZE];
    unsigned int empty;
    unsigned int startAddr;
    unsigned int hasLabel;
    unsigned int marker1;       // this indicates a valid entry, 3 words all the same
    unsigned int marker2;
    unsigned int marker3;
    } DirEnt, *DirEntP;

// What we keep in memory from the drum directories.
// The labels are read again when they are drawn, since there is no room for them here.
typedef struct {
    unsigned char selected;
    unsigned char track;
    } Item, *ItemP;

int dlLen;                  // number of words in the dynamic display list
int numItems;               // number of track entries in the item list
int nextItem;               // next program in list to execute
int selections;             // how many in the list are selected
int drumFd;
int schedAddr;              // will be the address of the scheduler routine

DirEnt dirEnt;              // directory buffer for drum reads
Item items[MAX_TRACKS];     // the list of programs to execute

// The static display list, initialized with the fixed text.
int display[] = {
     T340_SCALE(TEXT_SCALE) | T340_CHARSETS(2) | T340_LPOFF | T340_INTENSITY(INTENSITY) | T340_NEXT(T340_POINT),
     T340_Y(TOP_Y) | T340_NEXT(T340_POINT),
     T340_X(TOP_X) | T340_NEXT(T340_CHARACTER),
     __type340("Select the items you want with the lightpen."),
     T340_LPON | T340_NEXT(T340_POINT),
     T340_Y(CMD_Y) | T340_NEXT(T340_POINT),
     T340_X(GO_X) | T340_NEXT(T340_CHARACTER),
     __type340("GO"),
     T340_LPON | T340_NEXT(T340_POINT),
     T340_Y(CMD_Y) | T340_NEXT(T340_POINT),
     T340_X(CLEAR_X) | T340_NEXT(T340_CHARACTER),
     __type340("Clear"),
    T340_LPOFF | T340_NEXT(T340_SUBROUTINE),
    T340_JUMP                   // this has to be set to the address of the dynamic list at startup
    };

// The dynamic display list, a T340 jump is made to it.
int dynamicDisplay[DL_SIZE];

int selectedOne(int y);
void resetDisplay(void);
void addDisplay(int);
void endDisplay(void);
void schedule(void);

// The clock interrupt routine.
// It jumps to the schedule() routine.
// resets interrupts, and runs it.
void
tick(void)
{
    WORD_AT(1) = 0200000 | schedAddr;
}

int
main(void)
{
int i, j;
int nameLen;
int px, py;
int go;
clock_t penDelay;
ItemP itemP;
int txtBuf[LABELSIZE * 2];

    if( !drumFd && ((drumFd = open("drum", O_RDONLY)) < 0) )
    {
        exit(1);
    }

    // Read the drum id info at the end of each track
    for( numItems = i = 0; i < MAX_TRACKS; ++i )
    {
        lseek(drumFd, ((i * TRACKSIZE) + DRUM_ADDR) * sizeof(int), SEEK_SET);
        if( read(drumFd, &dirEnt, sizeof(dirEnt)) != sizeof(dirEnt) )
        {
            break;          // nothing to read
        }

        if( (dirEnt.marker1 == INITIALIZED) && dirEnt.hasLabel )
        {
            itemP = &items[numItems++];
            itemP->track = (unsigned char)i;
            itemP->selected = 0;
        }
    }

    schedAddr = (int)&schedule;         // because an interrupt handler can't take the address of a function

    // Fix up the jump addresses at the end of the lists that need it.
    display[(sizeof(display) / sizeof(int)) - 1] = T340_JUMP | T340_NEXT(T340_PARAMETER) | (int)dynamicDisplay;

    penDelay = 0;
    nextItem = 0;

    for( go = 0; !go; )
    {
        // Build the list of programs
        resetDisplay();

        for( i = 0; i < numItems; ++i )
        {
            itemP = &items[i];

            addDisplay(T340_SCALE(TEXT_SCALE) |
                T340_INTENSITY((itemP->selected)?SELECTED:INTENSITY) |
                T340_LPON | T340_NEXT(T340_POINT));
            addDisplay(T340_Y(LINE_TO_Y(i)) | T340_NEXT(T340_POINT));
            addDisplay( T340_X(TOP_X) | T340_NEXT(T340_CHARACTER));

            lseek(drumFd, ((itemP->track * TRACKSIZE) + DRUM_ADDR) * sizeof(int), SEEK_SET);
            read(drumFd, &dirEnt, sizeof(dirEnt));
            nameLen = t340_text(txtBuf, (char *)dirEnt.label);
            for( j = 0; j < nameLen; ++j )
            {
                addDisplay(txtBuf[j]);
            }

            addDisplay(T340_LPOFF | T340_NEXT(T340_PARAMETER));
        }

        endDisplay();

        t340_start(display);

        while( 1 )
        {
            if( t340_pen(&px, &py) )
            {
                if( clock() < penDelay )
                {
                    penDelay = clock() + (PENDELAY * (CLOCKS_PER_SEC / 1000));
                    t340_resume();          // pen has to be off a mark before we will recognize it
                    continue;
                }

                penDelay = clock() + (PENDELAY * (CLOCKS_PER_SEC / 1000));

                if( selectedOne(py) )
                {
                    break;
                }

                if( (py >= CMD_Y) && (py <= (CMD_Y + T340_CHAR_VSIZE)) )
                {
                    if( px >= (CLEAR_X - T340_CHAR_HSIZE) )
                    {
                        for( i = 0; i < numItems; )
                        {
                            items[i++].selected = 0;
                        }
                        selections = 0;
                        break;
                    }
                    else
                    {
                        if( selections )
                        {
                            nextItem = 0;
                            go = 1;
                            break;
                        }
                    }
                }

                t340_resume();
            }
        }
    }

    // Selection is complete.
    // Set up the interrupt clock, the interrupt will come to schedule(), 
    // Each interrupt loads the next program in the list and starts it at its start address,
    // looping back to the beginning of the list.
    // Call schedule now, it will not return.
    schedule();

    // Will never get here
    return(0);
}

int
selectedOne(int y)
{
int i, yPos;

    for( i = 0; i < numItems; ++i )
    {
        yPos = LINE_TO_Y(i);
        if( (y >= yPos) && (y <= (yPos + T340_CHAR_VSIZE)) )
        {
            if( !items[i].selected )
            {
                items[i].selected = 1;
                ++selections;
            }

            return(1);
        }
    }

    return(0);
}

// Close the dynamic list with a jump back to the beginning of the static list.
void
endDisplay(void)
{
    addDisplay(T340_NEXT(T340_SUBROUTINE));
    addDisplay(T340_JUMP | T340_NEXT(T340_PARAMETER) | (int)display);
}

// Adds a word to the display list
void
addDisplay(int w)
{
    if( dlLen < DL_SIZE )
    {
        dynamicDisplay[dlLen++] = w;
    }
}

// Resets the display list pointer to the beginning of the dynamic area.
void
resetDisplay(void)
{
    dlLen = 0;
}

// The interrupt handler and program dispatcher.
void
schedule(void)
{
    // The load replaces the entire bank, so no breaks and no display until it is done
    sbs_off();
    t340_stop();

    // Find the next selected item
    while( (nextItem >= numItems) || !items[nextItem].selected )
    {
        if( ++nextItem >= numItems )
        {
            nextItem = 0;
        }
    }

    // Read the entire track into the program bank.
    // Offsets and counts are in chars.
    lseek(drumFd, ((long)items[nextItem].track * TRACKSIZE * sizeof(int)), SEEK_SET);
    // The (unsigned *) is needed, since an int cast directly to void * is taken as a char address
    read(drumFd, 0, (TRACKSIZE * sizeof(int)));
    ++nextItem;

    // The programs need extend mode off which only code in their bank can do.
    // These two words are a tiny bit of code to handle that, written over where the label was.
    // Extend mode is turned off the a jump made to the start address in 07773.
    WORD_AT(07755) = 0720074;    // lem
    WORD_AT(07756) = 0617773;    // jmp i 7773

    // Start the clock and the program
    sbs_clear();
    sbs_on();
    __asm("law 3000; iot 2032 // BBN clock, one minute break\n"
          "jmp i [7755]");
}
