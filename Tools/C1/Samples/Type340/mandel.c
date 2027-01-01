/*
 * Mandel, a Mandelbrot set explorer for the Type 340 display.
 *
 * The entire set is drawn first, coarse and then it iterates becoming finer.
 * The brightness of a point shows how fast it escaped.
 * The light pen makes the selected point the new center and doubles the
 * scale, up to 256 times.
 * OUT returns to the view before it and HOME to the initial set.
 *
 * The image is 120 by 120 points 8 screen units apart.
 * It is drawn by eight display lists of 15 rows.
 * A ninth list draws the bottom menu line.
 * The points around the image are not drawn.
 * That shortens the frame so the image flickers less, but of course the pen has no
 * effect there, it needs to 'see' a visible point.
 * Each list ends with a halt and an interrupt, then the break handler starts
 * the next one.
 * The main program only computes.
 * A list is never changed while the 340 could be reading it.
 * It is built again in a spare buffer which then takes its place.
 *
 * It uses banks 0, 1, and 3 to 15, and no console.
 *
 * Hiustory lesson - this display is actually more accurate than the pretty ones you see today.
 * Mandelbrot's real algorithm was discrete, not a uniform, continuous function.
 * It had dots, just like this.
 *
 * 31-Dec-2026 wje - initial version
 */
#include <pdp1/type340.h>
#include <pdp1/lightpen.h>
#include <pdp1/sbs.h>

#pragma console(none)
#pragma interrupt(displayBreak)

#define N 120               // points on a side
#define HALF (N / 2)
#define PITCH 8             // screen units between points, one step at scale 3
#define LEFT 36             // the first point's location on the screen
#define BOTTOM 64
#define APERTURE PEN_APERTURE150

#define ROWS 15             // rows in one display list
#define PARTS (N / ROWS)    // display lists for the image
#define LABELS PARTS        // the bottom line's list, after them
#define LISTS (PARTS + 1)
#define BUFFERS (PARTS + 1) // the image's and the spare

// At most three words reach a row, and no run takes more than two words for
// each of its points.
// A halt ends the list.
#define LISTWORDS ((ROWS * (3 + (2 * N))) + 1)

// A coordinate has 15 fraction bits, so a word holds values under 4.
// The step is halved exactly at every zoom.
#define STEP0 768           // between points in the first view
#define MAXZOOM 8
#define HOMEX (-19661)      // -0.6
#define HOMEY 0

// A cell is a point's count, 0 to LIMIT, with its level in the SHADE bits.
// GUESS marks a count taken from the neighbors.
// It is good for this view only, a zoom makes it again.
// FILL is set with it when the count only fills the image until the
// point's own is found.
#define LIMIT 128
#define COUNTBITS 0377
#define GUESS 0400
#define SHADESHIFT 9
#define SHADE 017000
#define DARK 010000         // in place of a level, the point is not drawn
#define FILL 020000
#define UNKNOWN (FILL | GUESS | COUNTBITS)  // drawn as the set is
#define SAMEBITS (SHADE | COUNTBITS)

// The box around the set's main cardioid and the bulb on its left, which meet
// at XSPLIT.
#define ONE 32768
#define XLOW (-40960)       // -1.25
#define XSPLIT (-24576)     // -0.75
#define XHIGH 12288         // 0.375
#define YHIGH 21299         // 0.65
#define BULB 2048           // the bulb's radius squared, 1/16
#define CARDIOID 2          // the shift that divides by 4

// A point that escapes within DARKCOUNT passes is not drawn.
#define DARKCOUNT 3

#define FIRSTPASS 8         // points between those of the first pass
#define QUARTER (N / 4)     // rows in one array of cells

#define REARM 3             // frames without a hit before the next touch

#define LEVELWORD(mode) (T340_INTENSITY(0) | T340_NEXT(mode))
#define FIRSTROW (T340_SCALE(3) | T340_LPON | T340_NEXT(T340_POINT))
#define NEXTPLACE T340_NEXT(T340_POINT)

// The column a step before a cell, the way its row is drawn.
// cellsLeft is the number of points from it to the end of the row, negated.
#define BEFORE(cellsLeft, direction) \
    (((direction) == T340_LEFT)?-(cellsLeft):((cellsLeft) + (N - 1)))

