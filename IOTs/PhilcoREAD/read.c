/*
 * The Philco READ display system, the twelve display consoles of Stanford's PDP-1 comprising the 131M
 * data channel's display device, the display controller, the keyboard multiplexer, and the
 * light pens, as READ Theory and Operation (Philco, February 1965) describes them.
 * Its pages * are cited as p<n>.
 *
 * READ shares devices 36 and 46 with the IBM 1301 disk's 131D channel, so it is compiled into
 * the disk's IOT 10 plugin which calls it on the emulator thread, readIot() for each of READ's
 * IOTs, and readPoll() on every main-loop pass, running or halted.
 * The display takes each word using the device time base, so a transfer keeps READ's timing
 * whether a client is connected or not.
 *
 * Display clients, one a console, connect to one TCP port.
 * Each is sent what the display draws while its console is selected and each sends its console's keys
 * and light pen hits.
 * The protocol is in Docs/UsingPhilcoREAD.md.
 *
 * Numbers in comments are octal where READ's are, IOT codes, character codes, consoles and
 * break channels.
 *
 * 21-Dec-2026 wje - updates for release.
 * 25-Dec-2026 wje - philcoread is enabled by default now
 *
 */

// accept4() is a GNU extension.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

#define NOT_IN_PDP1
#include "pdp1.h"
#include "dynamicIots.h"
#include "configuration.h"
#include "read.h"
#include "readglyphs.h"

// The IOT plugin interface's calls, defined by iotHandler.h in the IOT that handles READ.
void initiateBreak(int chan);
uint64_t iotTime(int base);

#define CONSOLES 12                     // consoles and keyboards, numbered 1 to 12
#define MAX_CLIENTS 16
#define DEF_PORT 3420
#define DEF_APERTURE 17                 // the pen's aperture in screen units, same as the Type 30

// Break channels and cks bits, as wired (p53).
#define CHAN_PEN 03
#define CHAN_KEYBOARD 011
#define CKS_LPS1 004                    // cks bit 15, the pen has seen a point
#define CKS_LPS2 010                    // cks bit 14, a pen switch is on

#define TOP_ADDR 037777                 // the 131M fails above this (p62)

// Times of the display's operations, ns (p39, p58, p60).
#define CONTROL_NS 1600
#define TYPE2_NS 18000
#define VECTOR_MIN_NS 5000
#define CHAR_BASE_NS 1300
#define STROKE_NS 333                   // one stroke of the 3 MHz character clock (p40)
#define SPACE_NS 1600
#define TAB_NS 8000
#define CR_NS 18000

// The keyboard multiplexer's timings (p31).
#define DEBOUNCE_NS 5000000ULL
#define UNLOCK_NS 18000000ULL
#define KEY_QUEUE 64

#define SOCKET_NS 1000000ULL            // how often the sockets are served, device time
#define OUT_MAX (256 * 1024)
#define IN_MAX 64

// Messages, each a type word then its fixed words, every word 32 bits, little-endian.
#define MSG_CLAIM 1                     // client: console
#define MSG_KEY 2                       // client: code, left switch, right switch
#define MSG_PEN 3                       // client: x, y, flags, aperture
#define MSG_ACCEPT 0401                 // plugin: console
#define MSG_REFUSE 0402                 // plugin: reason
#define MSG_POINT 0421                  // plugin: x, y, brightness
#define MSG_VECTOR 0422                 // plugin: x0, y0, x1, y1, brightness
#define MSG_CHAR 0423                   // plugin: x, y, code, case, size, brightness
#define MSG_PASS 0424                   // plugin: none, the console's picture is complete

#define PEN_AT_SCREEN 1
#define PEN_SWITCH 2

#define REFUSE_TAKEN 1
#define REFUSE_NUMBER 2

typedef struct
{
    int code;
    int left;
    int right;
    uint64_t at;                        // when the key was struck
} Key;

typedef struct
{
    Key queue[KEY_QUEUE];
    int head;
    int count;
    uint64_t unlockAt;                  // the keyboard accepts no key before this
} Keyboard;

typedef struct
{
    bool atScreen;
    bool switchOn;
    int x;
    int y;
    int aperture;
} Pen;

typedef struct
{
    int fd;                             // -1 when the slot is free
    int console;                        // 0 until it claims one
    bool closing;                       // refused, closed once its answer is sent
    unsigned char in[IN_MAX];
    int inLen;
    unsigned char out[OUT_MAX];
    int outLen;
    unsigned long dropped;              // messages lost to a full buffer
} Client;

