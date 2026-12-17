/*
 * Tic-tac-toe for the PDP-1 using the Type 340 display and lightpen.
 * This uses the classic minimax with alpha/beta pruning algorithm,
 * not a baked-in move set.
 *
 * The Type 340 display runs in autonomous mode until a move is made.
 * The lightpen hit stops the display, the board is updated, and the display restarted.
 *
 * 17-Dec-2026 wje - initial version
 *
*/
#include <stdlib.h>
#include <pdp1/type340.h>

#define BOARD_X     350     // These T340_SET the lower left corner of the board
#define BOARD_Y     350
#define LABEL_X     250     // Where the greeting text line goes, lower-left of string
#define LABEL_Y     800
#define MSG_X       300     // Where the closing text lines go, lower-left of string
#define MSG_Y       200
#define YN_X        450     // Where the yes/no for a new game goes
#define YN_Y        200
#define CELL_SZ     100     // The size of each square, <= 127
#define CELL_SZ     100     // The size of each square, <= 127

#define TEXT_SCALE 1        // Scale used for text, lines are always scale 0
#define BOARD_INTENSITY 5   // Intensity of the static display and the glyphs

#define BOARD_SZ (CELL_SZ * 3)
#define CELL_HALF (CELL_SZ / 2)
#define DL_SIZE 256         // Max instructions in the display list

#define NUM_CELLS 9         // squares on the board, don't change
#define PLAYER -1            // The markers used for cell state
#define COMPUTER 1
#define EMPTY 0

int filledCells;            // how many locations on the board have been played
int dl_start;               // The first lodation in the display list of the dynamic portion
int dl_len;                 // Current number of instructions in the display list

int board[NUM_CELLS];

// The T340_SET of winning configurations, three in a row,
// only used to check for a win, not for solving moves.
const int wins[8][3] = {
    { 0, 1, 2 },
    { 3, 4, 5 },
    { 6, 7, 8 },
    { 0, 3, 6 },
    { 1, 4, 7 },
    { 2, 5, 8 },
    { 0, 4, 8 },
    { 2, 4, 6 }
    };

// For each square, the other two squares for each line that can pass through it,
// in pairs, -1 after the last pair.
// A move can only complete a line through its own square, so the search checks
// these 2 to 4 lines, not all 8 other squares.
const int pairs[NUM_CELLS][NUM_CELLS] = {
    { 1, 2,  3, 6,  4, 8,  -1 },
    { 0, 2,  4, 7,  -1 },
    { 0, 1,  5, 8,  4, 6,  -1 },
    { 4, 5,  0, 6,  -1 },
    { 3, 5,  1, 7,  0, 8,  2, 6,  -1 },
    { 3, 4,  2, 8,  -1 },
    { 7, 8,  0, 3,  2, 4,  -1 },
    { 6, 8,  1, 4,  -1 },
    { 6, 7,  2, 5,  0, 4,  -1 }
    };

// Standard openings a good player would use.
const int openings[] = {0,2,4,6,8};

// The order the search tries squares: center, corners, edges.
// Strong moves first let alpha-beta cut off sooner.
const int order[] = {4, 0, 2, 6, 8, 1, 3, 5, 7};

// The dynamic display list, a T340 jump is made to it.
int dynamicDisplay[DL_SIZE];