// The longest unlit vector, in steps.
// Past it a point is faster.
#define NEARBY 15

// A run of up to SHORTRUN points is one increment word.
// A step that does not move lights nothing.
#define SHORTRUN 4
#define SHORTRUNS(step) { \
    0, \
    T340_VISIBLE | T340_END | T340_SET1(step), \
    T340_VISIBLE | T340_END | T340_SET1(step) | T340_SET2(step), \
    T340_VISIBLE | T340_END | T340_SET1(step) | T340_SET2(step) | T340_SET3(step), \
    T340_VISIBLE | T340_END | T340_SET1(step) | T340_SET2(step) | T340_SET3(step) | T340_SET4(step) \
    }

// A vector runs counts steps of the 340's rate multiplier, a power of 2 over
// its length and at least 8.
// Its time in microseconds with its fetch.
#define VECTORTIME(counts) ((((counts) / 2) * 3) + 4)
#define SHORTVECTOR 7       // the longest of the fastest vectors

// The bottom line's location.
#define TEXTY 22
#define BOXY 14
#define BOXHEIGHT 15        // in steps of 2 units, as the widths are
#define OUTX 840
#define OUTWIDTH 27
#define HOMEBOXX 920
#define HOMEWIDTH 34
#define BUTTONSPLIT 907     // OUT is left of this
#define TEXTMARGIN 8
#define ZOOMTEXT 3          // the word where the magnification's text starts

#define BUTTONTEXT(x) \
    T340_SCALE(1) | T340_INTENSITY(5) | T340_LPON | T340_NEXT(T340_POINT), \
    T340_Y(TEXTY) | T340_NEXT(T340_POINT), \
    T340_X((x) + TEXTMARGIN) | T340_NEXT(T340_CHARACTER)

#define BUTTONBOX(x, width) \
    T340_NEXT(T340_POINT), \
    T340_Y(BOXY) | T340_NEXT(T340_POINT), \
    T340_X(x) | T340_NEXT(T340_VECTOR), \
    T340_DELTAX(width) | T340_RIGHT | T340_VISIBLE, \
    T340_DELTAY(BOXHEIGHT) | T340_UP | T340_VISIBLE, \
    T340_DELTAX(width) | T340_LEFT | T340_VISIBLE, \
    T340_DELTAY(BOXHEIGHT) | T340_DOWN | T340_VISIBLE | T340_END

// Each array is in a bank to itself, since none of them may cross one.
#pragma bank(3)
static int list0[LISTWORDS];
#pragma bank(4)
static int list1[LISTWORDS];
#pragma bank(5)
static int list2[LISTWORDS];
#pragma bank(6)
static int list3[LISTWORDS];
#pragma bank(7)
static int list4[LISTWORDS];
#pragma bank(8)
static int list5[LISTWORDS];
#pragma bank(9)
static int list6[LISTWORDS];
#pragma bank(10)
static int list7[LISTWORDS];
#pragma bank(11)
static int list8[LISTWORDS];
#pragma bank(12)
static int cells0[QUARTER * N];
#pragma bank(13)
static int cells1[QUARTER * N];
#pragma bank(14)
static int cells2[QUARTER * N];
#pragma bank(15)
static int cells3[QUARTER * N];
#pragma bank(auto)

static int *const buffers[BUFFERS] = {
    list0, list1, list2, list3, list4, list5, list6, list7, list8
    };
static int *const quarters[4] = { cells0, cells1, cells2, cells3 };

static const int rightRuns[SHORTRUN + 1] = SHORTRUNS(T340_INCRIGHT);
static const int leftRuns[SHORTRUN + 1] = SHORTRUNS(T340_INCLEFT);
static int firstPart[N + 1];            // the first vector of a run of n points

static int *rowP[N];        // each row of cells
static int cellOf[LIMIT + 1];           // a count's cell

// The views from the first to the present one, which is viewX[zoom].
static int viewX[MAXZOOM + 1];
static int viewY[MAXZOOM + 1];
static int zoom;
static int step;            // between points

// Every second point of every second row always has a cell to draw.
// The points between are found only by the last pass, and are stale until
// it has reached them.
static int listsDone;       // the lists before this one have no stale points