typedef struct
{
    bool configured;
    bool enabled;
    bool wantEnabled;                   // the settings read last, applied at the next start
    int port;
    int wantPort;
    int listenFd;
    PDP1 *pdp1P;
    bool cksPending;                    // a power clear dropped the pen's cks bits

    // The 131M channel and the controller's two buffers (p33).
    bool active;                        // the channel is moving words
    int remaining;                      // words the channel has still to move
    unsigned counter;                   // the location counter, 16 bits
    bool bufFull;                       // 2BUF holds the next word
    Word buf;
    uint64_t freeAt;                    // when the display finishes the word in DBUF

    // The display controller (p53-59).
    bool vectorMode;
    int size;
    int brightness;
    int upper;
    unsigned x;                         // the positioning registers, 10 bits each
    unsigned y;
    unsigned selected;                  // bit n for console n intensified
    bool lps1;
    bool lps2;

    Keyboard keyboards[CONSOLES + 1];
    int presented;                      // the keyboard rkb will read, 0 for none
    Pen pens[CONSOLES + 1];

    Client clients[MAX_CLIENTS];
    uint64_t socketAt;
} Read;

// Left zeroed so its client buffers take no room in the .so.
// ReadStart() sets the rest.
static Read rd;

static void configure(Read *rdP);
static void openListener(Read *rdP);
static void closeListener(Read *rdP);
static void resetController(Read *rdP);
static void updateCks(Read *rdP);
static void stepDisplay(Read *rdP, uint64_t now);
static void fetchWord(Read *rdP);
static uint64_t doWord(Read *rdP, Word w);
static uint64_t controlWord(Read *rdP, Word w);
static uint64_t vectorWord(Read *rdP, Word w);
static uint64_t typewriterWord(Read *rdP, Word w);
static uint64_t character(Read *rdP, int code);
static unsigned addRegister(unsigned r, int negative, unsigned magnitude);
static int screenOf(unsigned r);
static void drawPoint(Read *rdP, unsigned x, unsigned y);
static void drawVector(Read *rdP, unsigned x0, unsigned y0, unsigned x1, unsigned y1);
static int drawCharacter(Read *rdP, int code);
static void penTest(Read *rdP, int64_t x0, int64_t y0, int64_t x1, int64_t y1);
static void stepKeyboards(Read *rdP, uint64_t now);
static uint64_t readyAt(const Keyboard *kbP);
static void serveSockets(Read *rdP, uint64_t now);
static void acceptClients(Read *rdP);
static void readClient(Read *rdP, Client *cP, uint64_t now);
static void message(Read *rdP, Client *cP, const uint32_t *wP, uint64_t now);
static void flushClient(Client *cP);
static void dropClient(Read *rdP, Client *cP);
static void sendTo(Read *rdP, unsigned consoles, const uint32_t *wP, int n);
static void queueWords(Client *cP, const uint32_t *wP, int n);

// Returns true when philcoread is on.
bool
readEnabled(void)
{
    return( rd.enabled );
}

// Returns true for the IOTs READ answers, kb always, so device 37 has one handler whether READ
// is on or not, and sim, swm and rlm only when it is on, the 131D answering them otherwise.
bool
readClaims(int dev, int sub)
{
    if( dev == READ_DEV_RKB )
    {
        return( true );
    }

    if( !rd.enabled )
    {
        return( false );
    }

    return( ((dev == READ_DEV_SWM) && ((sub == READ_SUB_SIM) || (sub == READ_SUB_SWM))) ||
        ((dev == READ_DEV_RLM) && (sub == READ_SUB_RLM)) );
}

// Process one of READ's IOTs, the display first updated to time now.
// Note: rlm and rkb are on devices 30-37, so IO is already 0 when the IOT is called by the emulator.
void
readIot(PDP1 *pdp1P, int dev, int sub)
{
Read *rdP;
uint64_t now;
Keyboard *kbP;
Key *kP;

    rdP = &rd;
    if( !rdP->enabled )
    {
        return;
    }

    rdP->pdp1P = pdp1P;
    now = iotTime(IOT_TIME_DEVICE);
    updateCks(rdP);
    stepDisplay(rdP, now);
    stepKeyboards(rdP, now);

    if( (dev == READ_DEV_SWM) && (sub == READ_SUB_SWM) )
    {
        // swm+5000 resets the channel and sets its count, one more than the words to move
        // (p61). A count of 0 is taken as 10000, the counter's 12 bits wrap.
        rdP->active = false;
        rdP->bufFull = false;
        rdP->remaining = (pdp1P->io & 07777);
        if( rdP->remaining == 0 )
        {
            rdP->remaining = 010000;
        }
        --rdP->remaining;
    }
    else if( (dev == READ_DEV_SWM) && (sub == READ_SUB_SIM) )
    {
        // sim loads the location counter from IO 2-17 and starts (p62).
        rdP->counter = (pdp1P->io & 0177777);
        if( rdP->remaining > 0 )
        {
            rdP->active = true;
            if( !rdP->bufFull )
            {
                fetchWord(rdP);
            }
            if( rdP->freeAt < now )
            {
                rdP->freeAt = now;
            }
            stepDisplay(rdP, now);
        }
    }
    else if( dev == READ_DEV_RLM )
    {
        // The idle bit in IO 0, the counter in IO 2-17 (p62).
        pdp1P->io = ((rdP->active ? 0 : 0400000) | rdP->counter);
    }
    else if( dev == READ_DEV_RKB )
    {
        // IO 6-9 are the keyboard, 10 is the left switch, 11 the right, 12-17 the code (p60-61).
        // The keyboard stays locked 18 ms after the read (p31).
        if( rdP->presented )
        {
            kbP = &rdP->keyboards[rdP->presented];
            kP = &kbP->queue[kbP->head];
            pdp1P->io = ((rdP->presented << 8) | (kP->left << 7) | (kP->right << 6) | kP->code);
            kbP->head = ((kbP->head + 1) % KEY_QUEUE);
            --kbP->count;
            kbP->unlockAt = (now + UNLOCK_NS);
            rdP->presented = 0;
            stepKeyboards(rdP, now);
        }
    }
}