// The static display list, initialized with the board and fixed text.
int display[] = {
     T340_SCALE(TEXT_SCALE) | T340_INTENSITY(BOARD_INTENSITY) | T340_NEXT(T340_POINT),
     T340_Y(LABEL_Y) | T340_NEXT(T340_POINT),
     T340_X(LABEL_X) | T340_NEXT(T340_CHARACTER),
     __type340("WELCOME TO TIC-TAC-TOE ON THE PDP-1"),
     T340_NEXT(T340_POINT),
     T340_Y(LABEL_Y - (T340_CHAR_VSIZE * (1 << TEXT_SCALE))) | T340_NEXT(T340_POINT),
     T340_X(LABEL_X) | T340_NEXT(T340_CHARACTER),
     __type340("PICK A MOVE WITH THE LIGHTPEN"),

    // The horizontal board lines
    T340_SCALE(0) | T340_INTENSITY(BOARD_INTENSITY) | T340_NEXT(T340_POINT),
    T340_Y(BOARD_Y) | T340_NEXT(T340_POINT),
    T340_X(BOARD_X) | T340_NEXT(T340_VECTOR),
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE | T340_END,

    T340_NEXT(T340_POINT),
    T340_Y(BOARD_Y + CELL_SZ) | T340_NEXT(T340_POINT),
    T340_X(BOARD_X) | T340_NEXT(T340_VECTOR),
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE | T340_END,

    T340_NEXT(T340_POINT),
    T340_Y(BOARD_Y + CELL_SZ*2) | T340_NEXT(T340_POINT),
    T340_X(BOARD_X) | T340_NEXT(T340_VECTOR),
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE | T340_END,

    T340_NEXT(T340_POINT),
    T340_Y(BOARD_Y + CELL_SZ*3) | T340_NEXT(T340_POINT),
    T340_X(BOARD_X) | T340_NEXT(T340_VECTOR),
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAX(CELL_SZ) | T340_RIGHT | T340_VISIBLE | T340_END,

    // Now the verticals
    T340_NEXT(T340_POINT),
    T340_Y(BOARD_Y) | T340_NEXT(T340_POINT),
    T340_X(BOARD_X) | T340_NEXT(T340_VECTOR),
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE | T340_END,

    T340_NEXT(T340_POINT),
    T340_Y(BOARD_Y) | T340_NEXT(T340_POINT),
    T340_X(BOARD_X + CELL_SZ) | T340_NEXT(T340_VECTOR),
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE | T340_END,

    T340_NEXT(T340_POINT),
    T340_Y(BOARD_Y) | T340_NEXT(T340_POINT),
    T340_X(BOARD_X + CELL_SZ*2) | T340_NEXT(T340_VECTOR),
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE | T340_END,

    T340_NEXT(T340_POINT),
    T340_Y(BOARD_Y) | T340_NEXT(T340_POINT),
    T340_X(BOARD_X + CELL_SZ*3) | T340_NEXT(T340_VECTOR),
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE,
    T340_DELTAY(CELL_SZ) | T340_RIGHT | T340_VISIBLE | T340_END,

    T340_NEXT(T340_SUBROUTINE),
    T340_JUMP                   // this has to be T340_SET to the address of the dynamic list at startup
    };

int goFirst[] = {               // this is called as a subroutine, it automatically returns
     T340_NEXT(T340_POINT),
     T340_Y(LABEL_Y - (2 * (T340_CHAR_VSIZE * (1 << TEXT_SCALE)))) | T340_NEXT(T340_POINT),
     T340_X(LABEL_X) | T340_NEXT(T340_CHARACTER),
     __type340("WHO MOVES FIRST?   YOU   ME"),
     };

int iWin[] = {
     T340_SCALE(TEXT_SCALE) | T340_INTENSITY(BOARD_INTENSITY) | T340_NEXT(T340_POINT),
     T340_Y(MSG_Y) | T340_NEXT(T340_POINT),
     T340_X(MSG_X) | T340_NEXT(T340_CHARACTER),
    __type340("I WIN."),
    T340_NEXT(T340_SUBROUTINE),
    T340_JUMP                   // this has to be T340_SET to the address of the static list at startup
    };

int youWin[] = {
     T340_SCALE(TEXT_SCALE) | T340_INTENSITY(BOARD_INTENSITY) | T340_NEXT(T340_POINT),
     T340_Y(MSG_Y) | T340_NEXT(T340_POINT),
     T340_X(MSG_X) | T340_NEXT(T340_CHARACTER),
    __type340("YOU WIN."),
    T340_NEXT(T340_SUBROUTINE),
    T340_JUMP                   // this has to be T340_SET to the address of the static list at startup
    };