static int dirty[PARTS];    // set for a list whose rows have changed
static int *spareP;         // the buffer no list uses

// Shared with the break handler.
static int *volatile listP[LISTS];      // the lists of one frame, in order
static int *volatile runningP;          // the list the 340 is in
static volatile int touched;            // a touch is waiting, the next three words
static volatile int touchX;
static volatile int touchY;
static volatile int touchList;

// The break handler's.
static int running;         // runningP's place in listP
static int sawHit;          // a hit in this frame
static int quiet;           // frames since the last with a hit

// The magnification is written over the zeros.
// Its text always has the same length, so it can change while it is drawn.
static int labels[] = {
    T340_SCALE(1) | T340_INTENSITY(5) | T340_LPOFF | T340_NEXT(T340_POINT),
    T340_Y(TEXTY) | T340_NEXT(T340_POINT),
    T340_X(LEFT) | T340_NEXT(T340_CHARACTER),
    0, 0, 0, 0,
    BUTTONTEXT(OUTX),
    __type340("OUT"),
    BUTTONBOX(OUTX, OUTWIDTH),
    BUTTONTEXT(HOMEBOXX),
    __type340("HOME"),
    BUTTONBOX(HOMEBOXX, HOMEWIDTH),
    T340_HALT | T340_INTERRUPT
    };

void displayBreak(void);
static void setUp(void);
static void setParts(void);
static int inBody(int cx, int cy);
static int iterate(int cx, int cy);
static void clearCells(void);
static void expandCells(int i, int j);
static void expandRow(int from, int column, int to);
static int *putVectors(int *outP, int shade, int points, int direction, int moveWord);
static int *copyRow(int *fromP, int *outP);
static void drawList(int list, int block);
static void drawLabels(void);
static void showView(void);
static void fillBlock(int i, int j, int size, int cell);
static int fillRow(int j, int pass);
static int lastRow(int j);
static int fillView(void);
static int takeTouch(void);

int
main(void)
{
    setUp();
    showView();
    running = 0;
    runningP = listP[0];
    t340_start(runningP);

    // Channel 0 alone, when the 16-channel break system was left on.
    __asm("cac; asc");
    sbs_on();

    for(;;)
    {
        if( fillView() )
        {
            while( !touched || !takeTouch() )
            {
            }
        }
        showView();
    }
}

// Services the 340.
// It starts the next list when one ends, and posts a new touch of the pen.
// Notes:
// - There is no signal for the pen leaving the screen.
//   A held pen hits in every frame, so a touch is new only after REARM
//   frames without a hit.
// - A resume leaves the pen off until the next list turns it on.
void
displayBreak(void)
{
int flags;
int x, y;

    flags = t340_flags();
    if( flags & T340_PENHIT )
    {
        t340_pen(&x, &y);
        if( quiet == REARM )
        {
            touchX = x;
            touchY = y;
            touchList = running;
            touched = 1;
        }
        sawHit = 1;
        quiet = 0;
        t340_resume();
    }
    else if( flags )
    {
        if( ++running == LISTS )
        {
            running = 0;
            if( sawHit )
            {
                sawHit = 0;
                quiet = 0;
            }
            else if( quiet != REARM )
            {
                ++quiet;
            }
        }
        runningP = listP[running];
        t340_start(runningP);
    }
}

// Sets every variable, so the program can be started again without a load.
static void
setUp(void)
{
int i;
int list;

    for(i = 0; i < N; ++i)
    {
        rowP[i] = (quarters[i / QUARTER] + ((i % QUARTER) * N));
    }

    for(i = 0; i < LIMIT; ++i)
    {
        cellOf[i] = (i | ((i <= DARKCOUNT)?DARK:((1 + (i % 7)) << SHADESHIFT)));
    }
    cellOf[LIMIT] = LIMIT;

    for(list = 0; list < PARTS; ++list)
    {
        listP[list] = buffers[list];
        dirty[list] = 0;
    }
    listP[LABELS] = labels;
    spareP = buffers[PARTS];
    runningP = 0;
    setParts();

    touched = 0;
    sawHit = 0;
    quiet = 0;

    zoom = 0;
    step = STEP0;
    viewX[0] = HOMEX;
    viewY[0] = HOMEY;
    clearCells();
}