// Applies the settings read last and opens the clients' port when READ is on.
void
readStart(void)
{
Read *rdP;
int i;

    rdP = &rd;
    if( !rdP->configured )
    {
        rdP->configured = true;
        rdP->listenFd = -1;
        for( i = 0; i < MAX_CLIENTS; ++i )
        {
            rdP->clients[i].fd = -1;
        }
        configure(rdP);
        resetController(rdP);
    }

    if( (rdP->wantPort != rdP->port) || !rdP->wantEnabled )
    {
        closeListener(rdP);
    }

    rdP->enabled = rdP->wantEnabled;
    rdP->port = rdP->wantPort;
    if( rdP->enabled )
    {
        openListener(rdP);
    }
}

// Sends what is queued for the clients.
// The clients stay connected through a stop.
void
readStop(void)
{
int i;

    if( !rd.configured )
    {
        return;
    }

    for( i = 0; i < MAX_CLIENTS; ++i )
    {
        if( rd.clients[i].fd >= 0 )
        {
            flushClient(&rd.clients[i]);
        }
    }
}

// Reads the settings again, they take effect at the next start.
void
readUpdate(void)
{
    configure(&rd);
}

// Clears the channel, the controller, the pen's status and the keyboard multiplexer,
// as power/ on does (p31, p33, p37, p59).
// Keys a client has sent and READ has not taken are kept.
void
readPowerClear(void)
{
Read *rdP;

    rdP = &rd;
    rdP->active = false;
    rdP->bufFull = false;
    rdP->remaining = 0;
    rdP->counter = 0;
    resetController(rdP);
    rdP->cksPending = true;
}

// Steps the display and the keyboards to now and serves the clients every SOCKET_NS.
void
readPoll(PDP1 *pdp1P)
{
Read *rdP;
uint64_t now;

    rdP = &rd;
    if( !rdP->enabled )
    {
        return;
    }

    rdP->pdp1P = pdp1P;
    if( rdP->cksPending )
    {
        updateCks(rdP);
    }

    now = iotTime(IOT_TIME_DEVICE);
    stepDisplay(rdP, now);
    stepKeyboards(rdP, now);
    if( now >= rdP->socketAt )
    {
        serveSockets(rdP, now);
        rdP->socketAt = (now + SOCKET_NS);
    }
}

// Reads philcoread and philcoport into the settings the next start applies.
static void
configure(Read *rdP)
{
ConfigurationP configP;
ConfigurationSettingP settingP;

    rdP->wantEnabled = true;                    // enabled by default now
    rdP->wantPort = DEF_PORT;
    if( !(configP = getConfiguration()) )
    {
        return;
    }

    if( (settingP = findConfigurationSetting(configP, "philcoread")) )
    {
        rdP->wantEnabled = settingP->onOff;
    }

    if( (settingP = findConfigurationSetting(configP, "philcoport")) && !settingP->strvalueP &&
        (settingP->ivalue > 0) && (settingP->ivalue < 65536) )
    {
        rdP->wantPort = settingP->ivalue;
    }
}

// Opens the listening socket, unless it is already open.
static void
openListener(Read *rdP)
{
struct sockaddr_in addr;
int fd;
int one;

    if( rdP->listenFd >= 0 )
    {
        return;
    }

    if( (fd = socket(AF_INET, (SOCK_STREAM | SOCK_NONBLOCK), 0)) < 0 )
    {
        fprintf(stderr, "philcoread: socket: %s\n", strerror(errno));
        return;
    }

    one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(rdP->port);
    if( (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) || (listen(fd, MAX_CLIENTS) < 0) )
    {
        fprintf(stderr, "philcoread: port %d: %s\n", rdP->port, strerror(errno));
        close(fd);
        return;
    }

    rdP->listenFd = fd;
}