int aDraw[] = {
     T340_SCALE(TEXT_SCALE) | T340_INTENSITY(BOARD_INTENSITY) | T340_NEXT(T340_POINT),
     T340_Y(MSG_Y) | T340_NEXT(T340_POINT),
     T340_X(MSG_X) | T340_NEXT(T340_CHARACTER),
    __type340("A TIE."),
    T340_NEXT(T340_SUBROUTINE),
    T340_JUMP                   // this has to be T340_SET to the address of the static list at startup
    };

// Called as a subroutine, it automatically returns at the end of the text
int yesNo[] = {
     T340_SCALE(TEXT_SCALE) | T340_LPON | T340_INTENSITY(BOARD_INTENSITY) | T340_NEXT(T340_POINT),
     T340_Y(YN_Y) | T340_NEXT(T340_POINT),
     T340_X(YN_X) | T340_NEXT(T340_CHARACTER),
    __type340("ANOTHER GAME?    YES   NO"),
    };

// Draw a circle.
// This is called as a Type 340 subroutine with a return.
// It expects the current location to be the center of the circle to draw.
int circle[] = {
        T340_DELTAX(45),T340_DELTAX(1)|T340_LEFT| T340_DELTAY(9)|T340_UP|T340_VISIBLE,
        T340_DELTAX(3)|T340_LEFT| T340_DELTAY(9)|T340_UP|T340_VISIBLE,
        T340_DELTAX(5)|T340_LEFT| T340_DELTAY(8)|T340_UP|T340_VISIBLE,
        T340_DELTAX(6)|T340_LEFT| T340_DELTAY(7)|T340_UP|T340_VISIBLE,
        T340_DELTAX(7)|T340_LEFT| T340_DELTAY(6)|T340_UP|T340_VISIBLE,
        T340_DELTAX(9)|T340_LEFT| T340_DELTAY(4)|T340_UP|T340_VISIBLE,
        T340_DELTAX(9)|T340_LEFT| T340_DELTAY(2)|T340_UP|T340_VISIBLE,
        T340_DELTAX(9)|T340_LEFT|T340_VISIBLE,
        T340_DELTAX(9)|T340_LEFT| T340_DELTAY(2)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(9)|T340_LEFT| T340_DELTAY(4)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(7)|T340_LEFT| T340_DELTAY(6)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(6)|T340_LEFT| T340_DELTAY(7)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(5)|T340_LEFT| T340_DELTAY(8)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(3)|T340_LEFT| T340_DELTAY(9)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(1)|T340_LEFT| T340_DELTAY(9)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(1)|T340_RIGHT| T340_DELTAY(8)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(3)|T340_RIGHT| T340_DELTAY(9)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(5)|T340_RIGHT| T340_DELTAY(8)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(6)|T340_RIGHT| T340_DELTAY(7)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(7)|T340_RIGHT| T340_DELTAY(6)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(9)|T340_RIGHT| T340_DELTAY(4)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(9)|T340_RIGHT| T340_DELTAY(2)|T340_DOWN|T340_VISIBLE,
        T340_DELTAX(9)|T340_RIGHT|T340_VISIBLE,
        T340_DELTAX(9)|T340_RIGHT| T340_DELTAY(2)|T340_UP|T340_VISIBLE,
        T340_DELTAX(9)|T340_RIGHT| T340_DELTAY(4)|T340_UP|T340_VISIBLE,
        T340_DELTAX(7)|T340_RIGHT| T340_DELTAY(6)|T340_UP|T340_VISIBLE,
        T340_DELTAX(6)|T340_RIGHT| T340_DELTAY(7)|T340_UP|T340_VISIBLE,
        T340_DELTAX(5)|T340_RIGHT| T340_DELTAY(8)|T340_UP|T340_VISIBLE,
        T340_DELTAX(3)|T340_RIGHT| T340_DELTAY(9)|T340_UP|T340_VISIBLE,
        T340_DELTAX(1)|T340_RIGHT| T340_DELTAY(8)|T340_UP|T340_VISIBLE,
        T340_END
    };