// Finds how each length of run is drawn in the least time by vectors.
// Notes:
// - A run just over 7, 15, 31 or 63 points is faster as two or more vectors.
//   Each but the last is one of those lengths, the longest for its time.
static void
setParts(void)
{
static int runTime[N + 1];
int points;
int counts;
int part;
int time;

    for(points = 1; points <= N; ++points)
    {
        for(counts = (SHORTVECTOR + 1); counts <= points; counts += counts)
        {
        }
        firstPart[points] = points;
        runTime[points] = VECTORTIME(counts);
        for(part = SHORTVECTOR; part < points; part += (part + 1))
        {
            time = (VECTORTIME(part + 1) + runTime[points - part]);
            if( time < runTime[points] )
            {
                firstPart[points] = part;
                runTime[points] = time;
            }
        }
    }
}

// Returns 1 when a point is in the main cardioid or the bulb on its left, so
// it never escapes, and 0 when only its passes can tell.
// Notes:
// - The bulb is a circle around -1.
//   With p = cx - 1/4 and q = p * p + cy * cy, the cardioid is where
//   q * (q + p) is under cy * cy / 4.
// - In the box no sum or product here overflows.
// - q * (q + p) can be a minus zero, which C compares as zero.
static int
inBody(int cx, int cy)
{
int p, q;
int yy;

    if( (cx < XLOW) || (cx > XHIGH) || (cy > YHIGH) || (cy < -YHIGH) )
    {
        return(0);
    }

    if( cx < XSPLIT )
    {
        p = (cx + ONE);
        __asm("lac %cy\n"
              "mul %cy\n"
              "scl 2s\n"
              "dac %q\n"
              "lac %p\n"
              "mul %p\n"
              "scl 2s\n"
              "add %q\n"
              "dac %q");
        return(q < BULB);
    }

    p = (cx - (ONE / 4));
    __asm("lac %cy\n"
          "mul %cy\n"
          "scl 2s\n"
          "dac %yy\n"
          "lac %p\n"
          "mul %p\n"
          "scl 2s\n"
          "add %yy\n"
          "dac %q\n"
          "add %p\n"
          "mul %q\n"
          "scl 2s\n"
          "dac %q");
    return(q < (yy >> CARDIOID));
}

// Returns how many passes of z = z * z + c leave |z| under 2, at most LIMIT.
// Notes:
// - A product of two words with 15 fraction bits, shifted left 2 in
//   AC and IO, has 15 again.
//   Shifted 3 it is doubled as well.
// - Overflow is 4 or more, so the sum of the squares tests |z| by itself.
//   Adding x and y to themselves tests each for 2, past which its square
//   would not fit.
//   The flag stays set, so one szo tests all of them and clears it.
// - After an exit the sum of the squares is made again, to tell whether z
//   had escaped already or does in the pass just made.
static int
iterate(int cx, int cy)
{
int n;
int x, y;
int xx, yy;

    if( inBody(cx, cy) )
    {
        return(LIMIT);
    }
    __asm("law i 0200\n"
          "dac %n\n"
          "dzm %xx\n"
          "dzm %yy\n"
          "cla\n"
          "jmp first                // the first pass is of z = 0\n"
          "again, lac %x\n"
          "mul %x\n"
          "scl 2s\n"
          "dac %xx\n"
          "lac %y\n"
          "mul %y\n"
          "scl 2s\n"
          "dac %yy\n"
          "add %xx\n"
          "lac %x\n"
          "mul %y\n"
          "scl 3s\n"
          "first, add %cy\n"
          "dac %y\n"
          "add %y\n"
          "lac %xx\n"
          "sub %yy\n"
          "add %cx\n"
          "dac %x\n"
          "add %x\n"
          "szo\n"
          "jmp gone\n"
          "isp %n\n"
          "jmp again\n"
          "jmp counted              // n is 0\n"
          "gone, lac %xx\n"
          "add %yy\n"
          "szo\n"
          "jmp counted\n"
          "idx %n\n"
          "counted, lac %n\n"
          "add [0200]\n"
          "dac %n");
    return(n);
}