// Closes the listening socket and every client.
static void
closeListener(Read *rdP)
{
int i;

    for( i = 0; i < MAX_CLIENTS; ++i )
    {
        if( rdP->clients[i].fd >= 0 )
        {
            dropClient(rdP, &rdP->clients[i]);
        }
    }

    if( rdP->listenFd >= 0 )
    {
        close(rdP->listenFd);
        rdP->listenFd = -1;
    }
}

// Clears the display controller, the pen's status and the multiplexer.
// Notes:
//   Power on leaves the display at the center of the screen (p37).
//   The size and brightness flip-flops are cleared and a character or point drawn before a control word
//   sets them is drawn at size 1 and the lowest brightness.
//   Which case the cleared case flip-flop gives is not documented, lower case is used.
static void
resetController(Read *rdP)
{
int i;

    rdP->vectorMode = false;
    rdP->size = 0;
    rdP->brightness = 0;
    rdP->upper = 0;
    rdP->x = 0;
    rdP->y = 0;
    rdP->selected = 0;
    rdP->lps1 = false;
    rdP->lps2 = false;
    rdP->presented = 0;
    for( i = 0; i <= CONSOLES; ++i )
    {
        rdP->keyboards[i].unlockAt = 0;
    }

}

// Sets the pen's two cks bits from LPS1 and LPS2.
static void
updateCks(Read *rdP)
{
    if( !rdP->pdp1P )
    {
        return;
    }

    rdP->pdp1P->cksflags &= ~(CKS_LPS1 | CKS_LPS2);
    rdP->pdp1P->cksflags |= ((rdP->lps1 ? CKS_LPS1 : 0) | (rdP->lps2 ? CKS_LPS2 : 0));
    rdP->cksPending = false;
}

// Fetch every word whose freeAttime has been reached.
// Notes:
// - The display asks for the next word when it has finished the last, so the channel puts it
//   in 2BUF while the display is using the one before in DBUF (p33).
//   The counter is then past the word being drawn by the word waiting in 2BUF.
static void
stepDisplay(Read *rdP, uint64_t now)
{
Word w;
uint64_t at;

    while( rdP->bufFull && (rdP->freeAt <= now) )
    {
        at = rdP->freeAt;
        w = rdP->buf;
        rdP->bufFull = false;
        fetchWord(rdP);
        rdP->freeAt = (at + doWord(rdP, w));
    }
}

// Moves the next word from core into 2BUF if the channel has one to move.
// A word above 37777 fails (p62), and the channel stops there, idle.
static void
fetchWord(Read *rdP)
{
    if( !rdP->active || (rdP->remaining <= 0) || !rdP->pdp1P )
    {
        rdP->active = false;
        return;
    }

    if( rdP->counter > TOP_ADDR )
    {
        rdP->active = false;
        return;
    }

    rdP->buf = (rdP->pdp1P->core[rdP->counter] & WORDMASK);
    rdP->bufFull = true;
    rdP->counter = ((rdP->counter + 1) & 0177777);
    if( --rdP->remaining == 0 )
    {
        rdP->active = false;
    }
}

// Processes one word in DBUF.
// Returns the time it takes the display, ns.
// Notes:
//   A word whose first six bits are 74 is a control word in every mode (p34, p53).
//   In vector mode a word whose first two bits are 11 is a type 2 word (p34, p57).
static uint64_t
doWord(Read *rdP, Word w)
{
    if( ((w >> 12) & 077) == 074 )
    {
        return( controlWord(rdP, w) );
    }

    if( rdP->vectorMode )
    {
        return( vectorWord(rdP, w) );
    }

    return( typewriterWord(rdP, w) );
}