int win(void);
int wonAt(int cell);
int minimax(int player, int alpha, int beta, int last);
int penToCell(int px, int py);
int waitHumanMove(void);
void addDisplay(int w );
void resetDisplay(void);
void moveTo(int x, int y, int intensity, int next);
void drawX(int cx, int cy);
void drawO(int cx, int cy);
void buildScene(int lpOn);
void endScene(void);
void computerMove(void);

int
main(void)
{
int i, run, youFirst;
int winner;
int px, py;

    for(run = 1; run;)
    {
        // Fix up the jump addresses at the end of the lists that need it.
        display[(sizeof(display) / sizeof(int)) - 1] = T340_JUMP | T340_NEXT(T340_PARAMETER) | (int)dynamicDisplay;
        iWin[(sizeof(iWin) / sizeof(int)) - 1] = T340_JUMP | T340_NEXT(T340_PARAMETER) | (int)display;
        youWin[(sizeof(youWin) / sizeof(int)) - 1] = T340_JUMP | T340_NEXT(T340_PARAMETER) | (int)display;
        aDraw[(sizeof(aDraw) / sizeof(int)) - 1] = T340_JUMP | T340_NEXT(T340_PARAMETER) | (int)display;

        for(i = 0; i < NUM_CELLS; ++i)
        {
            board[i] = EMPTY;
        }

        filledCells = 0;

        // We put everything up, but wait for the player selection.
        buildScene(0);
        addDisplay(T340_SCALE(TEXT_SCALE) | T340_INTENSITY(BOARD_INTENSITY) | T340_LPON | T340_NEXT(T340_SUBROUTINE));
        addDisplay(T340_SAVE | (int)goFirst | T340_NEXT(T340_PARAMETER));
        addDisplay(T340_LPOFF | T340_NEXT(T340_PARAMETER));
        endScene();

        t340_start(display);

        for(i = 0;; ++i )
        {
            if( t340_pen(&px, &py) )
            {
                if( px > (LABEL_X + (T340_CHAR_HSIZE * (1 << TEXT_SCALE) * 22)) )
                {
                    youFirst = 1;
                    srand(i);                               // cheap randomizer
                    board[openings[rand() % (sizeof(openings)/sizeof(int))]] = COMPUTER;
                    ++filledCells;
                }
                else
                {
                    youFirst = 1;
                }
                break;
            }
        }

        winner = 0;

        while( ((winner = win()) == 0) && (filledCells < NUM_CELLS) )
        {
            buildScene(1);
            endScene();

            if( youFirst )
            {
                i = waitHumanMove();
                board[i] = PLAYER;
                ++filledCells;
            }

            youFirst = 1;

            if( ((winner = win()) == 0) && (filledCells < NUM_CELLS) )
            {
                computerMove();
            }
        }

        buildScene(0);

        // Display the winner, or draw if there was none.
        switch( winner )
        {
        case PLAYER:
            i = (int)youWin;
            break;

        case COMPUTER:
            i = (int)iWin;
            break;

        default:
            i = (int)aDraw;
            break;
        }

        // Say who won, check for anther game.
        addDisplay(T340_NEXT(T340_SUBROUTINE));
        addDisplay(T340_SAVE | i | T340_NEXT(T340_PARAMETER));
        addDisplay(T340_NEXT(T340_SUBROUTINE));
        addDisplay(T340_SAVE | (int)yesNo | T340_NEXT(T340_PARAMETER));
        addDisplay(T340_LPOFF | T340_NEXT(T340_PARAMETER));
        endScene();

        t340_start(display);

        for(;;)
        {
            if( t340_pen(&px, &py) )
            {
                //t340_resume();
                if( px > (YN_X + (T340_CHAR_HSIZE * (1 << TEXT_SCALE) * 22)) )
                {
                    run = 0;
                }
                break;
            }
        }
    }

    return(0);
}

// Adds a word to the display list
void
addDisplay(int w)
{
    if( dl_len < DL_SIZE )
    {
        dynamicDisplay[dl_len++] = w;
    }
}

// Resets the display list pointer to the beginning of the dynamic area.
void
resetDisplay(void)
{
    dl_len = 0;
}