// Makes every point unknown, for a view that is all to be computed.
static void
clearCells(void)
{
int row;
int count;
int *cellP;

    for(row = 0; row < N; row += 2)
    {
        cellP = rowP[row];
        for(count = HALF; count; --count)
        {
            *cellP = UNKNOWN;
            cellP += 2;
        }
    }
    listsDone = 0;
}

// Spreads the cells around point i, j over the whole grid, each to every
// second point of every second row.
// A point from outside the old grid becomes unknown.
// Notes:
// - Old row j - HALF / 2 + n goes to new row 2n.
//   The two are in the same place at n = j - HALF / 2.
//   Working toward that row from both ends never overwrites a row still to
//   be read.
static void
expandCells(int i, int j)
{
int n;
int split;

    split = (j - (HALF / 2));
    for(n = (HALF - 1); (n >= 0) && (n >= split); --n)
    {
        expandRow((split + n), (i - (HALF / 2)), (2 * n));
    }
    for(n = 0; (n < HALF) && (n < split); ++n)
    {
        expandRow((split + n), (i - (HALF / 2)), (2 * n));
    }
    listsDone = 0;
}

// Spreads HALF cells of row from, starting at column, over row to.
// Both the row and the column may be outside the grid.
// Notes:
// - A stale point is given the cell to its left or below, as a filler.
static void
expandRow(int from, int column, int to)
{
static int line[N];
int skip;                   // points before the grid's first
int count;                  // points in the grid
int left;
int stale;
int mark;
int cell;
int *fromP;
int *outP;

    skip = 0;
    count = 0;
    if( (from >= 0) && (from < N) )
    {
        if( column < 0 )
        {
            skip = -column;
        }
        count = (HALF - skip);
        if( (column + HALF) > N )
        {
            count = (N - column);
        }
    }

    fromP = line;
    stale = 0;
    mark = 0;
    if( count )
    {
        stale = ((from / ROWS) >= listsDone);
        if( stale && (from % 2) )
        {
            --from;
            mark = (FILL | GUESS);
        }
        fromP = rowP[from];
        if( from == to )
        {
            // The row is spread over itself, so it is moved out of the way.
            outP = line;
            for(left = N; left; --left)
            {
                *outP = *fromP;
                ++outP;
                ++fromP;
            }
            fromP = line;
        }
    }

    outP = rowP[to];
    if( count != HALF )
    {
        for(left = HALF; left; --left)
        {
            *outP = UNKNOWN;
            outP += 2;
        }
        outP = (rowP[to] + (2 * skip));
    }

    if( count == 0 )
    {
        return;
    }
    fromP += (column + skip);
    if( !stale )
    {
        left = -count;
        do
        {
            *outP = *fromP;
            ++fromP;
            ++outP;
            ++outP;
        }
        while( ++left );
        return;
    }

    if( (column + skip) & 1 )
    {
        *outP = (*(fromP - 1) | FILL | GUESS);
        outP += 2;
        ++fromP;
        --count;
    }
    left = -(count / 2);
    if( left )
    {
        do
        {
            cell = (*fromP | mark);
            *outP = cell;
            ++outP;
            ++outP;
            *outP = (cell | FILL | GUESS);
            ++outP;
            ++outP;
            ++fromP;
            ++fromP;
        }
        while( ++left );
    }
    if( count & 1 )
    {
        *outP = (*fromP | mark);
    }
}

// Writes the words that draw one run of points of one level by vectors at outP.
// The run goes left or right by direction, and a moveWord that is not 0 is an
// unlit vector to make before it.
// Returns the location after its last word.
static int *
putVectors(int *outP, int shade, int points, int direction, int moveWord)
{
int part;
int runWord;

    *outP++ = (LEVELWORD(T340_VECTOR) | (shade >> SHADESHIFT));
    if( moveWord )
    {
        *outP++ = moveWord;
    }
    runWord = (direction | T340_VISIBLE);
    part = firstPart[points];
    while( part != points )
    {
        *outP++ = (runWord | part);
        points -= part;
        part = firstPart[points];
    }
    *outP++ = (runWord | T340_END | points);
    return(outP);
}

// Copies the words of a row, fromP to outP, for the row above it.
// Returns the location after the last one.
static int *
copyRow(int *fromP, int *outP)
{
int left;
int *startP;

    startP = outP;
    left = (fromP - outP);
    if( left )
    {
        do
        {
            *outP = *fromP;
            ++outP;
            ++fromP;
        }
        while( ++left );
        startP[0] = NEXTPLACE;
        startP[1] += PITCH;
    }
    return(outP);
}