// Processes a control word.
// The console is in bits 6-10, the size in 11-13, the mode in 14-15,
// and the brightness in 16-17, a 0 field leaving the setting unchanged (p53-54, p34).
static uint64_t
controlWord(Read *rdP, Word w)
{
int code;
int size;
int mode;
int bright;
int c;
uint32_t pass[1];

    code = ((w >> 7) & 037);
    size = ((w >> 4) & 07);
    mode = ((w >> 2) & 03);
    bright = (w & 03);

    // Mode 2 is typewriter mode, 3 vector mode, and 0 and 1 do nothing.
    if( mode & 2 )
    {
        rdP->vectorMode = ((mode & 1) != 0);
    }

    if( size )
    {
        rdP->size = size;
    }

    if( bright )
    {
        rdP->brightness = bright;
    }

    if( code == 0 )
    {
        // Every console is blanked and its pen's status cleared.
        // A console that was selected has had its image drawn.
        pass[0] = MSG_PASS;
        sendTo(rdP, rdP->selected, pass, 1);
        rdP->selected = 0;
        rdP->lps1 = false;
        rdP->lps2 = false;
        updateCks(rdP);
    }
    else if( code < 020 )
    {
        // 01-17 add a console and connects its pen and pen switch.
        // LPS2 is set when any intensified console's switch is on (p33, p34).
        // 20-37 change nothing.
        rdP->selected |= (1u << code);
        for( c = 1; c <= CONSOLES; ++c )
        {
            if( (rdP->selected & (1u << c)) && rdP->pens[c].switchOn )
            {
                rdP->lps2 = true;
            }
        }
        updateCks(rdP);
    }

    return( CONTROL_NS );
}

// Process a vector mode word, type 1 or type 2 (p55-57).
// Returns its time, ns.
// Notes:
// - A type 1 word's deltas are sign and magnitude.
//   The adder adds the magnitude, or its
//   complement and one when the sign is 1, to the register in straight binary, overflow lost
//   (p37), while the registers are read as one's complement (p58).
// - Its time is set by the ramp, 10 (D + 2) / 6 us, or 5 us for D = 0, where D is the top three
//   bits of the deltas (p39).
//   The larger delta's are taken.
// - A type 2 word sets the high six bits of a register, the low four cleared, only when its
//   control bit is 1.
//   FSET clears a register only when new data is to be entered (p37).
static uint64_t
vectorWord(Read *rdP, Word w)
{
int control;
int dx;
int dy;
int d;
unsigned xt;
unsigned yt;

    if( ((w >> 16) & 03) == 03 )
    {
        if( w & 0400 )
        {
            rdP->x = (((w >> 9) & 077) << 4);
        }

        if( w & 02 )
        {
            rdP->y = (((w >> 2) & 077) << 4);
        }

        return( TYPE2_NS );
    }

    control = ((w >> 16) & 03);
    dx = ((w >> 8) & 0177);
    dy = (w & 0177);
    xt = addRegister(rdP->x, ((w >> 15) & 1), dx);
    yt = addRegister(rdP->y, ((w >> 7) & 1), dy);
    if( control == 0 )
    {
        drawVector(rdP, rdP->x, rdP->y, xt, yt);
    }
    else if( control == 1 )
    {
        drawPoint(rdP, xt, yt);
    }

    rdP->x = xt;
    rdP->y = yt;

    d = ((dx > dy) ? dx : dy) >> 4;
    if( d == 0 )
    {
        return( VECTOR_MIN_NS );
    }

    return( (10000 * (uint64_t)(d + 2)) / 6 );
}

// Processes a typewriter word's three characters, bits 0-5 first (p57).
// Returns its time, the sum of each character's time, ns.
static uint64_t
typewriterWord(Read *rdP, Word w)
{
    return( character(rdP, ((w >> 12) & 077)) + character(rdP, ((w >> 6) & 077)) +
        character(rdP, (w & 077)) );
}

// Processes one character code of a typewriter word.
// Returns its time, ns (p58, p60).
// Notes:
// - CALL, 74, is a control word's escape in the first place, so it is only ever seen in the
//   second or third, where it is spaced, as TAB is.
//   Automatic carriage return is not  implemented in READ (p58), so a line runson past the screen's 
//  ight edge and the register wraps.
static uint64_t
character(Read *rdP, int code)
{
int size;
int strokes;

    size = rdP->size;
    switch( code )
    {
    case 000:
        rdP->x = ((rdP->x + (1024 / readCharsPerLine[size])) & 01777);
        return( SPACE_NS );

    case 070:
        rdP->upper = 1;
        return( SPACE_NS );

    case 072:
        rdP->upper = 0;
        return( SPACE_NS );

    case 077:
        return( SPACE_NS );

    case 071:
    case 074:
        rdP->x = ((rdP->x + (1024 / readCharsPerLine[size])) & 01777);
        return( TAB_NS );

    case 073:
        // The carriage return puts X at the left edge, -511, and moves Y down a line (p58).
        rdP->x = 01000;
        rdP->y = addRegister(rdP->y, 1, (1024 / readLinesPerFrame[size]));
        return( CR_NS );

    default:
        strokes = drawCharacter(rdP, code);
        rdP->x = ((rdP->x + (1024 / readCharsPerLine[size])) & 01777);
        return( CHAR_BASE_NS + (STROKE_NS * (uint64_t)strokes) );
    }
}