// Add a 340 move-to-point instruction.
// x and y are the coordinates, intensity the intensity to set, next the T340 instructuon that comes next.
void
moveTo(int x, int y, int intensity, int next)
{
    addDisplay(T340_SCALE(0) | T340_INTENSITY(intensity) | T340_NEXT(T340_POINT));
    addDisplay(T340_Y(y) | T340_NEXT(T340_POINT));
    addDisplay(T340_X(x) | T340_NEXT(next));
}

// Add an X glyph.
// The coordinates are the cell center.
void
drawX(int cx, int cy)
{
    moveTo(cx - CELL_HALF, cy - CELL_HALF, 6, T340_VECTOR);
    addDisplay(T340_DELTAX(CELL_HALF * 2)|T340_RIGHT|T340_DELTAY(CELL_HALF * 2)|T340_UP|T340_VISIBLE|T340_END);
    moveTo(cx - CELL_HALF, cy + CELL_HALF, 6, T340_VECTOR);
    addDisplay(T340_DELTAX(CELL_HALF * 2)|T340_RIGHT|T340_DELTAY(CELL_HALF * 2)|T340_DOWN|T340_VISIBLE|T340_END);
}

// Add an O glyph.
// The coordinates are the cell center.
void
drawO(int cx, int cy)
{
    moveTo(cx, cy, 6, T340_PARAMETER);
    addDisplay(T340_SCALE(0) | T340_NEXT(T340_SUBROUTINE));
    addDisplay(T340_SAVE | T340_NEXT(T340_VECTOR) | (int)circle);
}

// Construct the current board state.
// This clears the dynamic display list then adds the current X and O glyphs to their cells.
// It also puts lower-intensity lightpen target dots in the center of each cell.
// If lpOn is not 0, the lightpen is enabled.
void
buildScene(int lpOn)
{
int i;
int col;
int row;
int cx;
int cy;

    resetDisplay();
    // Place the move markers, row 0 at top
    for(i = 0; i < NUM_CELLS; ++i)
    {
        col = i % 3;
        row = i / 3;
        cx = BOARD_X + (col * CELL_SZ) + CELL_HALF;
        cy = BOARD_Y + ((2 - row) * CELL_SZ) + CELL_HALF;

        if( board[i] == PLAYER )
        {
            drawX(cx, cy);
        }
        else if( board[i] == COMPUTER )
        {
            drawO(cx, cy);
        }
        else
        {
            // Subtle center target dot so the lightpen can detect empty cells
            moveTo(cx, cy, 3, T340_PARAMETER);
            addDisplay(T340_INTENSITY(3) | ((lpOn)?T340_LPON:T340_LPOFF) | T340_NEXT(T340_POINT));
            addDisplay(T340_Y(cy) | T340_NEXT(T340_POINT));
            addDisplay(T340_X(cx) | T340_SHOW | T340_NEXT(T340_PARAMETER));
        }
    }
}

// Close the dynamic list with a jump back to the beginning of the static list.
void
endScene(void)
{
    addDisplay(T340_NEXT(T340_SUBROUTINE));
    addDisplay(T340_JUMP | T340_NEXT(T340_PARAMETER) | (int)display);
}

// Return the winner if there is one, else 0.
int
win(void)
{
int i;
int a;

    for(i = 0; i < 8; ++i)        // only 8 possible winning paths
    {
        a = wins[i][0];

        if( (board[a] != EMPTY) && (board[a] == board[wins[i][1]]) && (board[a] == board[wins[i][2]]) )
        {
            return(board[a]);
        }
    }

    return(0);
}

// Whether a marked cell completes a winning line passing through it.
// Cell is the cell number to check.
// Its player value must match that of the other candidate cell.
int
wonAt(int cell)
{
const int *p;
int m;

    m = board[cell];
    for(p = pairs[cell]; *p >= 0; p += 2)
    {
        if( (board[p[0]] == m) && (board[p[1]] == m) )
        {
            return(1);
        }
    }

    return(0);
}