// Builds a list and puts it in the frame, with every block by block points
// drawn as the first of them.
// Notes:
// - The first dot of a vector is one step from its start, so a run starts one
//   step outside its first point.
// - The rows go right and left in turn, so a row starts near the end of the
//   one before.
// - A image in blocks is soon replaced, so it is made to be built fast.
//   Every row goes right from a point, and a row of the same cells as the one
//   before is a copy of it.
// - A list with nothing to draw is only its halt.
// - The old list becomes the spare only when the 340 has left it.
static void
drawList(int list, int block)
{
int row;
int endRow;
int source;                 // the row of cells a row is drawn from
int lastSource;
int left;
int runStart;               // left at the run's first cell
int stride;
int direction;
int shade;
int points;
int gap;                    // set when the beam is not at the run's start
int x;                      // a step before the run's first point
int beamX;                  // where the run before a gap ended
int beamRow;
int dx, dy;
int placeWord;
int moveWord;
int *outP;
int *rowStartP;             // the row's first word
int *cellP;
int *oldP;

    outP = spareP;
    rowStartP = outP;
    lastSource = -1;
    placeWord = FIRSTROW;
    beamX = 0;
    beamRow = -N;           // out of reach, so the first run is placed by a point
    direction = T340_RIGHT;
    row = (list * ROWS);
    endRow = (row + ROWS);
    for(; row < endRow; ++row)
    {
        source = (row - (row % block));
        if( block != 1 )
        {
            cellP = rowStartP;
            rowStartP = outP;
            if( source == lastSource )
            {
                outP = copyRow(cellP, outP);
                continue;
            }
            lastSource = source;
            beamRow = -N;
            direction = T340_RIGHT;
        }

        cellP = rowP[source];
        stride = block;
        if( direction == T340_LEFT )
        {
            cellP += (N - block);
            stride = -block;
        }

        gap = 1;
        left = -(N / block);
        do
        {
            shade = (*cellP & SHADE);
            runStart = left;
            do
            {
                cellP += stride;
            }
            while( ++left && ((*cellP & SHADE) == shade) );

            if( shade == DARK )
            {
                if( !gap )
                {
                    gap = 1;
                    beamX = BEFORE((runStart * block), direction);
                    beamRow = row;
                }
                continue;
            }

            moveWord = 0;
            if( gap )
            {
                gap = 0;
                x = BEFORE((runStart * block), direction);
                dy = (row - beamRow);
                dx = (x - beamX);
                moveWord = (T340_RIGHT | T340_UP);
                if( dx < 0 )
                {
                    dx = -dx;
                    moveWord = (T340_LEFT | T340_UP);
                }
                moveWord |= (T340_DELTAX(dx) | T340_DELTAY(dy));
                if( (dx > NEARBY) || (dy > NEARBY) )
                {
                    *outP++ = placeWord;
                    if( dy )
                    {
                        *outP++ = (T340_Y(BOTTOM + (row * PITCH)) | T340_NEXT(T340_POINT));
                    }
                    *outP++ = (T340_X(LEFT + (x * PITCH)) | T340_NEXT(T340_PARAMETER));
                    placeWord = NEXTPLACE;
                    moveWord = 0;
                }
            }

            points = ((left - runStart) * block);
            if( (points <= SHORTRUN) && !moveWord )
            {
                *outP = (LEVELWORD(T340_INCREMENT) | (shade >> SHADESHIFT));
                ++outP;
                *outP = ((direction == T340_LEFT)?leftRuns[points]:rightRuns[points]);
                ++outP;
            }
            else
            {
                outP = putVectors(outP, shade, points, direction, moveWord);
            }
        }
        while( left );

        if( !gap )
        {
            beamX = ((direction == T340_LEFT)?0:(N - 1));
            beamRow = row;
        }
        direction ^= T340_LEFT;
    }
    *outP = (T340_HALT | T340_INTERRUPT);

    oldP = listP[list];
    listP[list] = spareP;
    while( runningP == oldP )
    {
    }
    spareP = oldP;
}