// Returns a positioning register with a sign and magnitude delta added as READ's adder adds it.
static unsigned
addRegister(unsigned r, int negative, unsigned magnitude)
{
    if( negative )
    {
        return( (r + ((~magnitude) & 01777) + 1) & 01777 );
    }

    return( (r + magnitude) & 01777 );
}

// Returns a 10-bit one's complement positioning register as a screen coordinate, -511 to 511.
static int
screenOf(unsigned r)
{
    if( r & 01000 )
    {
        return( -(int)((~r) & 0777) );
    }

    return( (int)r );
}

// Draws an intensified point on every selected console.
static void
drawPoint(Read *rdP, unsigned x, unsigned y)
{
uint32_t w[4];
int sx;
int sy;

    if( !rdP->selected )
    {
        return;
    }

    sx = screenOf(x);
    sy = screenOf(y);
    w[0] = MSG_POINT;
    w[1] = (uint32_t)sx;
    w[2] = (uint32_t)sy;
    w[3] = (rdP->brightness ? rdP->brightness : 1);
    sendTo(rdP, rdP->selected, w, 4);
    penTest(rdP, (int64_t)sx * 16, (int64_t)sy * 16, (int64_t)sx * 16, (int64_t)sy * 16);
}

// Draws a solid vector on every selected console.
static void
drawVector(Read *rdP, unsigned x0, unsigned y0, unsigned x1, unsigned y1)
{
uint32_t w[6];

    if( !rdP->selected )
    {
        return;
    }

    w[0] = MSG_VECTOR;
    w[1] = (uint32_t)screenOf(x0);
    w[2] = (uint32_t)screenOf(y0);
    w[3] = (uint32_t)screenOf(x1);
    w[4] = (uint32_t)screenOf(y1);
    w[5] = (rdP->brightness ? rdP->brightness : 1);
    sendTo(rdP, rdP->selected, w, 6);
    penTest(rdP, (int64_t)screenOf(x0) * 16, (int64_t)screenOf(y0) * 16, (int64_t)screenOf(x1) * 16,
        (int64_t)screenOf(y1) * 16);
}

// Draws a character at the current dot location's position on every selected console
// and tests its unblanked strokes against the lightpens locations.
// Returns the strokes the character generator took, the end code included.
static int
drawCharacter(Read *rdP, int code)
{
const unsigned char *sP;
uint32_t w[7];
int64_t px;
int64_t py;
int64_t nx;
int64_t ny;
int unit;
int n;

    sP = readGlyphs[rdP->upper][code & 077];
    for( n = 0; (n < READ_GLYPH_MAX) && (sP[n] != READ_STROKE_END); ++n )
    {
    }

    if( !rdP->selected )
    {
        return( (n < READ_GLYPH_MAX) ? (n + 1) : n );
    }

    w[0] = MSG_CHAR;
    w[1] = (uint32_t)screenOf(rdP->x);
    w[2] = (uint32_t)screenOf(rdP->y);
    w[3] = (code & 077);
    w[4] = rdP->upper;
    w[5] = (rdP->size ? rdP->size : 1);
    w[6] = (rdP->brightness ? rdP->brightness : 1);
    sendTo(rdP, rdP->selected, w, 7);

    unit = readUnit16[rdP->size];
    px = ((int64_t)screenOf(rdP->x) * 16);
    py = ((int64_t)screenOf(rdP->y) * 16);
    for( n = 0; (n < READ_GLYPH_MAX) && (sP[n] != READ_STROKE_END); ++n )
    {
        nx = (px + (READ_STROKE_DX(sP[n]) * unit));
        ny = (py + (READ_STROKE_DY(sP[n]) * unit));
        if( sP[n] & READ_STROKE_Z )
        {
            penTest(rdP, px, py, nx, ny);
        }
        px = nx;
        py = ny;
    }

    return( (n < READ_GLYPH_MAX) ? (n + 1) : n );
}

// Tests a drawn segment, in sixteenths of a screen unit, against the lightpen of every selected console.
// The first that sees it sets LPS1 and asks the pen's break.
// While LPS1 is set no further break is raised (p59).
static void
penTest(Read *rdP, int64_t x0, int64_t y0, int64_t x1, int64_t y1)
{
Pen *pP;
double dx;
double dy;
double len2;
double t;
double ex;
double ey;
double ap;
int c;

    if( rdP->lps1 )
    {
        return;
    }

    for( c = 1; c <= CONSOLES; ++c )
    {
        pP = &rdP->pens[c];
        if( !(rdP->selected & (1u << c)) || !pP->atScreen )
        {
            continue;
        }

        // The distance from the pen to the nearest point of the segment.
        dx = (double)(x1 - x0);
        dy = (double)(y1 - y0);
        len2 = ((dx * dx) + (dy * dy));
        t = 0.0;
        if( len2 > 0.0 )
        {
            t = ((((pP->x * 16.0) - x0) * dx) + (((pP->y * 16.0) - y0) * dy)) / len2;
            t = ((t < 0.0) ? 0.0 : ((t > 1.0) ? 1.0 : t));
        }
        ex = ((x0 + (t * dx)) - (pP->x * 16.0));
        ey = ((y0 + (t * dy)) - (pP->y * 16.0));
        ap = (pP->aperture * 16.0);
        if( ((ex * ex) + (ey * ey)) <= (ap * ap) )
        {
            rdP->lps1 = true;
            updateCks(rdP);
            initiateBreak(CHAN_PEN);
            return;
        }
    }
}

