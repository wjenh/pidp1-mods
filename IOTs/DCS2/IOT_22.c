/*
 * This is a new implementation of the original Type 30 Data Control System using sockets instead of
 * serial connections. It keeps the general spirit of the original but modernized.
 * Some additional features have been added to deal with sockets.
 *
 * 14-Nov-2025 wje initial version, updates until 18-Jun-2026 were not recorded
 * 18-Jun-2026 wje rework client mode, now works correctly
 * 3-Jul-2026 wje add a safety check for ioctl
 * 4-Jul-2026 wje (Claude) - handle a short send() of the CR/LF pair in TCC/TCB
 *    instead of silently dropping the un-sent byte
 * 15-Jul-2026 wje (Claude) - expand bit 0 into full telnet mode.
 * 13-Sep-2026 wje (Claude) - add modify-channel support, varius bug fixed.
 *    Add scb modify request, type 0, general, echo and the interrupt settings.
 *    Bytes 0200-0377 are read correctly where char is signed (x86).
 * 15-Sep-2026 wje (Claude) - beter telnet negotiation added, telnet state reset on a connection open.
 * 15-Sep-2026 wje (Claude) - telnet mode now follows the standard for a bare CR.
 * 29-Sep-2026 wje (Claude) - polling is a simtime deadline on the device time base, not a
 *    count of executed cycles so it also runs while the machine is halted, every 100 us while
 *    a line is connected, and every 5 ms while none is.
 * 22-Nov-2026 wje (Claude) - a command with bit 6 set completes only when the program sets bit 5, i.
 *    Bit 6 is part of some commands, not a request for a completion pulse.
 *    Bits 5 and 6 together, as in rcs i, no longer hang.
 *    Every rwe arms its completion, rwe i waits for an event, a bare rwe returns and ioh must be used.
 * 22-Nov-2026 wje (Claude) - a command given with i completes at once even while a bare rwe's
 *    completion is pending; only rwe's own completion waits for an event.
 * 24-Nov-2026 Claude - rpc counts the bytes the channel holds as well as the socket's, so a
 *    character rcs reports ready is counted.
 * 27-Nov-2026 Claude/wje - rcs bits 7-9 show the channel's own interrupt, not the last
 *    channel to interrupt.
 *    A character still waiting after rci will set its flag again.
 * 14-Dec-2026 wje clean up the comments and code
 * 15-Dec-2026 Claude/wje - a client's hang-up no longer discards pending characters.
 *    The channel stays connected until the program has read the last character or 10 s pass without a read,
 *    Any outgoing characters are dropped, including automatic echos.
 *    A server channel accepts a new connection only after the program has seen the close.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "iotHandler.h"
#include "flexlib.h"

#define NUM_CHANS   8       // the more chans, the higher the polling overhead
#define SERVER_BACKLOG  4   // number of incoming connect requests we queue

//#define DOLOGGING
#include "iotLogger.h"

#define getFullAddress(pdp1P, addr) &(CORE(pdp1P)[(pdp1P->ema | (addr & 07777))%MAXMEM])
#define isTrue(f, t) (((f) & (t)) == (t))
#define hasChar(cP) (((cP->control_flags & CNTL_FLEX) && cP->flexo_rcv_pushback) || (cP->control_flags & CNTL_RREADY))
#define hasRcvPushback(cP) ((cP->control_flags & CNTL_FLEX) && cP->flexo_rcv_pushback)

#define CKS_CHAN_FLAG 02    // cks bit 16, channel locked

// Used in the flexo (actually concise) conversions, these are the flex lower/upper shift characters
#define CUNSHIFT   072
#define CSHIFT     074
#define FLEX_SPACE 000
// And the no-char-on-read marker
#define FLEX_NCHAR 013
#define ASCII_NCHAR 077
// We use 076 to indicate an error, it's not a Concise or Flex character
#define FLEX_ERR 076
// No character available on a read, or no flex->ascii translation on write, including shift codes
#define NONE -1

// No character available on a read, socket error
#define FAIL -2

// The original commands
#define RCH     000
#define RRC     001
#define RCR     010
#define RSC     011
#define TCB     040
#define SSB     041
#define TCC     050

// A command code with this bit has the instruction's bit 6 (004000) in it.
#define CMD_B6  040

// The instruction's bit 5 (010000), the in-out wait: the program's i.
#define IOT_B5  010000

// The extended commands
#define SCB     042
#define RLE     043
#define RPC     044
#define RCI     045
#define RIC     046
#define RCS     047
#define RWE     051
#define ROC     052
#define RES     053
#define RXL     054

// scb requests, IO bits 2-5 shifted down by 12.
// More than one bit set is an invalid command.
#define SCBCLEAR    0
#define SCBOPEN     1
#define SCBREBIND   2
#define SCBRESET    4
#define SCBMODIFY   010

// Control flags in the Channel structure.
// The 6 lowest also match the channel status bits.
#define CNTL_OPEN       0000001 // channel is open and in use
#define CNTL_SERVER     0000002 // this connection is a server, else a client
#define CNTL_CONNECTED  0000004 // a connection has been requested and established with the remote end
#define CNTL_TFULL      0000010 // the connection can't take more data
#define CNTL_RREADY     0000020 // there is input to be read
#define CNTL_CONNERR    0000040 // a socket error of some kind occurred
                     // 0000100    SBS
                     // 0000200    SBS
                     // 0000400    SBS
                     // 0001000    SBS
#define CNTL_LOST       0002000 // the remote end closed the connection

// These are common with bits in the control request word 0
#define CNTL_IE         0004000 // enable interrupts, SBS chan in REQ_SBS bits
#define CNTL_IOR        0010000 // interrupt on received characters ready or transmit buffer not full
#define CNTL_IOE        0020000 // interrupt on error including tbuf full
#define CNTL_IOC        0040000 // interrupt on connect, connection lost
#define CNTL_ECHO       0100000 // echo input to output
#define CNTL_FLEX       0200000 // Concise<->ascii translation is enabled
#define CNTL_TELNET     0400000 // telnet mode, cr/lf framing both ways plus limited IAC handling

// The reset mask is the bits we should clear when a channel is opened, in case there were leftovers
#define CNTL_RESET_MASK     (CNTL_LOST | CNTL_CONNERR | CNTL_TFULL | CNTL_RREADY)
#define CNTL_COMMON_MASK    0374000 // mask for the common bits with rcs

// The control flags a type 0 modify request replaces, see modifyChannel().
// Telnet, Flexo, server/client and the state bits cannot be modified.
#define CNTL_MODIFY_MASK    (CNTL_ECHO | CNTL_IOC | CNTL_IOE | CNTL_IOR | CNTL_IE)

#define RQST_TELNET         0400000 // telnet mode bit in the scb control word
#define RQST_FLEX           0200000 // etc
#define RQST_ECHO           0100000
#define RQST_IOC            0040000
#define RQST_IOE            0020000
#define RQST_IOR            0010000
#define RQST_IE             0004000
#define RQST_SRV            0000100

// Request fields in word 0 of a channel control request not used above
#define REQ_CHAN_MSK    0000077
#define REQ_SBS_MSK     0003600
#define REQ_SBS_SHIFT   7

// Word 0 of a modification request block: bits 0-1 are the modification type.
// The flag and channel bits of type 0 are in the same places as in a channel request.
#define MOD_TYPE_MSK        0600000
#define MOD_TYPE_GENERAL    0000000 // type 0, echo and the interrupt settings

// Statis bits we return in the IO register
#define STATUS_OPEN         0000001     // keep the first 6 aligned with the first 6 CNTL flags
#define STATUS_SERVER       0000002
#define STATUS_CONNECTED    0000004
#define STATUS_FULL         0000010     // transmit buffer full
#define STATUS_READ         0000020     // at least one character ready to read
#define STATUS_SOCKET       0000040     // a socket error of some kind happened

#define STATUS_LOST         0000100     // remote end closed the connection
#define STATUS_IE           0000200     // interrupts are enabled
#define STATUS_IOR          0000400     // interrupted because a character was received
#define STATUS_IOE          0001000     // interrupted because the transmit buffer is full or other error
#define STATUS_IOC          0002000     // interrupted because connection was opened or closed
#define STATUS_CHAN         0004000     // is current channel

// Error codes we return in the IO register
// The error word: bit 0 error, bit 1 no character, bit 2 transmit buffer full,
// bit 3 errno present, bits 6-13 the low 8 bits of errno, bits 14-17 the DCS2 code.
// Build an errno word as IO_ERR_FLAG | IO_ERR_ERRNO | code | ((errno & 0377) << 4).
#define IO_ERR_FLAG         0400000 // bit 0, set for every error, and with bit 1 or bit 2 for those two conditions
#define IO_ERR_NOCHAR       0200000 // bit 1, if set a read returned no characters
#define IO_ERR_FULL         0100000 // bit 2, if set a send could not send all characters
#define IO_ERR_ERRNO        0040000 // bit 3, if set bits 6-13 contain a Linux errno

#define IO_ERR_NOTOPEN      0000001 // operation attempted on an unopened channel
#define IO_ERR_OPEN         0000002 // unallowed operation attempted on an open channel
#define IO_ERR_CHAN         0000003 // invalid channel number, exceeds NUM_CHANS
#define IO_ERR_NOTSERVER    0000004 // a server-specific command was issued on a non-server channel
#define IO_ERR_ILLEGAL      0000005 // illegal command, a request with invalid options was issued
#define IO_ERR_SOCKET       0000006 // server or client socket open failed or a socket operation failed
#define IO_ERR_BIND         0000007 // server bind to port failed
#define IO_ERR_NOCURRENT    0000010 // rch, rcr, tcb, or tcc done but no current channel and no wait
#define IO_ERR_LOST         0000011 // the remote end closed the connection
#define IO_ERR_EPOLL        0000012 // epoll() returned an error
#define IO_ERR_NOTCONNECTED 0000013 // no client connection

// This is used with epoll() to mark the type of poll entry
#define EP_SERVER       0100000

// Telnet protocol bytes (RFC 854) needed for the limited IAC support telnet mode provides.
// Only the options the greeting offers are negotiated (see negotiateOption()),
// every other option is refused cleanly, and the framing is parsed so it never
// reaches the program.
#define TN_SE           240
#define TN_NOP          241
#define TN_BRK          243
#define TN_IP           244
#define TN_AO           245
#define TN_AYT          246
#define TN_EC           247
#define TN_EL           248
#define TN_GA           249
#define TN_SB           250
#define TN_WILL         251
#define TN_WONT         252
#define TN_DO           253
#define TN_DONT         254
#define TN_IAC          255

// Telnet options used by sendTelnetGreeting()'s canned character-mode request,
// ECHO and SGA are also the ones negotiateOption() negotiates.
#define TELOPT_ECHO     1
#define TELOPT_SGA      3
#define TELOPT_LINEMODE 34

// The state of one option the greeting offers, a cut-down RFC 1143 Q method.
// The WANTNO states are not needed, DCS2 never asks for an option to be turned off.
#define TNQ_NO          0   // off, and not asked for
#define TNQ_WANTYES     1   // DCS2 asked for it (the greeting), no answer yet
#define TNQ_YES         2   // on, both ends agreed

// telnet_rstate values, incoming IAC parser state, resumable across getChar() calls
// since a non-blocking recv() can run dry mid-sequence.
#define TNS_DATA        0   // ordinary data, not inside any telnet sequence
#define TNS_IAC         1   // saw IAC, waiting for the command byte
#define TNS_OPT         2   // saw WILL/WONT/DO/DONT, waiting for the option byte
#define TNS_SUBNEG      3   // inside IAC SB ... , discarding until IAC SE
#define TNS_SUBNEG_IAC  4   // inside a subnegotiation, just saw IAC, SE ends it, else escaped byte

// These are flags in the IO register for RXL
#define RXL_FLEX            0400000
#define RXL_CHANGE          0001000
#define RXL_SHIFTED         0000400

typedef struct
{
int port;                   // the inet port assigned
int primary_fd;             // the server fd, from socket()
int count;                  // count of number of channels using this port
} PortMap, *PortMapP;

typedef struct
{
int chan_no;                // our channel number, for convenience
int chan_fd;                // the fd for the connection associated with this channel, -1 if not open
bool interrupt_issued;      // this chan requested an interrupt
int interrupts_in_process;  // the or of the CNTL_Ixx bit for interrupts in process
int interrupts_queued;      // pending interrupts, or of the CNTL_Ixx bits
int last_err;               // the last error value for this channel, 0 for none, reset by rce.
int control_flags;          // CNTL_x values, or'd
int sbs_chan;               // only if interrupts allowed for this channel
PortMapP primaryPortP;      // if a server channel, the port map entry associated with it
struct sockaddr_in address; // who we're talking to for a client channel
int flexo_snd_shift;        // we're doing flexo translation and a shift code is in effect on the sending side
int flexo_rcv_shift;        // we're doing flexo translation and a shift code is in effect on the receiving side
int flexo_rcv_pushback;     // we got a case change and returned a shift char, this is the pending real char
char pendingBuf[2];         // un-sent tail byte(s) from a short send(), e.g. a split CR/LF pair
int pendingLen;             // valid byte count in pendingBuf, 0 if nothing is queued
int telnet_rstate;          // TNS_x, incoming telnet IAC parser state
int telnet_opt_cmd;         // TN_WILL/WONT/DO/DONT received, waiting for its option byte (TNS_OPT)
bool crlf_stash_valid;      // true if crlf_stash holds a data byte taken but not yet delivered, not yet echoed
int crlf_stash;             // stashed data-plane byte bumped by a cr/lf lookahead
bool telnet_negotiating;    // this connection was sent the greeting, its offered options are being negotiated
int telnet_us_echo;         // TNQ_x, DCS2's ECHO option
int telnet_us_sga;          // TNQ_x, DCS2's SGA option
int telnet_him_sga;         // TNQ_x, the client's SGA option
bool telnet_after_cr;       // the last data byte telnetFilter() passed was a CR, so a NUL now is its CR NUL
bool draining;              // the client has hung up and what it sent is still being read, see beginDrain()
bool close_unseen;          // a client's close the program has not seen yet, the next client waits
uint64_t drain_deadline;    // device time, ns, at which the drain or the close_unseen hold gives up
} Channel, *ChannelP;

static bool initialized;    // we have been started
static int epoll_fd = -1;   // used by epoll()
static int last_error;      // error from the last failed command regardless of channel

// The poll interval, on the device time base: often while a line is connected, rarely while
// none is (the owner, 28-Sep-2026), so an idle DCS2 costs 200 epoll_wait() calls a second, not 10,000.
// A new client or a client line still connecting is seen within 5 ms.
#define POLL_CONNECTED_NS   USTONS(100)
#define POLL_IDLE_NS        MSTONS(5)

// How long a client's last characters wait for the program to read them after the client hangs
// up, counted from the last character made available, and how long a server channel holds its next
// client for a close the program has not yet seen.
// If the timeout is reached, pending characters are discarded and the channel closed.
#define DRAIN_TIMEOUT_NS    MSTONS(10000)

static int cur_chan = -1;       // which channel is currently selected, -1 for none
static bool cur_chan_locked;
static int send_chan = -1;      // if one was selected by ssb
static int last_intr_chan = -1; // last channel that interrupted
static bool need_general_completion = false;    // need a completion pulse for a non-channel-specific operation

static Channel channels[NUM_CHANS];
static PortMap ports[NUM_CHANS];            // we will never have more ports than channels
struct epoll_event events[NUM_CHANS * 2];   // could be twice as many if all are unique server channels

Word manageChannelBlock(PDP1P , int);
void resetChannel(PDP1P , ChannelP);
PortMapP assignPort(PDP1P , int);
void releasePort(PortMapP);
void forceReleasePorts(void);
void closeRemoteSocket(ChannelP, int);
void releaseChannel(PDP1P );
bool canPost(PDP1P , ChannelP, int);
void postInterrupt(ChannelP, int);
void postHeldInterrupts(PDP1P);
void modifyChannel(ChannelP, int);
int getChar(ChannelP);
int telnetFilter(ChannelP, unsigned char);
int getDataByte(ChannelP, bool);
int getCollapsedByte(ChannelP);
void echoByte(ChannelP, int);
void sendTelnetGreeting(ChannelP);
void sendTelnetCommand(ChannelP, int, int);
void negotiateOption(ChannelP, int, int);
void clearConnectionState(ChannelP);
void armPoll(void);
void presentChar(PDP1P, ChannelP);
void beginDrain(ChannelP);
bool drainStep(PDP1P, ChannelP);
void finishDrain(PDP1P, ChannelP, bool);
void holdNextCaller(ChannelP);

extern int flexToAscii(char, int *);
extern char asciiToFlex(char, int *);

// Called when the emulator transitions to run state.
// Performs a full IOT state reset so that each new program run begins with a clean slate,
// regardless of how the previous run ended.
// Without this, stale state such as need_general_completion, open channel fds, or a
// pending SBS break from a previous run can corrupt the next program's execution.
void
iotStart()
{
int i;
ChannelP chanP;

    iotLog("DCS2 iotStart\n");

    if( initialized )
    {
        iotPollCancel();

        for( i = 0; i < NUM_CHANS; ++i )
        {
            chanP = &channels[i];
            if( (chanP->control_flags & CNTL_OPEN) && chanP->chan_fd != -1 )
            {
                epoll_ctl(epoll_fd, EPOLL_CTL_DEL, chanP->chan_fd, 0);
                shutdown(chanP->chan_fd, SHUT_WR);
                close(chanP->chan_fd);
            }
            memset(chanP, 0, sizeof(Channel));
            chanP->chan_no = i;
            chanP->chan_fd = -1;
        }

        forceReleasePorts();

        if( epoll_fd != -1 )
        {
            close(epoll_fd);
            epoll_fd = -1;
        }

        last_error = 0;
        last_intr_chan = -1;
        cur_chan = -1;
        cur_chan_locked = false;
        send_chan = -1;
        need_general_completion = false;
        initialized = false;

        iotCloseLog();
    }
}

void
iotStop()
{
    iotLog("DCS2 iotStop\n");
    iotCloseLog();
}

int
iotHandler(PDP1P pdp1P, int dev, int pulse, int completion)
{
int i, j;
int cmd;
int ich;
int err;                                // errno saved before anything else can change it
bool clear_io;                          // bit 02000 was set, used by rcr and rch
ChannelP chanP;
struct epoll_event event;
char wbuf[8];

    if( pulse )
    {
        return(1);                  // only during TP7
    }

    if( !initialized )
    {
        iotLog("DCS2 initialized\n");

        if( (epoll_fd = epoll_create(1)) < 0 )
        {
            last_error = IO(pdp1P) = IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_EPOLL | ((errno & 0377) << 4);
            return(1);
        }

        armPoll();

        for( i = 0; i < NUM_CHANS; ++i )
        {
            chanP = &channels[i];
            chanP->chan_no = i;
            chanP->chan_fd = -1;
        }

        send_chan = -1;
        cur_chan = -1;
        need_general_completion = false;
        initialized = true;
    }

    cmd = (MB(pdp1P) >> 6) & 077;       // see what operation we do
    clear_io = cmd & 020;
    cmd &= ~020;
    chanP = 0;

    // Bit 6 is part of this command's code, so the CPU's completion request says only that
    // the program gave the command.
    // A completion given then would end a wait that a sequence break interrupted,
    // so only the program's own i asks for one and it ends the i's wait.
    if( cmd & CMD_B6 )
    {
        completion = ((MB(pdp1P) & IOT_B5) != 0);
    }

    switch( cmd )                       // see what operation we do
    {
    case RCH:                           // single read
    case RCR:
        if( (cur_chan != -1) && cur_chan_locked )
        {
            chanP = &channels[cur_chan];

            // Clear the bits that will receive the character, the low 6 bits in Flexo
            // mode, else the low 8, and keep the rest so a program can build a word up
            // a character at a time.
            if( clear_io )
            {
                IO(pdp1P) = 0;
            }
            else
            {
                IO(pdp1P) &= ~((chanP->control_flags & CNTL_FLEX)?077:0377);
            }

            // NONE unless getChar() says otherwise.
            // When hasChar() is false getChar() is never called, so without this the
            // test for FAIL below would read an uninitialized ich.
            ich = NONE;

            if( hasRcvPushback(chanP) )
            {
                ich = getChar(chanP);
                chanP->control_flags |= CNTL_RREADY;    // just to be sure
            }
            else if( !hasChar(chanP)  || ((ich = getChar(chanP)) < 0) )
            {
                // A read that returns the lost error shows the program the close.
                if( ich == FAIL )
                {
                    chanP->close_unseen = false;
                }

                // no char or error, set flag bits for binary, FLEX_NCHAR or FLEX_ERR if Flex mode
                if( chanP->control_flags & CNTL_FLEX )
                {
                    ich = (ich == FAIL)?FLEX_ERR:FLEX_NCHAR;
                }
                else if( ich == FAIL )
                {
                    // Connection lost: bit 0 and the error code, and bit 1 cleared since
                    // this is an error, not the no-character condition.
                    IO(pdp1P) &= ~IO_ERR_NOCHAR;
                    ich = IO_ERR_FLAG | IO_ERR_LOST;
                }
                else
                {
                    ich = IO_ERR_FLAG | IO_ERR_NOCHAR;
                }
            }

            // getChar() might have added pushback, or getCollapsedByte()'s
            // cr/lf lookahead might have already pulled the next real byte off the wire
            // and stashed it in crlf_stash because it turned out not to be part of this line ending.
            // Either way there is a character ready now with no
            // further socket event ever going to arrive for it, so RREADY must stay set.
            if( !hasRcvPushback(chanP) && !chanP->crlf_stash_valid )
            {
                chanP->control_flags &= ~CNTL_RREADY;   // will be reset in poll loop
            }

            IO(pdp1P) |= ich;
        }
        else
        {
            // No active channel, return an error.
            last_error = IO(pdp1P) = IO_ERR_FLAG | IO_ERR_NOCURRENT;
        }

        if( cmd == RCR )
        {
            releaseChannel(pdp1P);
            CKS(pdp1P) &= ~CKS_CHAN_FLAG;
        }
        break;

    case RRC:                                   // get current channel number, if any
        // Only the error is recorded for rle, a channel number is not an error.
        if( cur_chan == -1 )
        {
            last_error = IO(pdp1P) = (IO_ERR_FLAG | IO_ERR_NOCURRENT);
        }
        else
        {
            IO(pdp1P) = cur_chan;
        }
        break;

    case RSC:                                   // release current channel, if any
        IO(pdp1P) = 0;
        releaseChannel(pdp1P);
        break;

    case TCB:                                   // single write to send chan, if none, use current chan
        if( send_chan >= 0 )
        {
            chanP = &channels[send_chan];
        }
        else
        {
            iotLog("TCB no send_chan, using cur_chan\n");
            chanP = 0;
        }
        // fall into TCC
    case TCC:                                   // single write
        if( !chanP )
        {
            if( cur_chan < 0 )
            {
                iotLog("TCC/TCB has no channel assigned\n");
                last_error = IO(pdp1P) = IO_ERR_FLAG | IO_ERR_NOCURRENT;
                break;
            }
            else
            {
                chanP = &channels[cur_chan];
            }
        }

        if( !(chanP->control_flags & CNTL_CONNECTED) )
        {
            iotLog("TCC/TCB channel %d is not connected\n", cur_chan);
            last_error = IO(pdp1P) = IO_ERR_FLAG | IO_ERR_NOTCONNECTED;
            break;
        }

        if( chanP->chan_fd < 0 )
        {
            iotLog("TCC/TCB channel %d has no fd\n", cur_chan);
            last_error = IO(pdp1P) = IO_ERR_FLAG | IO_ERR_NOCURRENT;
            break;
        }

        // The client has hung up, so the character is dropped as if sent.
        // A send would only draw a reset from the client's end.
        if( chanP->draining )
        {
            IO(pdp1P) = 0;
            break;
        }

        if( chanP->control_flags & CNTL_TFULL )
        {
            // The buffer-full condition leaves the other IO bits, the character, alone,
            // and rle gets the condition with bits 3-17 0, as at the two sites below.
            iotLog("TCC/TCB has FULL on %d\n", cur_chan);
            IO(pdp1P) |= (IO_ERR_FLAG | IO_ERR_FULL);
            last_error = (IO_ERR_FLAG | IO_ERR_FULL);
        }
        else
        {
            if( chanP->control_flags & CNTL_FLEX )
            {
                ich = flexToAscii(IO(pdp1P) & 077, &(chanP->flexo_snd_shift));

                if( ich == NONE )
                {
                    break;                      // pretend we wrote something
                }
            }
            else
            {
                ich = IO(pdp1P) & 0xFF;
            }

            if( (ich == '\n') && (chanP->control_flags & CNTL_TELNET) )
            {
                wbuf[0] = '\r';
                wbuf[1] = ich;
                i = 2;
            }
            else if( (ich == '\r') && (chanP->control_flags & CNTL_TELNET) )
            {
                // RFC 854: a CR with no LF after it goes out as CR NUL.
                // DCS2 cannot know whether the program's next character is an LF, so
                // every CR gets its NUL, a CR then an LF go out as CR NUL CR LF.
                wbuf[0] = '\r';
                wbuf[1] = '\0';
                i = 2;
            }
            else if( (ich == TN_IAC) && (chanP->control_flags & CNTL_TELNET) )
            {
                // A literal 0377 data byte must be doubled on the wire so the
                // remote telnet layer doesn't mistake it for the start of a command.
                wbuf[0] = TN_IAC;
                wbuf[1] = TN_IAC;
                i = 2;
            }
            else
            {
                wbuf[0] = ich;
                i = 1;
            }

            j = send(chanP->chan_fd, wbuf, i, MSG_NOSIGNAL);
            err = errno;

            if( j < 0 )
            {
                if( err == EAGAIN )
                {
                    // Buffer full: IO keeps the character with bits 0 and 2 added,
                    // rle gets the condition alone, without the character.
                    iotLog("TCC/TCB got EAGAIN on %d\n", cur_chan);
                    chanP->control_flags |= CNTL_TFULL;
                    IO(pdp1P) |= (IO_ERR_FLAG | IO_ERR_FULL);
                    last_error = (IO_ERR_FLAG | IO_ERR_FULL);

                    if( canPost(pdp1P, chanP, CNTL_IOE) )
                    {
                        postInterrupt(chanP, CNTL_IOE);
                    }

                    // we now want notification when we can write again.
                    event.events = EPOLLIN | EPOLLOUT;
                    event.data.u32 = chanP->chan_no;
                    epoll_ctl(epoll_fd, EPOLL_CTL_MOD, chanP->chan_fd, &event);
                }
                else                    // an error, probably no remote anymore
                {
                    // The full error word, returned in IO as well, so the program
                    // does not get its own character back and take it for success.
                    iotLog("TCC/TCB errno %d on %d\n", err, cur_chan);
                    last_error = chanP->last_err = IO(pdp1P) =
                        (IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_SOCKET | ((err & 0377) << 4));
                    break;
                }
            }
            else if( j < i )
            {
                // Short send, e.g. the CR/LF pair from a CNTL_TELNET only got its '\r' onto the wire.
                // Report FULL exactly as the EAGAIN case above does, but also queue the un-sent tail so
                // iotDeadline() can flush it the next time EPOLLOUT fires.
                // Without this the tail byte would simply be lost.
                iotLog("TCC/TCB short send on %d, %d of %d bytes\n", cur_chan, j, i);

                memcpy(chanP->pendingBuf, wbuf + j, i - j);
                chanP->pendingLen = i - j;

                chanP->control_flags |= CNTL_TFULL;
                IO(pdp1P) |= (IO_ERR_FLAG | IO_ERR_FULL);
                last_error = (IO_ERR_FLAG | IO_ERR_FULL);

                if( canPost(pdp1P, chanP, CNTL_IOE) )
                {
                    postInterrupt(chanP, CNTL_IOE);
                }

                // we now want notification when we can write again.
                event.events = EPOLLIN | EPOLLOUT;
                event.data.u32 = chanP->chan_no;
                epoll_ctl(epoll_fd, EPOLL_CTL_MOD, chanP->chan_fd, &event);
            }
            else
            {
                IO(pdp1P) = 0 ;           // succeeded
            }
        }
        break;

    case SSB:                           // select a send channel
        i = IO(pdp1P) & 077;
        if( i >= NUM_CHANS )
        {
            // Replace IO, or'ing the code into the channel number garbles it.
            last_error = IO(pdp1P) = (IO_ERR_FLAG | IO_ERR_CHAN);
        }
        else
        {
            send_chan = i;
        }
        break;

    case SCB:                           // extended command, configure channel
        IO(pdp1P) = manageChannelBlock(pdp1P, IO(pdp1P));
        if( IO(pdp1P) & IO_ERR_FLAG )   // propagate error to last_error for RLE
            last_error = IO(pdp1P);
        break;

    case RLE:                           // extended command, get last error
        IO(pdp1P) = last_error;
        last_error = 0;
        break;

    case RPC:                           // extended command, get chars ready to read
        i = IO(pdp1P) & 077;            // the channel number

        if( i >= NUM_CHANS )
        {
            last_error = IO(pdp1P) = IO_ERR_FLAG | IO_ERR_CHAN;
        }
        else
        {
            chanP = &channels[i];
            if( chanP->chan_fd >= 0 )
            {
                ioctl(chanP->chan_fd, FIONREAD, &(IO(pdp1P)));
            }
            else
            {
                IO(pdp1P) = 0;
            }

            // Bytes already taken off the socket are still to be read: the poll's telnet peek or
            // the cr/lf lookahead keeps one, and a Flexo case change keeps the real character
            // behind the shift code it returned.
            if( chanP->crlf_stash_valid )
            {
                IO(pdp1P) += 1;
            }

            if( hasRcvPushback(chanP) )
            {
                IO(pdp1P) += 1;
            }
        }
        break;

    case RCI:                          // extended command, clear interrupt
        i = IO(pdp1P) & 077;
        if( i >= NUM_CHANS )
        {
            // Replace IO, or'ing the code into the channel number garbles it.
            last_error = IO(pdp1P) = (IO_ERR_FLAG | IO_ERR_CHAN);
        }
        else
        {
            chanP = &channels[i];

            // The in-progress state is cleared whether or not interrupts are enabled now,
            // a modify might have disabled them inside the interrupt routine.
            // Events held while the interrupt was in progress stay in interrupts_queued,
            // postHeldInterrupts() requests them as a new interrupt on the next poll.
            iotLog("RCI resetting interrupts for channel %d\n", i);

            chanP->interrupt_issued = false;
            chanP->interrupts_in_process = 0;

            // The program has looked at this channel since its client's close.
            chanP->close_unseen = false;

            if( last_intr_chan == i)
            {
                last_intr_chan = -1;
            }
        }
        break;

    case RIC:                           // extended command, get last chan that interrupted
        if( last_intr_chan == -1 )
        {
            IO(pdp1P) = 0100;
        }
        else
        {
            IO(pdp1P) = last_intr_chan;
        }
        break;

    case RCS:                           // get channel status
        i = IO(pdp1P) & 077;            // the channel number

        if( i >= NUM_CHANS )
        {
            last_error = IO(pdp1P) = (IO_ERR_FLAG | IO_ERR_CHAN);    // bad channel
        }
        else
        {
            chanP = &channels[i];
            IO(pdp1P) = chanP->control_flags & 077;     // be sure status and control flags say aligned!

            if( chanP->control_flags & CNTL_IE )
            {
                IO(pdp1P) |= STATUS_IE;
            }

            if( chanP->control_flags & CNTL_LOST )
            {
                IO(pdp1P) |= STATUS_LOST;
            }

            if( i == cur_chan )
            {
                IO(pdp1P) |= STATUS_CHAN;
            }

            // The flags are this channel's.
            // Two channels can request before an rcs, and a routine that
            // gives rci only where these bits indicate a break would never re-arm the first.
            // interrupts_in_process is non-zero only while the channel's interrupt is in
            // progress, rci clears it.
            if( chanP->interrupts_in_process & CNTL_IOR )
            {
                IO(pdp1P) |= STATUS_IOR;
            }

            if( chanP->interrupts_in_process & CNTL_IOE )
            {
                IO(pdp1P) |= STATUS_IOE;
            }

            if( chanP->interrupts_in_process & CNTL_IOC )
            {
                IO(pdp1P) |= STATUS_IOC;
            }

            // The status shows the close, so a server channel may take its next client.
            chanP->close_unseen = false;
        }
        break;

    case RWE:                           // wait for any event
        // Every rwe arms completion.
        iotLog("RWE called, wait %d, io %d\n", completion, IO(pdp1P));
        need_general_completion = true;
        break;

    case ROC:                           // override current channel
        i = IO(pdp1P) & 077;            // the channel number

        if( i >= NUM_CHANS )
        {
            last_error = IO(pdp1P) = (IO_ERR_FLAG | IO_ERR_CHAN);    // bad channel
        }
        else
        {
            chanP = &channels[i];
            if( !(chanP->control_flags & CNTL_OPEN) )
            {
                last_error = IO(pdp1P) = (IO_ERR_FLAG | IO_ERR_NOTOPEN);
            }
            else
            {
                cur_chan = i;
                cur_chan_locked = true;
                CKS(pdp1P) |= CKS_CHAN_FLAG;
                IO(pdp1P) = 0;
            }
        }
        break;

    case RES:                   // enable/disable sbs16
        i = !!pdp1P->sbs16;     // in case it wasn't just 1
        pdp1P->sbs16 = IO(pdp1P) & 1;
        IO(pdp1P) = i;
        break;

    case RXL:                   // translate to/from flexo and ascii
        i = IO(pdp1P) & RXL_SHIFTED;    // shift flag

        if( IO(pdp1P) & RXL_FLEX )      // flex->ascii
        {
            ich = flexToAscii(IO(pdp1P) & 077, &i);
            if( ich == NONE )
            {
                ich = ASCII_NCHAR;
            }
        }
        else
        {
            ich = asciiToFlex(IO(pdp1P) & 0377, &i);
            if( ich == NONE )
            {
                ich = FLEX_NCHAR;
            }
        }

        if( i )
        {
            i = RXL_SHIFTED;
        }

        if( (IO(pdp1P) & RXL_SHIFTED) != i )
        {
            IO(pdp1P) |= RXL_CHANGE;
        }
        else
        {
            IO(pdp1P) &= ~RXL_CHANGE;
        }

        IO(pdp1P) &= ~(RXL_SHIFTED | 0377);    // clear full 8-bit ASCII field
        IO(pdp1P) |= (i | ich);
        break;

    default:
        return(0);              // unknown
    }

    // Only rwe's completion waits, for an event.
    // A completion a bare rwe still has pending does not block this command's completion..
    if( completion && (cmd != RWE) )
    {
        IOCOMPLETE(pdp1P); // we are finished already, we don't block at all
    }

    return(1);
}

// Used to update channels, etc.
// Called at the deadline armPoll() set, running or halted, and arms the next.
void
iotDeadline(PDP1P pdp1P)
{
int i, j;
int data;
bool did_our_event;
ChannelP chanP;
PortMapP mapP;
struct epoll_event *eventP;
struct epoll_event event;

    if( epoll_fd < 0 )
    {
        return;                 // not initialized, or reset, there is nothing to poll
    }

    did_our_event = false;
    i = epoll_wait(epoll_fd, events, NUM_CHANS * 2, 0);

    if( i < 0 )
    {
        // -1 is an error, not a count.
        // EINTR is only a signal arriving, the next poll tries again.
        if( errno != EINTR )
        {
            last_error = (IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_EPOLL | ((errno & 0377) << 4));
        }
    }
    else if( i > 0 )
    {
        // We can have a connection request on server chans or data ready on client chans
        eventP = events;

        // One pass per event, eventP steps through the i events epoll_wait() returned.
        while( i-- )
        {
            data = eventP->data.u32;

            if( data & EP_SERVER )                  // connection request
            {
                data &= ~EP_SERVER;

                if( eventP->events & EPOLLIN )
                {
                    mapP = &ports[data];
                    // Find the first available channel that is associated with this map entry.
                    // A channel still draining its last client is connected, and one whose
                    // client's close the program has not seen is skipped, so the next client
                    // waits in the listen backlog.
                    // A client left waiting there is no event for the program, though the
                    // listen socket stays readable on every poll, so only an accept is one.
                    chanP = &channels[0];
                    for( j = 0; j++ < NUM_CHANS; ++chanP )
                    {
                        if( ((chanP->control_flags & (CNTL_SERVER | CNTL_CONNECTED)) == CNTL_SERVER) &&
                            (chanP->primaryPortP == mapP) && !chanP->close_unseen )
                        {
                            did_our_event = true;

                            // Open but not connected, means waiting for a connect
                            if( (chanP->chan_fd = accept(mapP->primary_fd, NULL, NULL)) < 0 )
                            {
                                // Hmm, not good.
                                chanP->control_flags |= CNTL_CONNERR;
                                last_error = chanP->last_err =
                                    IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_SOCKET | ((errno & 0377) << 4);
                                if( canPost(pdp1P, chanP, CNTL_IOE) )
                                {
                                    iotLog("Posting IOE %o on chan %d\n", last_error, chanP->chan_no);
                                    postInterrupt(chanP, CNTL_IOE);
                                }
                            }
                            else
                            {
                                // A server channel takes its next client without being reset,
                                // so nothing the previous client left behind may carry over.
                                clearConnectionState(chanP);

                                chanP->control_flags |= CNTL_CONNECTED;
                                chanP->control_flags &= ~CNTL_RESET_MASK;

                                j = fcntl(chanP->chan_fd, F_GETFL, 0);
                                j |= O_NONBLOCK | O_RDWR;
                                fcntl(chanP->chan_fd, F_SETFL, j);

                                event.events = EPOLLIN | EPOLLRDHUP;    // EPOLLRDHUP detects orderly close
                                event.data.u32 = chanP->chan_no;
                                j = epoll_ctl(epoll_fd, EPOLL_CTL_ADD, chanP->chan_fd, &event);

                                iotLog("Client connected to channel %d\n", chanP->chan_no);

                                if( chanP->control_flags & CNTL_TELNET )
                                {
                                    sendTelnetGreeting(chanP);
                                }

                                if( canPost(pdp1P, chanP, CNTL_IOC) )
                                {
                                    iotLog("Posting IOC connected on chan %d\n",chanP->chan_no);
                                    postInterrupt(chanP, CNTL_IOC);
                                }
                            }
                            break;
                        }
                    }
                }
            }
            else
            {
                // data will be our channel number
                chanP = &channels[data];

                if( eventP->events & EPOLLIN )             // data ready on chan or a connect is pending
                {
                    did_our_event = true;
                    if( chanP->control_flags & CNTL_CONNECTED )
                    {
                        if( eventP->events & EPOLLRDHUP )
                        {
                            // Orderly remote shutdown, FIN received.
                            // On Linux, EPOLLIN | EPOLLRDHUP fires together when the peer calls close().
                            // What the client sent before the FIN is still in the socket,
                            // so the channel drains it and the close is reported after the
                            // program has read the last character.
                            beginDrain(chanP);
                        }
                        else
                        {
                        bool haveRealData;
                        int peeked;

                            haveRealData = true;

                            if( chanP->control_flags & CNTL_TELNET )
                            {
                                // In telnet mode, EPOLLIN can fire purely because option
                                // negotiation or other IAC framing arrived.
                                // getDataByte() strips that and sends any negotiation replies internally
                                // and may find no real character behind it yet.
                                // Peek now so CNTL_RREADY still only reports a real character
                                // is actually available.
                                // The peek does not deliver the byte, so it is not echoed here,
                                // it is echoed when the program reads it.
                                peeked = getDataByte(chanP, false);

                                if( peeked == FAIL )
                                {
                                    // Connection died while draining -- closeRemoteSocket()
                                    // already updated chanP; report it the same way the
                                    // sibling RDHUP/HUP/ERR branches do.
                                    haveRealData = false;

                                    if( canPost(pdp1P, chanP, CNTL_IOC) )
                                    {
                                        iotLog("Posting IOC connection lost draining telnet "
                                            "framing on chan %d\n", chanP->chan_no);
                                        postInterrupt(chanP, CNTL_IOC);
                                    }
                                }
                                else if( peeked == NONE )
                                {
                                    // Nothing real behind the protocol bytes yet.
                                    haveRealData = false;
                                }
                                else
                                {
                                    // A real byte is waiting, stash it so getChar() returns
                                    // this byte next time instead of re-reading the socket.
                                    // It has not been echoed, getDataByte() echoes it on delivery.
                                    chanP->crlf_stash = peeked;
                                    chanP->crlf_stash_valid = true;
                                }
                            }

                            if( haveRealData )
                            {
                                presentChar(pdp1P, chanP);
                            }
                        }
                    }
                    else
                    {
                        chanP->control_flags |= CNTL_CONNECTED;
                        chanP->control_flags &= ~CNTL_RESET_MASK;
                        if( canPost(pdp1P, chanP, CNTL_IOC) )
                        {
                            iotLog("Posting IOC connected on chan %d\n",chanP->chan_no);
                            postInterrupt(chanP, CNTL_IOC);
                        }
                    }
                }
                else if( eventP->events & EPOLLOUT )    // transmit buffer not full, or client connect() completed
                {
                struct epoll_event newEvent;
                int soErr;
                socklen_t soErrLen;

                    did_our_event = true;

                    if( !(chanP->control_flags & CNTL_CONNECTED) &&
                        !(chanP->control_flags & CNTL_SERVER) )
                    {
                        // Non-blocking connect() completion for a client channel.
                        // EPOLLOUT fires when the connection is established or fails.
                        // Use getsockopt(SO_ERROR) to determine which.
                        soErr = 0;
                        soErrLen = sizeof(soErr);
                        getsockopt(chanP->chan_fd, SOL_SOCKET, SO_ERROR, &soErr, &soErrLen);

                        if( soErr == 0 )
                        {
                            // Connection established successfully.
                            chanP->control_flags |= CNTL_CONNECTED;
                            chanP->control_flags &= ~CNTL_RESET_MASK;

                            // Switch to EPOLLIN | EPOLLRDHUP; EPOLLOUT re-enabled on buffer full.
                            newEvent.events = EPOLLIN | EPOLLRDHUP;
                            newEvent.data.u32 = chanP->chan_no;
                            epoll_ctl(epoll_fd, EPOLL_CTL_MOD, chanP->chan_fd, &newEvent);

                            iotLog("Client channel %d connected\n", chanP->chan_no);

                            if( canPost(pdp1P, chanP, CNTL_IOC) )
                            {
                                iotLog("Posting IOC connected on chan %d\n", chanP->chan_no);
                                postInterrupt(chanP, CNTL_IOC);
                            }
                        }
                        else
                        {
                            // Connection failed.
                            chanP->control_flags |= CNTL_CONNERR;
                            last_error = chanP->last_err =
                                IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_SOCKET | ((soErr & 0377) << 4);
                            iotLog("Client channel %d connect failed, errno %d\n",
                                chanP->chan_no, soErr);

                            if( canPost(pdp1P, chanP, CNTL_IOE) )
                            {
                                iotLog("Posting IOE connect failed on chan %d\n", chanP->chan_no);
                                postInterrupt(chanP, CNTL_IOE);
                            }
                        }
                    }
                    else
                    {
                        // The socket is writable again.
                        // If a previous send() left an un-transmitted tail queued,
                        // e.g. a split CR/LF pair, drain that first.
                        if( chanP->pendingLen > 0 )
                        {
                            j = send(chanP->chan_fd, chanP->pendingBuf, chanP->pendingLen, MSG_NOSIGNAL);
                            soErr = errno;

                            if( j < 0 )
                            {
                                if( soErr != EAGAIN )
                                {
                                    iotLog("iotDeadline pending-tail send errno %d on chan %d\n",
                                        soErr, chanP->chan_no);
                                    last_error = chanP->last_err =
                                        (IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_SOCKET | ((soErr & 0377) << 4));
                                    chanP->pendingLen = 0;    // give up on the tail, connection is failing
                                }
                                // Else still full, leave pendingLen/CNTL_TFULL/EPOLLOUT
                                // armed as-is and retry next time EPOLLOUT fires.
                            }
                            else if( j < chanP->pendingLen )
                            {
                                memmove(chanP->pendingBuf, chanP->pendingBuf + j, chanP->pendingLen - j);
                                chanP->pendingLen -= j;
                            }
                            else
                            {
                                chanP->pendingLen = 0;
                            }
                        }

                        if( chanP->pendingLen == 0 )
                        {
                            // Transmit buffer is no longer full.
                            chanP->control_flags &= ~CNTL_TFULL;

                            // Turn off EPOLLOUT until the buffer fills again.
                            newEvent.events = EPOLLIN | EPOLLRDHUP;
                            newEvent.data.u32 = chanP->chan_no;
                            epoll_ctl(epoll_fd, EPOLL_CTL_MOD, chanP->chan_fd, &newEvent);

                            if( canPost(pdp1P, chanP, CNTL_IOR) )
                            {
                                iotLog("Posting IOR buffer available on chan %d\n", chanP->chan_no);
                                postInterrupt(chanP, CNTL_IOR);
                            }
                        }
                    }
                }
                else if( eventP->events & EPOLLHUP )    // connection closed by remote end
                {
                    did_our_event = true;

                    // Remove from epoll and close the fd immediately.
                    // Without this, // epoll_wait() would return EPOLLHUP on every call,
                    // creating a polling storm while the fd remains registered.
                    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, chanP->chan_fd, 0);
                    close(chanP->chan_fd);
                    chanP->chan_fd = -1;
                    chanP->control_flags &= ~(CNTL_CONNECTED | CNTL_TFULL);
                    chanP->control_flags |= CNTL_LOST;
                    last_error = chanP->last_err = IO_ERR_FLAG | IO_ERR_LOST;
                    holdNextCaller(chanP);

                    if( canPost(pdp1P, chanP, CNTL_IOC) )
                    {
                        iotLog("Posting IOC connection lost on chan %d\n",chanP->chan_no);
                        postInterrupt(chanP, CNTL_IOC);
                    }
                }
                else if( eventP->events & EPOLLERR )    // some error on the connection
                {
                    did_our_event = true;

                    // Same cleanup as EPOLLHUP to prevent a polling storm.
                    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, chanP->chan_fd, 0);
                    close(chanP->chan_fd);
                    chanP->chan_fd = -1;
                    chanP->control_flags &= ~(CNTL_CONNECTED | CNTL_TFULL);
                    chanP->control_flags |= CNTL_CONNERR;
                    last_error = chanP->last_err = IO_ERR_FLAG | IO_ERR_SOCKET;
                    holdNextCaller(chanP);

                    if( canPost(pdp1P, chanP, CNTL_IOE) )
                    {
                        iotLog("Posting IOE socket error on chan %d\n",chanP->chan_no);
                        postInterrupt(chanP, CNTL_IOE);
                    }
                }

                if( (chanP->control_flags & CNTL_TFULL) && (chanP->chan_fd >= 0) )
                {
                struct epoll_event tfEvent;

                    // Re-register EPOLLOUT so we learn when the buffer drains.
                    tfEvent.events = EPOLLIN | EPOLLOUT;
                    tfEvent.data.u32 = chanP->chan_no;
                    epoll_ctl(epoll_fd, EPOLL_CTL_MOD, chanP->chan_fd, &tfEvent);
                }
            }

            ++eventP;               // on to the next event
        }
    }

    // A channel whose client has hung up is out of epoll, so it is driven here, and a hold on
    // the next client for an unseen close ends at its timeout, the program then taken for halted.
    for( j = 0; j < NUM_CHANS; ++j )
    {
        chanP = &channels[j];

        if( chanP->draining )
        {
            if( drainStep(pdp1P, chanP) )
            {
                did_our_event = true;
            }
        }
        else if( chanP->close_unseen && (iotTime(IOT_TIME_DEVICE) >= chanP->drain_deadline) )
        {
            iotLog("Close on chan %d not seen, taking the next client\n", j);
            chanP->close_unseen = false;
        }
    }

    if( need_general_completion && did_our_event )   // rwe is waiting
    {
        iotLog("Posting completion for rwe\n");
        IOCOMPLETE(pdp1P);
        need_general_completion = false;
    }

    // Outside the block above, so held interrupts are still requested on a poll
    // that found no events or failed.
    postHeldInterrupts(pdp1P);
    armPoll();
}

// Arms the next poll, 100 us from now while any line is connected and 5 ms while none is.
// A line is connected only in a poll, so the interval chosen here is right until the next.
void
armPoll(void)
{
int i;
uint64_t interval;

    interval = POLL_IDLE_NS;
    for( i = 0; i < NUM_CHANS; ++i )
    {
        if( channels[i].control_flags & CNTL_CONNECTED )
        {
            interval = POLL_CONNECTED_NS;
            break;
        }
    }

    iotPollAt(IOT_TIME_DEVICE, (iotTime(IOT_TIME_DEVICE) + interval));
}

// Make a received character ready for the program: its ready flag, the channel selected
// if none is locked, and its received-character interrupt.
// The character itself is in the socket, or in crlf_stash after a peek.
void
presentChar(PDP1P pdp1P, ChannelP chanP)
{
    chanP->control_flags |= CNTL_RREADY;

    if( (cur_chan < 0) || !cur_chan_locked )
    {
        cur_chan = chanP->chan_no;
        cur_chan_locked = true;
        CKS(pdp1P) |= CKS_CHAN_FLAG;
    }

    if( canPost(pdp1P, chanP, CNTL_IOR) )
    {
        iotLog("Posting IOR on channel %d\n", chanP->chan_no);
        postInterrupt(chanP, CNTL_IOR);
    }
}

// The client has disconnected, TCP FIN, and the socket still holds what it sent but hasn't been read.
// The channel stays connected until the program has read the pending characters, drainStep()
// making one character available at a time.
// The program sees the close only after the last character has been read and a
// server channel's next client waits in the listen backlog.
// The fd is removed from epoll since end of file is readable on every poll.
// Nothing more is sent to the client, a pending transmit tail is dropped and the
// transmit buffer is no longer full.
void
beginDrain(ChannelP chanP)
{
    if( chanP->draining )
    {
        return;
    }

    iotLog("Caller hung up on chan %d, draining\n", chanP->chan_no);

    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, chanP->chan_fd, 0);
    chanP->draining = true;
    chanP->drain_deadline = iotTime(IOT_TIME_DEVICE) + DRAIN_TIMEOUT_NS;
    chanP->pendingLen = 0;
    chanP->control_flags &= ~CNTL_TFULL;
}

// One poll's step of a drain.
// While a character is still ready for the program there is nothing to do unless the
// program has not read it within the timeout.
// Otherwise the next data byte is made ready and the timeout starts again, it counts from
// the program's last read.
// The end of the data, or a socket error, closes the channel.
// Returns true if the program has an event, a character ready, or the close.
bool
drainStep(PDP1P pdp1P, ChannelP chanP)
{
int ch;

    if( hasChar(chanP) || chanP->crlf_stash_valid )
    {
        if( iotTime(IOT_TIME_DEVICE) >= chanP->drain_deadline )
        {
            finishDrain(pdp1P, chanP, true);
            return( true );
        }

        return( false );
    }

    // After the FIN the socket cannot run dry before its end, so NONE is the end.
    // Telnet framing is handled here as it is on any read, its replies are not sent.
    ch = getDataByte(chanP, false);

    if( ch >= 0 )
    {
        chanP->crlf_stash = ch;
        chanP->crlf_stash_valid = true;
        chanP->drain_deadline = iotTime(IOT_TIME_DEVICE) + DRAIN_TIMEOUT_NS;
        presentChar(pdp1P, chanP);
        return( true );
    }

    finishDrain(pdp1P, chanP, false);
    return( true );
}

// End a drain and report the close, including the lost flag and error, the connection lost,
// and an interrupt.
// After a timeout pending characters are discarded and the channel closed.
// A socket error would have already closed the socket and recorded its errno.
void
finishDrain(PDP1P pdp1P, ChannelP chanP, bool timedOut)
{
    iotLog("Drain on chan %d ends%s\n", chanP->chan_no, (timedOut?", timed out":""));

    chanP->draining = false;

    if( chanP->chan_fd >= 0 )
    {
        closeRemoteSocket(chanP, 0);
    }

    chanP->crlf_stash_valid = false;
    chanP->flexo_rcv_pushback = 0;
    chanP->control_flags &= ~CNTL_RREADY;

    if( timedOut )
    {
        chanP->close_unseen = false;
    }

    if( canPost(pdp1P, chanP, CNTL_IOC) )
    {
        iotLog("Posting IOC orderly close on chan %d\n", chanP->chan_no);
        postInterrupt(chanP, CNTL_IOC);
    }
}

// A client's close has been reported.
// A server channel accepts its next client only once the program has seen the request,
// by rcs or rci for the channel, a read that returns the lost error, or a pending timeout has passed.
// Otherwise the accept, one poll later, clears the lost flag, and a polling program can miss
// the close and take the next client for the same one.
void
holdNextCaller(ChannelP chanP)
{
    chanP->close_unseen = true;
    chanP->drain_deadline = iotTime(IOT_TIME_DEVICE) + DRAIN_TIMEOUT_NS;
}

// Request the interrupts that canPost() kept pending while an earlier interrupt on the
// same channel was in progress.
// rci clears the in-progress state and leaves held types in interrupts_queued.
// A channel now gets  one interrupt for all of them, postInterrupt() ors them into interrupts_in_process
// so rcs shows them all.
// Nothing is requested while the sequence break system is off, as canPost() does.
// A type 0 modify that enables interrupts with a character already waiting also
// leaves CNTL_IOR here, this is the only place held interrupts are requested.
// A received character is a level, not an edge: a channel with r on and a character
// still waiting asks again once its interrupt is no longer in progress.
// Without telnet the poll's EPOLLIN already does this, the byte stays in the socket.
// In telnet mode the poll's peek takes the byte into crlf_stash, so a character that
// arrives during the break, which canPost() does not hold since an IOR is in progress,
// leaves nothing in the socket for EPOLLIN, and only this asks for it.
// A character the routine has already read is not waiting, so it never asks twice.
void
postHeldInterrupts(PDP1P pdp1P)
{
int i;
ChannelP chanP;

    if( !pdp1P->sbm )
    {
        return;
    }

    for( i = 0; i < NUM_CHANS; ++i )
    {
        chanP = &channels[i];

        if( !isTrue(chanP->control_flags, (CNTL_OPEN | CNTL_IE)) || chanP->interrupt_issued )
        {
            continue;
        }

        if( chanP->interrupts_queued )
        {
            iotLog("Posting held interrupts %o on chan %d\n", chanP->interrupts_queued, i);
            postInterrupt(chanP, chanP->interrupts_queued);
            chanP->interrupts_queued = 0;
        }
        else if( (chanP->control_flags & CNTL_IOR) && (chanP->control_flags & CNTL_CONNECTED) &&
                 hasChar(chanP) )
        {
            iotLog("Posting IOR for a waiting character on chan %d\n", i);
            postInterrupt(chanP, CNTL_IOR);
        }
    }
}

Word
manageChannelBlock(PDP1P pdp1P, int io)
{
int i;
int cmd;
int chan_no;
int port;
Word *rqstP;
Word word;
ChannelP chanP;
struct epoll_event event;

    rqstP = 0;                          // only set and modify have a block
    word = 0;
    cmd = (io >> 12) & 017;             // IO bits 2-5, one bit per request

    // More than one request bit is an invalid command.
    // Reject it before anything is decoded, so the request is not mistaken for one
    // of its parts and a bad channel number is not reported instead.
    if( (cmd != SCBCLEAR) && (cmd != SCBOPEN) && (cmd != SCBREBIND) &&
        (cmd != SCBRESET) && (cmd != SCBMODIFY) )
    {
        iotLog("manageChannels got invalid request %o\n", cmd);
        return( IO_ERR_FLAG | IO_ERR_ILLEGAL );
    }

    if( cmd != SCBRESET )
    {
        if( (cmd == SCBOPEN) || (cmd == SCBMODIFY) )
        {
            // Set and modify have a request block, the channel is in its word 0.
            // The current bank is honored.
            rqstP = getFullAddress(pdp1P, io & 07777);
            word = (int)*rqstP++;
            chan_no = word & REQ_CHAN_MSK;
        }
        else
        {
            // Clear and rebind have no block, the channel is in IO bits 12-17
            // and bits 6-11 are ignored.
            chan_no = io & REQ_CHAN_MSK;
        }

        if( chan_no >= NUM_CHANS )
        {
            iotLog("manageChannels got bad channel %d\n", chan_no);
            return( IO_ERR_FLAG | IO_ERR_CHAN );                  // nope
        }

        chanP = &channels[chan_no];
    }

    switch( cmd )
    {
    case SCBCLEAR:
        iotLog("Channel close on %d\n", chan_no);
        resetChannel(pdp1P, chanP);
        break;

    case SCBOPEN:
        if( chanP->control_flags & CNTL_OPEN )
        {
            iotLog("set channel, already open\n");
            return( IO_ERR_FLAG | IO_ERR_OPEN );              // already open
        }

        iotLog("Channel open on %d\n", chan_no);

        chanP->control_flags = (word & RQST_SRV)?CNTL_SERVER:0;

        chanP->control_flags |= (word & RQST_IE)?CNTL_IE:0;
        chanP->control_flags |= (word & RQST_IOR)?CNTL_IOR:0;
        chanP->control_flags |= (word & RQST_IOE)?CNTL_IOE:0;
        chanP->control_flags |= (word & RQST_IOC)?CNTL_IOC:0;
        chanP->control_flags |= (word & RQST_ECHO)?CNTL_ECHO:0;
        chanP->control_flags |= (word & RQST_FLEX)?CNTL_FLEX:0;
        chanP->control_flags |= (word & RQST_TELNET)?CNTL_TELNET:0;

        port = *rqstP++;

        if( word & RQST_SRV )
        {
            chanP->address.sin_family = AF_INET;
            chanP->address.sin_addr.s_addr = INADDR_ANY;
            chanP->address.sin_port = htons(port);

            if( !(chanP->primaryPortP = assignPort(pdp1P, port)) )
            {
                iotLog("set channel, assignPort failed, errno %d\n", errno);
                last_error = IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_SOCKET | ((errno & 0377) << 4);
                chanP->last_err = last_error;
                return( last_error );
            }

            chanP->control_flags |= CNTL_OPEN;      // poll will establish the connection
            iotLog("channel %d open in server mode, waiting for a connection\n", chan_no);
        }
        else
        {
            i = *rqstP++;               // word 2, netaddr high bits
            i = (i << 16) | *rqstP;     // word 3, netaddr low bits

            if ((chanP->chan_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0)) < 0)
            {
                last_error = IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_SOCKET | ((errno & 0377) << 4);
                chanP->last_err = last_error;
                return( last_error );
            }

            chanP->address.sin_family = AF_INET;
            chanP->address.sin_addr.s_addr = htonl(i);
            chanP->address.sin_port = htons(port);
            chanP->control_flags |= CNTL_OPEN;

            // Register with epoll before calling connect() so that the connection-
            // completion EPOLLOUT event is not missed between the two calls.
            event.events = EPOLLIN | EPOLLOUT;
            event.data.u32 = chan_no;
            epoll_ctl(epoll_fd, EPOLL_CTL_ADD, chanP->chan_fd, &event);   // op and fd were swapped

            // Initiate the non-blocking connection.
            // EINPROGRESS is expected and normal, the actual result is signaled via EPOLLOUT in iotDeadline().
            if( connect(chanP->chan_fd,
                        (struct sockaddr *)&chanP->address,
                        sizeof(chanP->address)) < 0 )
            {
                if( errno != EINPROGRESS )
                {
                    // Immediate failure — clean up and report.
                    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, chanP->chan_fd, 0);
                    close(chanP->chan_fd);
                    chanP->chan_fd = -1;
                    chanP->control_flags &= ~CNTL_OPEN;
                    last_error = IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_SOCKET | ((errno & 0377) << 4);
                    chanP->last_err = last_error;
                    return( last_error );
                }
                // EINPROGRESS: connection is underway; iotDeadline() will handle completion.
                iotLog("channel %d connect() in progress\n", chan_no);
            }
            else
            {
                // Immediate connect() success (e.g., loopback).
                chanP->control_flags |= CNTL_CONNECTED;
                chanP->control_flags &= ~CNTL_RESET_MASK;
                iotLog("channel %d connected immediately\n", chan_no);
            }
        }

        if( word & RQST_IE )
        {
            chanP->sbs_chan = (word & REQ_SBS_MSK)  >> REQ_SBS_SHIFT;
        }
        break;

    case SCBREBIND:
        iotLog("Channel rebind on %d\n", chan_no);
        if( !isTrue(chanP->control_flags,(CNTL_OPEN|CNTL_SERVER)) )
        {
            iotLog("Channel rebind on %d, not open and not server\n", chan_no);
            return( IO_ERR_FLAG | IO_ERR_NOTSERVER );              // not open or not server
        }

        if( chanP->chan_fd != -1 )
        {
            epoll_ctl(epoll_fd, EPOLL_CTL_DEL, chanP->chan_fd, 0);
            shutdown(chanP->chan_fd, SHUT_WR);
            close( chanP->chan_fd );
            chanP->chan_fd = -1;
        }

        // The program is done with this client, so a read after the rebind must not
        // return a byte of theirs, the accept clears it again for the next client.
        clearConnectionState(chanP);

        // now available, poll will take it from here
        chanP->control_flags  &= ~(CNTL_CONNECTED|CNTL_RREADY|CNTL_TFULL|CNTL_CONNERR);
        break;

    case SCBRESET:
        iotPollCancel();
        iotLog("DCS full reset\n");

        for( i = 0; i < NUM_CHANS; ++i )
        {
            resetChannel(pdp1P, &channels[i]);
        }

        forceReleasePorts();

        if( epoll_fd != -1 )
        {
            close( epoll_fd );
            epoll_fd = -1;
        }

        iotCloseLog();              // just to keep the log file updated
        initialized = false;
        break;

    case SCBMODIFY:
        // Checked in this order: the channel range (above), the type, then open.
        // Types 1-3 are invalid, type 1 (telnet) is not specified yet.
        if( (word & MOD_TYPE_MSK) != MOD_TYPE_GENERAL )
        {
            iotLog("Channel modify on %d, type %o not supported\n", chan_no, (word & MOD_TYPE_MSK) >> 16);
            return( IO_ERR_FLAG | IO_ERR_ILLEGAL );
        }

        if( !(chanP->control_flags & CNTL_OPEN) )
        {
            iotLog("Channel modify on %d, not open\n", chan_no);
            return( IO_ERR_FLAG | IO_ERR_NOTOPEN );
        }

        iotLog("Channel modify on %d, %o\n", chan_no, word);
        modifyChannel(chanP, word);
        break;

    default:
        return( IO_ERR_FLAG | IO_ERR_ILLEGAL );     // not reached, rejected above
    }

    return(0);
}

// Apply a type 0 (general) modification to an open channel.
// Word is word 0 of the modification request block.
// Its E, C, e, r and i bits replace the channel's echo and interrupt flags, a 0 turns
// a flag off, and every other control flag is kept.
// ssss is taken only when i is 1, it is unused while interrupts are off.
// Enabling the received-character interrupt with a character already waiting holds
// CNTL_IOR, so postHeldInterrupts() requests the interrupt on the next poll instead of
// it waiting for another character.
// Connect, close and error events are edges and are not replayed.
// Disabling interrupts discards any interrupt in progress or held, as rci would, so
// the channel is not left with interrupt_issued set and unable to interrupt again.
// last_intr_chan is left alone, an interrupt routine already running may still use ric.
void
modifyChannel(ChannelP chanP, int word)
{
bool iorWasOn;

    iorWasOn = isTrue(chanP->control_flags, (CNTL_IE | CNTL_IOR));

    chanP->control_flags &= ~CNTL_MODIFY_MASK;
    chanP->control_flags |= (word & RQST_IE)?CNTL_IE:0;
    chanP->control_flags |= (word & RQST_IOR)?CNTL_IOR:0;
    chanP->control_flags |= (word & RQST_IOE)?CNTL_IOE:0;
    chanP->control_flags |= (word & RQST_IOC)?CNTL_IOC:0;
    chanP->control_flags |= (word & RQST_ECHO)?CNTL_ECHO:0;

    if( word & RQST_IE )
    {
        chanP->sbs_chan = (word & REQ_SBS_MSK) >> REQ_SBS_SHIFT;

        // A character that arrived while the r interrupt was off will never be
        // requested by the poll on its own, so hold one for it now.
        if( !iorWasOn && (chanP->control_flags & CNTL_IOR) && hasChar(chanP) )
        {
            chanP->interrupts_queued |= CNTL_IOR;
        }
    }
    else
    {
        chanP->interrupt_issued = false;
        chanP->interrupts_in_process = 0;
        chanP->interrupts_queued = 0;
    }
}

// Completely reset a channel.
// This will also close its fd, if any and if a server chan, remove it from the port map.
// If this is the last channel that is assigned to a particular port, the port's primary
// file descriptor is also closed and no more connections will be accepted until a new
// channel setup is done to accept the port.
void
resetChannel(PDP1P pdp1P, ChannelP chanP)
{
int i;

    iotLog("Resetting channel %d\n", chanP->chan_no);

    if( !(chanP->control_flags & CNTL_OPEN) )
    {
        iotLog("Reset channel but not open\n");
        return;                      // ignore
    }

    if( chanP->chan_fd != -1 )
    {
        epoll_ctl(epoll_fd, EPOLL_CTL_DEL, chanP->chan_fd, 0);
        shutdown(chanP->chan_fd, SHUT_WR);
        close( chanP->chan_fd );
    }

    if( chanP->control_flags & CNTL_SERVER )
    {
        releasePort(chanP->primaryPortP);
    }

    i = chanP->chan_no;
    memset(chanP, 0, sizeof(Channel));
    chanP->chan_no = i;                 // we keep these settings
    chanP->chan_fd = -1;                // and initialize this

    if( cur_chan == i )
    {
        cur_chan = -1;
        cur_chan_locked = 0;
        CKS(pdp1P) &= ~CKS_CHAN_FLAG;
    }

    if( send_chan == i )
    {
        send_chan = -1;
    }

    if( last_intr_chan == i )
    {
        last_intr_chan = -1;
    }
}

// See if interrupts are enabled, none in progress, and this CNTL_Ixx type is allowed.
// If allowed but one is already in process, just set the queued flag.
bool
canPost(PDP1P pdp1P, ChannelP chanP, int kind)
{
    if( pdp1P->sbm && isTrue(chanP->control_flags, (CNTL_IE | kind)) )
    {
        if( chanP->interrupt_issued )   // chan is enabled but in an interrupt now, postponed?
        {
            if( !(chanP->interrupts_in_process & kind) && !(chanP->interrupts_queued & kind) )
            {
                // We haven't seen this interrupt, queue it
                iotLog("canPost queueing interrupt %o for chan %d\n", kind, chanP->chan_no);
                chanP->interrupts_queued |= kind;
            }
        }
        else
        {
            iotLog("canPost says yes for channel %d\n", chanP->chan_no);
            return( true );
        }
    }

    return( false );
}

// Post an interrupt request if needed.
// The channel status should already be updated.
// Returns true if an interrrupt was posted, else false
void
postInterrupt(ChannelP chanP, int kind)
{
    if( (chanP->control_flags & CNTL_IE) && !chanP->interrupt_issued )
    {
        iotLog("postInterrupt interrupt %o for chan %d\n", kind, chanP->chan_no);
        initiateBreak(chanP->sbs_chan);
        chanP->interrupt_issued = true;
        chanP->interrupts_in_process |= kind;
        // This interrupt delivers these, so a copy held for them is dropped.
        // Otherwise an IOR held by modifyChannel() and then posted by the poll would
        // interrupt a second time, after rci, for a character already read.
        chanP->interrupts_queued &= ~kind;
        last_intr_chan = chanP->chan_no;
    }
}

// Send the initial telnet option negotiation for a newly-accepted server connection.
// Best-effort only, same as echo.
// A dropped negotiation byte is not worth failing the connection over.
// This is what asks a real telnet client to switch out of line-buffered,
// locally-echoed mode, and says we will echo.
// The three options it offers start negotiating here, each is WANTYES until the
// client answers, and negotiateOption() takes the answers.
// Must follow clearConnectionState(), which the accept calls first.
// Client-mode (outbound) channels send no greeting and stay silent until the remote
// side speaks first, telnetFilter() then refuses whatever it offers.
void
sendTelnetGreeting(ChannelP chanP)
{
unsigned char greeting[] = {
    TN_IAC, TN_WILL, TELOPT_ECHO,
    TN_IAC, TN_WILL, TELOPT_SGA,
    TN_IAC, TN_DO,   TELOPT_SGA,
    TN_IAC, TN_WONT, TELOPT_LINEMODE,
    TN_IAC, TN_DONT, TELOPT_LINEMODE
};

    // Set before the send, so an answer can never be seen ahead of the offer's state.
    chanP->telnet_negotiating = true;
    chanP->telnet_us_echo = TNQ_WANTYES;
    chanP->telnet_us_sga = TNQ_WANTYES;
    chanP->telnet_him_sga = TNQ_WANTYES;

    send(chanP->chan_fd, greeting, sizeof(greeting), MSG_NOSIGNAL);
}

// Send one three-byte telnet command, IAC cmd opt, to the remote end.
// Best-effort, as the greeting and echo are, a lost negotiation reply is not worth
// failing the connection over.
void
sendTelnetCommand(ChannelP chanP, int cmd, int opt)
{
unsigned char reply[3];

    if( chanP->draining )
    {
        return;                 // the client has hung up
    }

    reply[0] = TN_IAC;
    reply[1] = (unsigned char)cmd;
    reply[2] = (unsigned char)opt;
    send(chanP->chan_fd, reply, sizeof(reply), MSG_NOSIGNAL);
}

// Take one complete option command from the client, cmd is TN_WILL, TN_WONT, TN_DO
// or TN_DONT and opt its option byte, and send whatever reply it needs.
//
// Only the options the greeting offered are negotiated, and only on a connection the
// greeting was sent to.
// DO/DONT ECHO and DO/DONT SGA are about DCS2's side, WILL/WONT SGA about the client's.
// Each has an RFC 1143 state, and the rules are the Q method's, cut down to the three
// states DCS2 can be in, it never asks for an option to be turned off.
//
//     state     agreeing (DO/WILL)            disagreeing (DONT/WONT)
//     WANTYES   -> YES, no reply              -> NO, no reply (the offer was refused)
//     YES       no reply (stops the loop)     -> NO, reply WONT/DONT (the acknowledgment)
//     NO        -> YES, reply WILL/DO         no reply
//
// The NO row agrees to a client asking again, since DCS2 wants all three options.
// The state changes, so it cannot loop.
//
// Anything else, any other option, or any option on a channel that sent no greeting,
// is refused as before, a WILL gets DONT and a DO gets WONT, a WONT or DONT gets no
// reply since it only confirms what is already so.
//
// The state records the agreement, it does not drive echo, whether a byte is echoed
// or not stays under the program's control, even after a client's DONT ECHO.
void
negotiateOption(ChannelP chanP, int cmd, int opt)
{
int *stateP;
bool agreeing;
bool ourSide;

    stateP = NULL;
    agreeing = ((cmd == TN_DO) || (cmd == TN_WILL));
    ourSide = ((cmd == TN_DO) || (cmd == TN_DONT));     // DO/DONT ask about DCS2's side

    if( chanP->telnet_negotiating )
    {
        if( ourSide && (opt == TELOPT_ECHO) )
        {
            stateP = &(chanP->telnet_us_echo);
        }
        else if( ourSide && (opt == TELOPT_SGA) )
        {
            stateP = &(chanP->telnet_us_sga);
        }
        else if( !ourSide && (opt == TELOPT_SGA) )
        {
            stateP = &(chanP->telnet_him_sga);
        }
    }

    if( stateP == NULL )
    {
        // Not an option DCS2 offered.
        // The refusal reply to a WILL is DONT (not WONT); the refusal reply to a
        // DO is WONT (not DONT).
        if( cmd == TN_WILL )
        {
            sendTelnetCommand(chanP, TN_DONT, opt);
        }
        else if( cmd == TN_DO )
        {
            sendTelnetCommand(chanP, TN_WONT, opt);
        }
        return;
    }

    if( agreeing )
    {
        if( *stateP == TNQ_NO )
        {
            // The client asks again after the option went off, agree to it.
            *stateP = TNQ_YES;
            sendTelnetCommand(chanP, (ourSide?TN_WILL:TN_DO), opt);
        }
        else
        {
            // WANTYES: the answer to the greeting's offer, taken quietly.
            // YES: already agreed, answering would start a loop.
            *stateP = TNQ_YES;
        }
    }
    else
    {
        if( *stateP == TNQ_YES )
        {
            // The client turns an agreed option off, which RFC 1143 requires to be
            // acknowledged, once.
            *stateP = TNQ_NO;
            sendTelnetCommand(chanP, (ourSide?TN_WONT:TN_DONT), opt);
        }
        else
        {
            // WANTYES: the client refused the offer, taken quietly.
            // NO: already off, nothing to say.
            *stateP = TNQ_NO;
        }
    }
}

// Clear everything on a channel that belongs to one connection.
// A server channel is not reset between clients, so this is needed.
// Flexo_snd_shift and flexo_rcv_shift are kept.
// They are the program's side of the stream, the case the program last sent
// and the case DCS2 last told the program it was in.
// The interrupt fields, last_err and the control flags have their own rules and are
// not touched here.
void
clearConnectionState(ChannelP chanP)
{
    chanP->telnet_rstate = TNS_DATA;
    chanP->telnet_opt_cmd = 0;
    chanP->crlf_stash_valid = false;
    chanP->crlf_stash = 0;
    chanP->flexo_rcv_pushback = 0;
    chanP->pendingLen = 0;
    chanP->telnet_negotiating = false;
    chanP->telnet_us_echo = TNQ_NO;
    chanP->telnet_us_sga = TNQ_NO;
    chanP->telnet_him_sga = TNQ_NO;
    chanP->telnet_after_cr = false;
    chanP->draining = false;
    chanP->close_unseen = false;
}

// Advance the incoming telnet IAC parser by one raw wire byte.
// Returns NONE if the byte was fully consumed by the protocol layer, else the data byte.
// State is kept in the channel so this survives a non-blocking recv() running dry
// mid-sequence, exactly as flexo_rcv_pushback already does for Flex shift codes.
// Scope is deliberately limited.
// A complete option command goes to negotiateOption(),
// which negotiates only the options the greeting offered and refuses the rest, and
// subnegotiation content is discarded rather than interpreted.
// The NUL of a CR NUL is passed as an LF.
// RFC 854 sends a CR that has no LF after it as CR NUL, and RFC 1123 has a server treat
// CR NUL as it treats CR LF, the end of a line.
// Changing it here, where every byte passes in wire order, means everything above,
// the cr/lf lookahead, the echo and the poll's peek, sees exactly a CR LF.
// Only the byte right after a CR is changed, a NUL anywhere else is data.
// DCS2 refuses TRANSMIT-BINARY, so the stream is always the NVT's and this always applies.
int
telnetFilter(ChannelP chanP, unsigned char c)
{
    switch( chanP->telnet_rstate )
    {
    case TNS_DATA:
        if( c == TN_IAC )
        {
            chanP->telnet_rstate = TNS_IAC;
            return( NONE );
        }

        if( (c == '\0') && chanP->telnet_after_cr )
        {
            c = '\n';
        }

        chanP->telnet_after_cr = (c == '\r');
        return( c );

    case TNS_IAC:
        chanP->telnet_rstate = TNS_DATA;

        if( c == TN_IAC )
        {
            chanP->telnet_after_cr = false;
            return( c );            // escaped 0377, a literal data byte
        }

        if( (c == TN_WILL) || (c == TN_WONT) || (c == TN_DO) || (c == TN_DONT) )
        {
            // Hold the command until its option byte arrives, negotiateOption()
            // decides the reply then.
            chanP->telnet_opt_cmd = c;
            chanP->telnet_rstate = TNS_OPT;
            return( NONE );
        }

        if( c == TN_SB )
        {
            chanP->telnet_rstate = TNS_SUBNEG;
            return( NONE );
        }

        // NOP, BRK, IP, AO, AYT, EC, EL, GA, or anything unrecognized, a bare two-byte
        // command, nothing further to consume.
        return( NONE );

    case TNS_OPT:
        chanP->telnet_rstate = TNS_DATA;
        negotiateOption(chanP, chanP->telnet_opt_cmd, c);
        chanP->telnet_opt_cmd = 0;
        return( NONE );

    case TNS_SUBNEG:
        if( c == TN_IAC )
        {
            chanP->telnet_rstate = TNS_SUBNEG_IAC;
        }
        return( NONE );

    case TNS_SUBNEG_IAC:
        if( c == TN_SE )
        {
            chanP->telnet_rstate = TNS_DATA;
        }
        else
        {
            // Either an escaped IAC (0377) inside the subnegotiation payload, or a
            // protocol violation.
            // Either way, keep discarding the subnegotiation.
            chanP->telnet_rstate = TNS_SUBNEG;
        }
        return( NONE );

    default:
        chanP->telnet_rstate = TNS_DATA;
        return( NONE );
    }
}

// Fetch the next data-plane byte, a raw socket byte with telnet IAC framing stripped
// if CNTL_TELNET, or a byte stashed by the poll's peek or a prior cr/lf lookahead in
// getCollapsedByte().
// Deliver is true when the byte is being handed to the program (rch/rcr), false for a
// peek or lookahead that only looks at it.
// If echo is enabled, Only a delivered byte is echoed, and only when the program reads it,
// A stashed byte is never echoed, it is echoed when it is delivered.
// Protocol bytes consumed by telnetFilter() are never echoed.
// Returns NONE if nothing is available right now, FAIL on error/close, else the byte, 0-255.
int
getDataByte(ChannelP chanP, bool deliver)
{
int i;
int resolved;
unsigned char ch;

    if( chanP->crlf_stash_valid )
    {
        chanP->crlf_stash_valid = false;

        if( deliver )
        {
            echoByte(chanP, chanP->crlf_stash);
        }

        return( chanP->crlf_stash );
    }

    for( ;; )
    {
        if( !(chanP->control_flags & CNTL_CONNECTED) )
        {
            return( FAIL );
        }

        i = recv(chanP->chan_fd, &ch, sizeof(ch), 0);

        if( i == 0 )
        {
            // recv() returning 0 means the peer performed an orderly shutdown, TCP FIN, and
            // everything it sent before has been read.
            // The fd may still be in epoll, without EPOLLRDHUP while the transmit buffer is
            // full, so the drain starts here also and the next poll reports the close.
            iotLog("getDataByte() recv() returned 0, remote closed connection\n");
            beginDrain(chanP);
            return( NONE );
        }
        else if( i < 0 )
        {
            if( errno == EAGAIN )
            {
                return( NONE );
            }
            else
            {
                iotLog("getDataByte() recv() returned %d\n", errno);
                closeRemoteSocket(chanP, errno);
                return( FAIL );
            }
        }

        if( chanP->control_flags & CNTL_TELNET )
        {
            resolved = telnetFilter(chanP, ch);

            if( resolved == NONE )
            {
                continue;            // fully consumed telnet protocol byte, get another
            }

            ch = (unsigned char)resolved;
        }

        if( deliver )
        {
            echoByte(chanP, ch);
        }

        return( ch );
    }
}

// Echo one received data byte back to the remote end if the channel has CNTL_ECHO.
// In telnet mode a 0377 data byte is sent as IAC IAC, a bare 0377 would start a
// telnet command at the remote end.
// Anything else goes out as the single byte.
// Best-effort, as the telnet greeting and negotiation replies are, a lost echo byte is
// not worth failing the connection over.
void
echoByte(ChannelP chanP, int ch)
{
unsigned char buf[2];
int len;

    // Not to a client that has hung up.
    if( !(chanP->control_flags & CNTL_ECHO) || (chanP->chan_fd < 0) || chanP->draining )
    {
        return;
    }

    buf[0] = (unsigned char)ch;
    len = 1;

    if( (ch == TN_IAC) && (chanP->control_flags & CNTL_TELNET) )
    {
        buf[1] = TN_IAC;
        len = 2;
    }

    send(chanP->chan_fd, buf, len, MSG_NOSIGNAL);
}

// Apply telnet cr/lf collapsing on top of getDataByte() so the rest of getChar() only
// ever sees one character per line ending, regardless of whether the wire sent cr/lf,
// cr/nul, a bare cr, or leniently in Flex mode, a bare lf.
// A cr/nul arrives here as a cr/lf, telnetFilter() passes its nul as an lf.
// Only active when CNTL_TELNET is set, otherwise this is a pass-through.
//
// A bare cr always resolves immediately as cr which asciiToFlex() below turns into
// flexo cr in Flex mode.
// It does not wait for a possible following lf, since in character-mode interactive telnet a cr often
// arrives with no lf ever following, and holding it would delay delivery of the keystroke.
// Instead, a single non-blocking lookahead is tried right here.
// If more data is already available and it's an lf, the pair collapses to one character.
// If it's some other byte, that byte has already been pulled off the wire so it is stashed for the
// next getDataByte() call rather than lost.
// This is only called to deliver a character to the program, so the first byte is
// fetched with deliver true and echoed.
// The lookahead is not delivered, an lf that completes a cr/lf pair is consumed with the cr,
// so it is echoed here with it.
// Anything else goes to the stash unechoed and is echoed when it is delivered.
int
getCollapsedByte(ChannelP chanP)
{
int ch;
int peek;
bool isFlex;

    ch = getDataByte(chanP, true);

    if( (ch == NONE) || (ch == FAIL) )
    {
        return( ch );
    }

    if( !(chanP->control_flags & CNTL_TELNET) )
    {
        return( ch );
    }

    isFlex = (chanP->control_flags & CNTL_FLEX) != 0;

    if( ch == '\r' )
    {
        peek = getDataByte(chanP, false);

        if( peek == '\n' )
        {
            // cr/lf pair -- collapses to a single line-end character.
            // The lf is consumed now, so it is echoed now, after the cr.
            echoByte(chanP, peek);
            return( isFlex?'\r':'\n' );
        }

        // The cr stands alone, and it was echoed as a bare CR when it was read.
        // The echo is telnet data too, so it gets the NUL RFC 854 asks for, whether
        // the next byte is something else or has not arrived yet.
        echoByte(chanP, '\0');

        if( (peek != NONE) && (peek != FAIL) )
        {
            // Got a real byte that isn't part of this cr's line ending.
            // Stash it so it isn't lost, and resolve the cr on its own.
            // It is not echoed until it is delivered.
            chanP->crlf_stash = peek;
            chanP->crlf_stash_valid = true;
        }

        // peek == NONE, nothing more buffered right now or FAIL.
        // either way there is nothing to stash, the bare cr just resolves by itself.
        return( '\r' );
    }

    if( (ch == '\n') && isFlex )
    {
        // A bare linefeed in Flex mode is treated leniently as a line ending too, since
        // Concise has no linefeed of its own.
        // Not strictly conforming telnet, but a practical accommodation.
        return( '\r' );
    }

    return( ch );
}

// Fetch the next char from the channel's fd.
// If echo needed, echo it (getDataByte() does, on delivery).
// If in Flexo, translate it.
// If a shift is needed, buffer the real character and return the shift code.
// If there is no character to read, return NONE, -1, or FAIL, -2.
// Otherwise returns the character, 0-0377 in ascii mode, a Concise code in Flexo mode.
int
getChar(ChannelP chanP)
{
int i;
unsigned char ch;
int ch2;

    if( hasRcvPushback(chanP) )
    {
        ch = chanP->flexo_rcv_pushback;
        chanP->flexo_rcv_pushback = 0;
    }
    else
    {
        i = getCollapsedByte(chanP);

        if( i < 0 )
        {
            return( i );            // NONE or FAIL
        }

        ch = (unsigned char)i;
    }

    if( chanP->control_flags & CNTL_FLEX )
    {
        if( ch == '\n' )        // drop linefeed, doesn't exist in Concise
        {
            ch2 = FLEX_NCHAR;
        }
        else
        {
            // If we have a char and it isn't a newline, convert it
            ch2 = asciiToFlex(ch, &(chanP->flexo_rcv_shift));

            if( ch2 == NONE )
            {
                ch2 = FLEX_NCHAR;       // concise mapping
            }
            else if( (ch2 == CSHIFT) || (ch2 == CUNSHIFT) )
            {
                // return the shift char, save the char for next time
                chanP->flexo_rcv_pushback = ch;
            }
        }
    }
    else
    {
        ch2 = ch;
    }

    return( ch2 );
}

void
releaseChannel(PDP1P pdp1P)
{
int i;
int old_chan;
ChannelP chanP;

    // Save the channel being released so the scan can start from the next one.
    // cur_chan must be cleared BEFORE the scan so that if no ready channel is
    // found, it remains -1.
    old_chan = cur_chan;
    cur_chan = -1;
    cur_chan_locked = false;
    CKS(pdp1P) &= ~CKS_CHAN_FLAG;

    if( old_chan < 0 )
    {
        return;                 // nothing was current, nothing to scan from
    }

    // Scan the channel list starting after the just-released channel.
    // If a channel that is open and has data ready is found, make it current.
    // If none is found the loop exits cleanly and poll will select the next one.
    for( i = (old_chan + 1) % NUM_CHANS; i != old_chan; i = (i + 1) % NUM_CHANS )
    {
        chanP = &channels[i];
        if( (chanP->control_flags & (CNTL_OPEN|CNTL_RREADY)) == (CNTL_OPEN|CNTL_RREADY) )
        {
            cur_chan = i;
            cur_chan_locked = true;
            CKS(pdp1P) |= CKS_CHAN_FLAG;
            break;
        }
    }
}

// Given a port, see if it already has a map entry.
// If not, assign one and establish the prirmary fd (from socket()).
// Increment the map entry's port-used count.
// On error, return 0, else the assigned PortMapP.
// Both the channel and IO register will already be set with the error.
PortMapP
assignPort(PDP1P pdp1P, int port)
{
int i;
int empty;
int portFd;
PortMapP mapP;
struct sockaddr_in address;
struct epoll_event event;

    // Find an avalable channel for the port
    for( empty = -1, i = 0; i < NUM_CHANS; ++i )
    {
        mapP = &ports[i];
        if( mapP->port == port )
        {
            empty = -1;         // in case we saw an empty slot, we're not using it, we're using the assigned one
            break;
        }
        else if( !mapP->port && (empty < 0) )
        {
            empty = i;          // we will use this if we have to open one
        }
    }

    if( empty >= 0 )                 // first use, allocate the primary fd
    {
        mapP = &ports[empty];
        mapP->port = port;

        if ((mapP->primary_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0)) < 0)
        {
            last_error = IO(pdp1P) = IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_SOCKET | ((errno & 0377) << 4);
            return( 0 );
        }

        i = 1;
        setsockopt(mapP->primary_fd, SOL_SOCKET, SO_REUSEADDR, &i, sizeof(i) );

        address.sin_family = AF_INET;
        address.sin_addr.s_addr = INADDR_ANY;
        address.sin_port = htons(port);

        if( bind(mapP->primary_fd, (struct sockaddr*)&address, sizeof(address)) < 0 )
        {
            last_error = IO(pdp1P) = IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_BIND | ((errno & 0377) << 4);
            return( 0 );
        }

        if( listen(mapP->primary_fd, SERVER_BACKLOG) < 0 )
        {
            last_error = IO(pdp1P) = IO_ERR_FLAG | IO_ERR_ERRNO | IO_ERR_BIND | ((errno & 0377) << 4);
            return( 0 );
        }

        event.events = EPOLLIN;
        event.data.u32 = EP_SERVER | empty;     // primary server fd, keep the map slot number
        epoll_ctl(epoll_fd, EPOLL_CTL_ADD, mapP->primary_fd, &event);
    }

    mapP->count++;
    return( mapP );
}

// Given a port's map entry, release it if it is no longer in use.
// The associated count is decremented and if it becomes 0, the primary_fd is closed
// and the entry made empty.
void
releasePort(PortMapP mapP)
{
    if( --(mapP->count) <= 0 )
    {
        close( mapP->primary_fd );
        mapP->port = 0;
        mapP->count = 0;
        mapP->primary_fd = -1;
    }
}

// For server ports only.
// Close every open map entry regardless of use count.
void
forceReleasePorts()
{
int i;
PortMapP mapP;

    for( i = 0; i < NUM_CHANS; ++i )
    {
        mapP = &ports[i];
        if( mapP->port )
        {
            epoll_ctl(epoll_fd, EPOLL_CTL_DEL, mapP->primary_fd, 0);
            close( mapP->primary_fd );

            mapP->port = 0;
            mapP->count = 0;
            mapP->primary_fd = -1;
        }
    }
}

// Remote side failed on recv(), or a drain ended, close things up.
// The channel becomes available for a new connection (server) or stays closed (client),
// a server channel's once the program has seen the close (holdNextCaller()).
// Note: releasePort() is NOT called here.
// For server channels the listen socket must remain active so that a new client can connect.
// The port map entry is only torn down by resetChannel().
// For client channels, primaryPortP is NULL.
void
closeRemoteSocket(ChannelP chanP, int errnum)
{
    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, chanP->chan_fd, 0);
    close( chanP->chan_fd );
    chanP->chan_fd = -1;
    chanP->control_flags |= CNTL_LOST;
    chanP->control_flags &= ~(CNTL_CONNECTED | CNTL_TFULL);
    last_error = chanP->last_err =
        IO_ERR_FLAG | IO_ERR_LOST | (errnum?(IO_ERR_ERRNO | ((errnum & 0377) << 4)):0);
    holdNextCaller(chanP);
}