// Writes the magnification on the bottom line, with LIMIT at the last zoom.
static void
drawLabels(void)
{
char text[11];
int scale;
int k;

    for(k = 0; k < 10; ++k)
    {
        text[k] = ' ';
    }
    text[10] = 0;
    text[0] = 'X';
    scale = (1 << zoom);
    k = 3;
    do
    {
        text[k--] = ('0' + (scale % 10));
        scale /= 10;
    }
    while( scale );
    if( zoom == MAXZOOM )
    {
        text[5] = 'L';
        text[6] = 'I';
        text[7] = 'M';
        text[8] = 'I';
        text[9] = 'T';
    }
    t340_text(&labels[ZOOMTEXT], text);
}

// Shows a view as it begins, with nothing computed yet.
// A lightpen hit on a part of the image that still showed the old view is dropped,
// since the location it was meant for has moved.
static void
showView(void)
{
int list;

    drawLabels();
    for(list = 0; list < PARTS; ++list)
    {
        dirty[list] = 0;
        drawList(list, 2);
        if( touched && (touchList >= list) && (touchList != LABELS) )
        {
            touched = 0;
        }
    }
}

// Makes the fillers in a block of size by size points from i, j copies of a
// cell.
static void
fillBlock(int i, int j, int size, int cell)
{
int x, y;
int *cellP;

    cell |= (FILL | GUESS);
    for(y = 0; y < size; y += 2)
    {
        cellP = (rowP[j + y] + i);
        for(x = 0; x < size; x += 2)
        {
            if( *cellP & FILL )
            {
                *cellP = cell;
            }
            cellP += 2;
        }
    }
}

// Finds row j's counts for one pass but the last, every pass points apart, and
// marks the lists they change.
// Returns 1 when the row is done, 0 when a touch has begun a new view.
// Notes:
// - A point whose four neighbors of the pass before agree takes their count.
// - A count computed in an earlier view is kept.
static int
fillRow(int j, int pass)
{
int i;
int span;                   // between points of the pass before
int stride;
int guess;                  // set when the neighbors can be used
int left, right;
int near;
int old;
int cell;
int changed;
int cx, cy;
int cxStride;
int *cellP;
int *lowP;                  // the neighbors' two rows
int *highP;

    span = (2 * pass);
    i = 0;
    stride = pass;
    guess = 0;
    left = 0;
    right = 0;
    lowP = rowP[0];
    highP = lowP;
    if( pass != FIRSTPASS )
    {
        near = (j % span);
        if( near == 0 )
        {
            // The pass before did every second one of these.
            i = pass;
            stride = span;
        }
        near = (j - near);
        if( (near + span) < N )
        {
            guess = 1;
            lowP = rowP[near];
            highP = rowP[near + span];
        }
    }

    changed = 0;
    cx = (viewX[zoom] + ((i - HALF) * step));
    cy = (viewY[zoom] + ((j - HALF) * step));
    cxStride = (stride * step);
    cellP = (rowP[j] + i);
    for(; i < N; i += stride)
    {
        if( touched && takeTouch() )
        {
            return(0);
        }
        old = *cellP;
        if( old & GUESS )
        {
            cell = UNKNOWN;
            if( guess )
            {
                while( (left + span) <= i )
                {
                    left += span;
                }
                right = (left + span);
                if( right < N )
                {
                    near = (lowP[left] & SAMEBITS);
                    if( ((lowP[right] & SAMEBITS) == near) && ((highP[left] & SAMEBITS) == near)
                        && ((highP[right] & SAMEBITS) == near) )
                    {
                        cell = (near | GUESS);
                    }
                }
            }
            if( cell == UNKNOWN )
            {
                cell = cellOf[iterate(cx, cy)];
            }
            if( (old & FILL) && (pass > 2) )
            {
                fillBlock(i, j, pass, cell);
                changed = 1;
            }
            if( (cell & SAMEBITS) != (old & SAMEBITS) )
            {
                changed = 1;
            }
            *cellP = cell;
        }
        cellP += stride;
        cx += cxStride;
    }
    if( changed )
    {
        // The rows drawn from this one may end in the next list.
        dirty[j / ROWS] = 1;
        dirty[(j + pass - 1) / ROWS] = 1;
    }
    return(1);
}