// Presents the lowest numbered keyboard with a key ready, asking for a keyboard break, when no
// key is waiting for rkb (p31).
static void
stepKeyboards(Read *rdP, uint64_t now)
{
int k;

    if( rdP->presented )
    {
        return;
    }

    for( k = 1; k <= CONSOLES; ++k )
    {
        if( (rdP->keyboards[k].count > 0) && (readyAt(&rdP->keyboards[k]) <= now) )
        {
            rdP->presented = k;
            initiateBreak(CHAN_KEYBOARD);
            return;
        }
    }
}

// Returns when a keyboard's next key reaches the multiplexer, when pressed, the keyboard unlocked,
// and the 5 ms contact bounce timing passed (p31).
// Notes:
// - A key pressed while the keyboard is locked is held.
//  The solenoid lock kept the key from being pressed at all, which a client's keyboard cannot do.
static uint64_t
readyAt(const Keyboard *kbP)
{
uint64_t at;

    at = kbP->queue[kbP->head].at;
    if( kbP->unlockAt > at )
    {
        at = kbP->unlockAt;
    }

    return( at + DEBOUNCE_NS );
}

// Accepts new clients, takes what each has sent and sends whatis queued for each.
static void
serveSockets(Read *rdP, uint64_t now)
{
Client *cP;
int i;

    if( rdP->listenFd < 0 )
    {
        return;
    }

    acceptClients(rdP);
    for( i = 0; i < MAX_CLIENTS; ++i )
    {
        cP = &rdP->clients[i];
        if( cP->fd < 0 )
        {
            continue;
        }

        if( !cP->closing )
        {
            readClient(rdP, cP, now);
        }

        if( cP->fd >= 0 )
        {
            flushClient(cP);
            if( cP->closing && (cP->outLen == 0) )
            {
                dropClient(rdP, cP);
            }
        }
    }
}

// Accepts every waiting connection into a free slot, closing any there is no slot for.
static void
acceptClients(Read *rdP)
{
Client *cP;
int fd;
int one;
int i;

    while( (fd = accept4(rdP->listenFd, NULL, NULL, SOCK_NONBLOCK)) >= 0 )
    {
        cP = NULL;
        for( i = 0; i < MAX_CLIENTS; ++i )
        {
            if( rdP->clients[i].fd < 0 )
            {
                cP = &rdP->clients[i];
                break;
            }
        }

        if( !cP )
        {
            close(fd);
            continue;
        }

        one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        memset(cP, 0, sizeof(*cP));
        cP->fd = fd;
    }
}

// Reads what a client has sent and processes each complete message.
// A client that has closed or whose socket failed is dropped.
static void
readClient(Read *rdP, Client *cP, uint64_t now)
{
static const int lengths[4] = { 0, 2, 4, 5 };
uint32_t w[5];
ssize_t got;
int type;
int len;
int i;

    for( ;; )
    {
        got = recv(cP->fd, (cP->in + cP->inLen), (IN_MAX - cP->inLen), MSG_DONTWAIT);
        if( got == 0 )
        {
            dropClient(rdP, cP);
            return;
        }

        if( got < 0 )
        {
            if( (errno != EAGAIN) && (errno != EWOULDBLOCK) && (errno != EINTR) )
            {
                dropClient(rdP, cP);
                return;
            }
            break;
        }

        cP->inLen += (int)got;
        while( cP->inLen >= 4 )
        {
            type = (cP->in[0] | (cP->in[1] << 8) | (cP->in[2] << 16) | ((uint32_t)cP->in[3] << 24));
            if( (type < MSG_CLAIM) || (type > MSG_PEN) )
            {
                dropClient(rdP, cP);
                return;
            }

            len = lengths[type];
            if( cP->inLen < (len * 4) )
            {
                break;
            }

            for( i = 0; i < len; ++i )
            {
                w[i] = (cP->in[i * 4] | (cP->in[(i * 4) + 1] << 8) | (cP->in[(i * 4) + 2] << 16) |
                    ((uint32_t)cP->in[(i * 4) + 3] << 24));
            }

            memmove(cP->in, (cP->in + (len * 4)), (cP->inLen - (len * 4)));
            cP->inLen -= (len * 4);
            message(rdP, cP, w, now);
            if( (cP->fd < 0) || cP->closing )
            {
                return;
            }
        }
    }
}