// Find the score for a move after the other side played last.
// This is the minimax alpha/beta pruning algorithm.
// Worst case, it can take about 3 seconds to find a move,
// but typically it's not a noticeable delay.
// For a first move with a completely unseeded board, a regular minimax
// search would examine about 550,000 possible paths!
// Alpha/beta pruning drops that to about 18,000.
//
// The first move is the most expensive because there are no existing
// moves to narrow the search tree.
// So, a shortcut is used.
// If the computer moves first in a new game, one of 5 moves is made, ones that
// a competent player would always make.
// If the computer moves second in a new game, it picks either the center
// or a corner, again as a competent player would.
// For all subsequent moves, the full search algorithm runs.
// This doesn't affect the game play, the computer will always win or tie
// regardless of its first move.
// It just eliminates the massive initial search so you don't have to wait for
// 20 seconds or so for the first move.
//
// Player is COMPUTER or PLAYER.
// Alpha is the computer's best score.
// Beta is the human player's best score.
// Last is the cell number the search begins from.
//
// Every possible move the computer and the human can play from the passed
// last cell number is tried and scored.
// If a particular branch can't beat either the alpha or beta score,
// it is abandoned.
// This is the pruning part of alpha/beta pruning.
// The algorithm is recursive.
// 
// Returns 1 if picking cell number 'last' results in a win, 0 for a draw, -1 for a loss
// for the given player.
int
minimax(int player, int alpha, int beta, int last)
{
int moved;
int k;
int i;
int s;

    // Only the move just made can have completed a line and it was the
    // other side's, so this player has lost.
    if( wonAt(last) )
    {
        return(-1);
    }

    moved = 0;
    for(k = 0; k < (sizeof(order)/sizeof(int)); ++k)
    {
        i = order[k];
        if( board[i] == EMPTY )
        {
            moved = 1;
            board[i] = player;
            s = -minimax((player == COMPUTER)?PLAYER:COMPUTER, -beta, -alpha, i);
            board[i] = EMPTY;
            if( s > alpha )
            {
                alpha = s;
                if( alpha >= beta )
                {
                    break;
                }
            }
        }
    }

    // A full board is a draw.
    // Otherwise return alpha even when no move beat it.
    // The true value is at most alpha,
    // 0 would make a discarded line look like a draw.
    return((moved)?alpha:0);
}

void
computerMove(void)
{
int move;
int score;
int k;
int i;
int s;

    // The first reply is the costliest search and its answer is known,
    // the center when it is free, else a corner, either causing a draw.
    if( filledCells == 1 )
    {
        board[(board[4] == EMPTY)?4:0] = COMPUTER;
        ++filledCells;
        return;
    }

    move = -1;
    score = -2;

    for(k = 0; k < (sizeof(order)/sizeof(int)); ++k)
    {
        i = order[k];
        if( board[i] == EMPTY )
        {
            board[i] = COMPUTER;
            s = -minimax(PLAYER, -2, -score, i);
            board[i] = EMPTY;
            if( s > score )
            {
                score = s;
                move = i;
                if( score == 1 )
                {
                    break;
                }
            }
        }
    }

    if( move >= 0 )
    {
        board[move] = COMPUTER;
        ++filledCells;
    }
}

// Return the cell number a lightpen hit was in, -1 if not in a cell.
int
penToCell(int px, int py)
{
int col;
int row;

    if( (px < BOARD_X) || (px >= (BOARD_X + BOARD_SZ)) || (py < BOARD_Y) || (py >= (BOARD_Y + BOARD_SZ)) )
    {
        return(-1);
    }

    col = (px - BOARD_X) / CELL_SZ;
    row = 2 - ((py - BOARD_Y) / CELL_SZ);
    return((row * 3) + col);
}

// Wait for the human player to select a cell, return its number.
int
waitHumanMove(void)
{
int px;
int py;
int cell;

    px = 0;
    py = 0;

    t340_clear();
    t340_start((int *)display);
    for(;;)
    {
        if( t340_pen(&px, &py) )
        {
            cell = penToCell(px, py);
            if( (cell >= 0) && (board[cell] == EMPTY) )
            {
                // We leave the display stopped, the display list will be rebuilt.
                return(cell);
            }
            t340_resume();
        }
    }
}