// Finds the counts of row j that the last pass adds, and marks its list.
// Returns 1 when the row is done, 0 when a touch has begun a new view.
// Notes:
// - The points at even columns of even rows are known.
//   A point between them takes their count when the four around it agree.
//   An odd row's are in the rows below and above, an even row's in it and two
//   above.
// - The points are done by pairs of columns, whose neighbors are the same.
//   The two on the right are then the next pair's left ones.
// - A last pair has none on its right, and the top two rows none above.
static int
lastRow(int j)
{
int left;                   // pairs still to do, negated
int points;                 // points of the pair still to do, negated
int odd;
int above;                  // set when there is a row above
int near;                   // the left two's count and level, 0 when they differ
int right;                  // the right two's
int guess;                  // the pair's cell, 0 to compute each
int cx, cy;
int *cellP;
int *lowP;                  // the neighbors' two rows
int *highP;

    odd = (j & 1);
    lowP = rowP[j - odd];
    highP = lowP;
    above = (j < (N - 2));
    if( above )
    {
        highP = rowP[(j - odd) + 2];
    }
    near = (*lowP & SAMEBITS);
    if( near != (*highP & SAMEBITS) )
    {
        near = 0;
    }

    cx = (viewX[zoom] - (HALF * step));
    cy = (viewY[zoom] + ((j - HALF) * step));
    cellP = rowP[j];
    left = -HALF;
    do
    {
        guess = 0;
        if( above && (left != -1) )
        {
            ++lowP;
            ++lowP;
            ++highP;
            ++highP;
            right = (*lowP & SAMEBITS);
            if( right != (*highP & SAMEBITS) )
            {
                right = 0;
            }
            if( right && (right == near) )
            {
                guess = (right | GUESS);
            }
            near = right;
        }

        points = -2;
        if( !odd )
        {
            ++cellP;
            cx += step;
            points = -1;
        }
        do
        {
            if( touched && takeTouch() )
            {
                return(0);
            }
            if( guess )
            {
                *cellP = guess;
            }
            else
            {
                *cellP = cellOf[iterate(cx, cy)];
            }
            ++cellP;
            cx += step;
        }
        while( ++points );
    }
    while( ++left );
    dirty[j / ROWS] = 1;
    return(1);
}

// Finds every count of the view, in passes from FIRSTPASS points apart to
// one, drawing each list again as its rows are done.
// Returns 1 when the view is complete, 0 when a touch has begun a new one.
static int
fillView(void)
{
int pass;
int list;
int row;

    for(pass = FIRSTPASS; pass; pass >>= 1)
    {
        row = 0;
        for(list = 0; list < PARTS; ++list)
        {
            for(; row < ((list + 1) * ROWS); row += pass)
            {
                if( !((pass == 1)?lastRow(row):fillRow(row, pass)) )
                {
                    return(0);
                }
            }
            if( pass == 1 )
            {
                listsDone = (list + 1);
            }
            if( dirty[list] )
            {
                dirty[list] = 0;
                drawList(list, ((pass == 1)?1:2));
            }
        }

        // The configuration's aperture is set as the machine starts and
        // replaces an earlier one, so it is set here and not in setUp.
        pen_aperture(APERTURE);
    }
    return(1);
}

// Acts on the touch that is waiting.
// Returns 1 when it began a new view, 0 when it has no effect.
static int
takeTouch(void)
{
int x, y;
int list;
int i, j;

    // The handler may break in between the words.
    sbs_off();
    x = touchX;
    y = touchY;
    list = touchList;
    touched = 0;
    sbs_on();

    if( list == LABELS )
    {
        if( zoom == 0 )
        {
            return(0);
        }
        zoom = ((x < BUTTONSPLIT)?(zoom - 1):0);
        clearCells();
    }
    else
    {
        if( zoom == MAXZOOM )
        {
            return(0);
        }
        i = ((x - LEFT) / PITCH);
        j = ((y - BOTTOM) / PITCH);
        viewX[zoom + 1] = (viewX[zoom] + ((i - HALF) * step));
        viewY[zoom + 1] = (viewY[zoom] + ((j - HALF) * step));
        ++zoom;
        expandCells(i, j);
    }
    step = (STEP0 >> zoom);
    return(1);
}