// Processes one message from a client.
static void
message(Read *rdP, Client *cP, const uint32_t *wP, uint64_t now)
{
uint32_t answer[2];
Keyboard *kbP;
Key *kP;
Pen *pP;
int console;
int i;

    switch( wP[0] )
    {
    case MSG_CLAIM:
        console = (int)wP[1];
        if( cP->console )
        {
            return;
        }

        answer[0] = MSG_REFUSE;
        if( (console < 1) || (console > CONSOLES) )
        {
            answer[1] = REFUSE_NUMBER;
            queueWords(cP, answer, 2);
            cP->closing = true;
            return;
        }

        for( i = 0; i < MAX_CLIENTS; ++i )
        {
            if( (rdP->clients[i].fd >= 0) && (rdP->clients[i].console == console) )
            {
                answer[1] = REFUSE_TAKEN;
                queueWords(cP, answer, 2);
                cP->closing = true;
                return;
            }
        }

        cP->console = console;
        answer[0] = MSG_ACCEPT;
        answer[1] = console;
        queueWords(cP, answer, 2);
        return;

    case MSG_KEY:
        if( !cP->console )
        {
            return;
        }

        kbP = &rdP->keyboards[cP->console];
        if( kbP->count >= KEY_QUEUE )
        {
            return;
        }

        kP = &kbP->queue[(kbP->head + kbP->count) % KEY_QUEUE];
        kP->code = (wP[1] & 077);
        kP->left = (wP[2] ? 1 : 0);
        kP->right = (wP[3] ? 1 : 0);
        kP->at = now;
        ++kbP->count;
        return;

    case MSG_PEN:
        if( !cP->console )
        {
            return;
        }

        pP = &rdP->pens[cP->console];
        pP->x = (int32_t)wP[1];
        pP->y = (int32_t)wP[2];
        pP->atScreen = ((wP[3] & PEN_AT_SCREEN) != 0);
        pP->switchOn = ((wP[3] & PEN_SWITCH) != 0);
        pP->aperture = ((wP[4] > 0) && (wP[4] < 512)) ? (int)wP[4] : DEF_APERTURE;
        return;
    }
}

// Sends as much of a client's buffer as its socket can take.
static void
flushClient(Client *cP)
{
ssize_t sent;

    while( cP->outLen > 0 )
    {
        sent = send(cP->fd, cP->out, cP->outLen, (MSG_DONTWAIT | MSG_NOSIGNAL));
        if( sent <= 0 )
        {
            return;
        }

        memmove(cP->out, (cP->out + sent), (cP->outLen - sent));
        cP->outLen -= (int)sent;
    }
}

// Closes a client and frees its slot.
// Its console's lightpen marker is no longer displayed.
static void
dropClient(Read *rdP, Client *cP)
{
    if( cP->console )
    {
        rdP->pens[cP->console].atScreen = false;
        rdP->pens[cP->console].switchOn = false;
    }

    close(cP->fd);
    cP->fd = -1;
    cP->console = 0;
    cP->inLen = 0;
    cP->outLen = 0;
    cP->closing = false;
}

// Queues a message for every client whose console is in the mask, bit n for console n.
static void
sendTo(Read *rdP, unsigned consoles, const uint32_t *wP, int n)
{
Client *cP;
int i;

    for( i = 0; i < MAX_CLIENTS; ++i )
    {
        cP = &rdP->clients[i];
        if( (cP->fd >= 0) && cP->console && !cP->closing && (consoles & (1u << cP->console)) )
        {
            queueWords(cP, wP, n);
        }
    }
}

// Appends a complete message to a client's buffer, little-endian, or drops it when the buffer has
// no room so a client that falls behind loses data and never stops the emulator.
static void
queueWords(Client *cP, const uint32_t *wP, int n)
{
unsigned char *p;
int i;

    if( (cP->outLen + (n * 4)) > OUT_MAX )
    {
        ++cP->dropped;
        return;
    }

    p = (cP->out + cP->outLen);
    for( i = 0; i < n; ++i )
    {
        p[(i * 4)] = (wP[i] & 0377);
        p[(i * 4) + 1] = ((wP[i] >> 8) & 0377);
        p[(i * 4) + 2] = ((wP[i] >> 16) & 0377);
        p[(i * 4) + 3] = ((wP[i] >> 24) & 0377);
    }
    cP->outLen += (n * 4);
}
