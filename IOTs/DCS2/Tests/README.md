# DCS2 Test Suite

Tests for the DCS2 IOT plugin (`IOTs/DCS2/IOT_22.c`), device 22.

## Building

```
make all          # assemble all test programs and build dcstestharness
make harness      # build dcstestharness only
make T01          # assemble T01.am1 only
```

The assembler (`am1`) must be on `$PATH`.

## Running tests

Each test is a PDP-1 program (`.rim` file) plus an optional peer process
(`dcstestharness`).  Start the harness first for tests that need it, then
load and start the PDP-1 program.

The typewriter prints each test step as `<label> pass` or `<label> FAIL`,
and a final summary line (`N PASS, N FAIL, N SKIP`).  The summary's count
is wrong at 10 and above (`TESTUTIL/reportResult.ac`, `printCount`: 10
prints as 0, 14 as 4), so T12, T13 and T15 should be judged by their result
lines; the expected output below gives the true counts.

The program halts when it is done, with IO 0 whatever the result; the
typewriter output and, for a test with a harness, the harness's exit code
are the result.

---

## T01 -- Client mode basic (port 2101)

**What it tests:** SCBOPEN client, connect wait, ssb, tcb (send), rcs poll,
rch rchclr (receive), SCBCLEAR, channel-closed verification.

**Harness:**
```
./dcstestharness echo-server 2101
```
Start the harness first.  It listens on port 2101, accepts one connection,
echoes all bytes, and exits when the PDP-1 closes.

**Load:** `T01.rim`

**Expected output:**
```
T01-1 connected pass
T01-2 tcb send pass
T01-3 rdy flag pass
T01-4 echo byte A pass
T01-5 echo byte B pass
T01-6 chan closed pass
6 PASS, 0 FAIL, 0 SKIP
```

---

## T02 -- Server mode basic (port 2102)

**What it tests:** SCBOPEN server, wait for accept, ROC, rch rchclr, tcc
(echo), SCBCLEAR.

**Harness:**
```
./dcstestharness send-verify-client 127.0.0.1 2102 41
```
Start harness AFTER the program prints `T02 listening on 2102`.
The harness connects, sends 0x41 ('A'), receives the echo, and exits 0 if
the echo matches.

**Load:** `T02.rim`

**Expected output:**
```
T02 listening on 2102
T02-1 connected pass
T02-2 rdy flag pass
T02-3 recv byte pass
T02-4 tcc echo pass
T02-5 chan closed pass
5 PASS, 0 FAIL, 0 SKIP
```

---

## T03 -- Error paths (no harness)

**What it tests:** dserr flag and specific error codes for: RCH/TCB with no
open channel (dsecc), double SCBOPEN (dseoe), invalid channel number (dseic);
RLE reads and clears last_error.

**Harness:** None required.

**Load:** `T03.rim`

**Expected output:**
```
T03-1 rch no chan pass
T03-2 tcb no chan pass
T03-3 double open pass
T03-4 bad chan num pass
T03-5a rle value pass
T03-5b rle clears pass
6 PASS, 0 FAIL, 0 SKIP
```

---

## T04 -- RRC and ROC (ports 2104, 2144)

**What it tests:** RRC returns cur_chan correctly; ROC overrides cur_chan and
RRC reflects the new value.

**Harness:**
```
./dcstestharness two-echo-servers 2104 2144
```
Start harness BEFORE this program.

**Load:** `T04.rim`

**Expected output:**
```
T04-1 rrc ch0 pass
T04-2 roc->rrc ch1 pass
2 PASS, 0 FAIL, 0 SKIP
```

---

## T05 -- Multi-channel scanner round-robin (ports 2105, 2145)

**What it tests:** With two channels both having data ready, rcr (read +
release) selects them in round-robin order, and each channel receives the
byte that was sent to it.

**Harness:**
```
./dcstestharness two-echo-servers 2105 2145
```
Start harness BEFORE this program.

**Load:** `T05.rim`

**Expected output:**
```
T05-1 both chans pass
T05-2 byte order pass
2 PASS, 0 FAIL, 0 SKIP
```

---

## T06 -- RCS status bit transitions (port 2106)

**What it tests:** dsfopn set after SCBOPEN; dsfcon clear then set after
harness connects; dsfrdy stays clear when harness sends no data; dsfcls set
and dsfcon clear after harness disconnects.

**Harness:**
```
./dcstestharness delay-connect 127.0.0.1 2106 100
```
Start harness AFTER the program prints `T06 listening on 2106`.
The harness waits 100 ms, connects, holds 500 ms, closes.

**Load:** `T06.rim`

**Expected output:**
```
T06 listening on 2106
T06-1 open bits pass
T06-2 dsfcon set pass
T06-3 dsfopn held pass
T06-4 dsfrdy clr pass
T06-5 dsfcls set pass
T06-6 dsfcon clr pass
6 PASS, 0 FAIL, 0 SKIP
```

---

## T07 -- SCBREBIND (port 2107)

**What it tests:** After a client disconnects, SCBREBIND puts the server
channel back into listening state so a second client can connect and complete
a full round trip.

**Harness:**
```
./dcstestharness reconnect-client 127.0.0.1 2107
```
Start harness AFTER the program prints `T07 listening on 2107`.
The harness does two sequential round trips (0x41, then 0x42) with a 10 s
pause between, so T07 has typed its results and rebound the channel before
the second connect.  Exit 0 if both echoes match.

**Load:** `T07.rim`

**Expected output:**
```
T07 listening on 2107
T07-1 first conn pass
T07-2 first echo pass
T07-3 first close pass
T07-4 scbrebind pass
T07-5 second conn pass
T07-6 second echo pass
6 PASS, 0 FAIL, 0 SKIP
```

---

## T08 -- RWE wait-for-event (port 2108)

**What it tests:** RWE C blocks the CPU (via ioh) until any socket event
fires on any channel; the connect event from the harness wakes it; dsfcon
is set when the CPU resumes.

**Harness:**
```
./dcstestharness delay-connect 127.0.0.1 2108 300
```
Start harness AFTER the program prints `T08 rwe wait`.
The harness waits 300 ms then connects; this provides the wakeup event.

**Load:** `T08.rim`

**Expected output:**
```
T08 rwe wait
T08-1 dsfcon set pass
T08-2 open+conn pass
T08-3 dsfcls set pass
3 PASS, 0 FAIL, 0 SKIP
```

---

## T09 -- Flexo mode translation (port 2109)

**What it tests:** A channel opened with dcfflex correctly translates
Concise codes to ASCII on send and ASCII to Concise on receive; the special
case where ASCII LF is received and returned as flxnch (013).

**Harness:**
```
./dcstestharness echo-server 2109
```
Start BEFORE this program.  The harness echoes raw ASCII bytes; DCS2 does
the Concise<->ASCII conversion transparently.

**Load:** `T09.rim`

**Expected output:**
```
T09-1 a round trip pass
T09-2 1 round trip pass
T09-3 nl to flxnch pass
3 PASS, 0 FAIL, 0 SKIP
```

---

## T10 -- RXL standalone translate (no harness)

**What it tests:** The RXL IOT performs correct Concise<->ASCII translation
without any channel open, including shift-state change detection and the
"no mapping" return code (flxnch / ascnch).

**Harness:** None required.

**Load:** `T10.rim`

**Expected output:**
```
T10-1 a->flex pass
T10-2 1->flex pass
T10-3 flex->a pass
T10-4 flex->1 pass
T10-5a ucs shift pass
T10-5b after shift pass
T10-6 unmappable pass
T10-7 cunshift pass
8 PASS, 0 FAIL, 0 SKIP
```

---

## T11 -- SBS interrupt on receive (port 2111)

**What it tests:** A channel opened with dcfie + dcfior fires an SBS
interrupt on the configured level when a byte arrives; RIC identifies the
channel; RCS shows dsfior; RCH inside the handler reads the byte correctly.

**Note:** T11 is the most complex test and depends on the PDP-1 SBS
mechanism.  If the SBS infrastructure is not working correctly, T11 will
hang in the ioh wait rather than producing a FAIL.

**Harness:**
```
./dcstestharness interrupt-client 127.0.0.1 2111
```
Start AFTER the program prints `T11 listening on 2111`.
The harness connects, sends 0x41, then waits for the server to close.

**Load:** `T11.rim`

**Expected output:**
```
T11 listening on 2111
T11-1 ric=ch0 pass
T11-2 rcs dsfior pass
T11-3 byte 0x41 pass
3 PASS, 0 FAIL, 0 SKIP
```

---

## T12 -- Telnet mode (port 2112)

**What it tests:** A channel opened with dcftel (server mode, ascii) sends the
character-mode greeting on accept; an unsolicited option offer from the peer
is refused (WONT/DONT); an escaped IAC pair unescapes to a literal 0xFF; a
cr/lf pair collapses to one line-end character on input, a bare lf passes
through unchanged, and a bare cr (no following lf) also passes through
unchanged; each decoded character is echoed back out, re-escaping the 0xFF,
re-expanding lf to cr/lf, and sending the cr as cr/nul (RFC 854) on the way
out.

**Echo note:** the channel also has dcfecho, and DCS2 echoes a character's
received bytes when the program reads it, a cr with no lf after it as cr/nul.
So for each character the peer
gets DCS2's echo first, then the program's copy: 23 bytes in all, derived
in `dcstestharness.c`'s `modeTelnetEchoClient`.  The peer also expects the
refusal of its DO to be WONT (RFC 854).

**Harness:**
```
./dcstestharness telnet-echo-client 127.0.0.1 2112
```
Start harness AFTER the program prints `T12 listening on 2112`.
The harness verifies the greeting, the negotiation refusal, and the full
round-tripped byte stream; it exits 0 only if every step matched.

**Load:** `T12.rim`

**Expected output:**
```
T12 listening on 2112
T12-1 connected pass
T12-2 byte0 0xff pass
T12-3 byte1 A pass
T12-4 byte2 lf pass
T12-5 byte3 B pass
T12-6 byte4 lf pass
T12-7 byte5 C pass
T12-8 byte6 cr pass
T12-9 byte7 D pass
T12-10 chan closed pass
10 PASS, 0 FAIL, 0 SKIP
```

---

## T13 -- scb modify (port 2113)

**What it tests:** the modify request (`scbmod`) on server channel 5 (ASCII,
opened with echo and interrupts off), and the fixes made with it:

- modify errors: a closed channel (dseno), channel 077 (dseic), types 1-3
  and modify together with set (dseil);
- the error word: `ssb` with channel 010 returns exactly `dserr dseic`, and
  `rrc` does not leave the channel number for `rle`;
- `rch` without `rchclr` keeps the bits above the character ("HI" builds
  011111);
- echo turned off, on and off again by modify, and decided when the program
  reads the character, not when it arrives;
- interrupts: enabling them with a character already waiting interrupts;
  turning them off inside the interrupt routine and on again later still
  interrupts; a close that happens while an interrupt is in progress is
  delivered as the next interrupt after `rci`, with dsfioc.

**Harness:**
```
./dcstestharness echo-toggle-client 127.0.0.1 2113
```
Start AFTER the program prints `T13 listening on 2113`.
T13 sends a marker byte to start each phase, and the harness replies with
the next letter.  When what it saw before a marker was wrong (an echo
missing, or one that should not be there) it replies in lowercase, so the
PDP-1 side reports that phase as FAIL.  It exits 0 only if every step
matched.  The script is in `T13.am1`'s header.

**Load:** `T13.rim`

**Expected output:**
```
T13 listening on 2113
T13-1 modify, channel not open pass
T13-2 modify, channel 077 pass
T13-11 ssb channel 010 pass
T13-12 rrc leaves rle 0 pass
T13-13 rch builds a word pass
T13-3 modify types 1-3 pass
T13-4 modify with set pass
T13-5 echo off, no echo pass
T13-6 echo on, echoed pass
T13-7 echo off again pass
T13-7b echo at read time pass
T13-8 waiting char on enable pass
T13-9 interrupts after disable pass
T13-10 held close delivered pass
14 PASS, 0 FAIL, 0 SKIP
```

---

## T14 -- Telnet negotiation (port 2114)

**What it tests:** the options DCS2's greeting offers (its own ECHO and SGA,
the client's SGA) are negotiated by RFC 1143's rules, and every other option
is still refused:

- PuTTY's opening (WILL NAWS, TSPEED, TTYPE, NEW-ENVIRON, DO ECHO, WILL SGA,
  DO SGA): the four unoffered options get DONT, the agreement to the
  greeting gets no reply;
- the same agreement again gets no reply (no negotiation loop);
- a WONT or DONT of an option never offered gets no reply; other options,
  LINEMODE among them, are refused;
- a client that turns an agreed option off is acknowledged once (DONT ECHO
  gets WONT ECHO), and a second time gets nothing; a client that asks again
  is agreed to (DO ECHO gets WILL ECHO); the same both ways for SGA;
- a command split across two writes, and an IAC IAC, still read correctly;
- DCS2 echoes throughout, even after DONT ECHO: echo stays the program's
  choice.

**How the harness checks:** each step sends its negotiation and one marker
byte, and must read back exactly DCS2's replies and then the marker twice
(DCS2's echo as T14 reads it, then T14's copy).  DCS2 handles bytes in wire
order, so a reply that must not be sent would arrive before the marker; no
check depends on a timeout.  The harness then sends its verdict, P or F,
which T14 reports as T14-2.

**Harness:**
```
./dcstestharness telnet-negotiate-client 127.0.0.1 2114
```
Start AFTER the program prints `T14 listening on 2114`.  The harness exits 0
only if every step matched.

**Load:** `T14.rim`

**Expected output:**
```
T14 listening on 2114
T14-1 connected pass
T14-2 negotiation pass
T14-3 chan closed pass
3 PASS, 0 FAIL, 0 SKIP
```

---

## T15 -- Clean start per connection (port 2115)

**What it tests:** a telnet server channel's next caller starts clean, both
when DCS2 re-accepts by itself after a close and after SCBREBIND.
The harness plays
three callers, and each must get the full greeting:

- caller 1 closes in the middle of a subnegotiation (IAC SB, no IAC SE);
  caller 2's first character must still arrive (T15-5), with no WILL ECHO
  before it, so the option state is the new greeting's too;
- caller 2 sends CR and 'y' together; reading the CR makes DCS2 look ahead
  and hold the 'y' (the CR is echoed as CR NUL, RFC 854), then T15 rebinds;
  caller 3's 'c' must be the first character read, not the 'y' (T15-9).

**Harness:**
```
./dcstestharness telnet-reconnect-client 127.0.0.1 2115
```
Start AFTER the program prints `T15 listening on 2115`.  Caller 2 connects
500 ms after caller 1 closes, so T15 sees the close first.  Each byte and
close is waited for 15 s, the time T15 may spend typing results between a
caller's greeting and the read that echoes its byte.  The harness exits
0 only if every caller saw what it expected.  A failure closes the current
caller, and T15 then ends its run at the failed step.

**Load:** `T15.rim`

**Expected output:**
```
T15 listening on 2115
T15-1 caller 1 conn pass
T15-2 caller 1 a pass
T15-3 caller 1 close pass
T15-4 caller 2 conn pass
T15-5 caller 2 b pass
T15-6 caller 2 cr pass
T15-7 scbrebind pass
T15-8 caller 3 conn pass
T15-9 caller 3 c pass
T15-10 verdict pass
T15-11 chan closed pass
11 PASS, 0 FAIL, 0 SKIP
```

---

## T16 -- Telnet newlines (port 2116)

**What it tests:** line ends and NUL in telnet mode follow the standard:

- CR LF reaches the program as one LF, echoed as the pair;
- CR NUL gives exactly what CR LF gives (RFC 1123): the NUL never reaches
  the program, and the echo is CR LF;
- a CR with other data after it reaches the program as a CR, and is echoed
  as CR NUL; the program's CR goes out as CR NUL (RFC 854);
- a NUL that does not follow a CR is data, read and sent back (CR NUL NUL is
  a line end, then a NUL);
- a CR NUL split across two writes: the CR is read alone, and the NUL still
  reaches the program as an LF, not as a NUL.

**How the harness checks:** as for T14.  T16 sends back every character it
reads; each step sends its bytes and one marker, and must read back exactly
DCS2's echo and T16's copy of each character, then the marker twice.  The
harness then sends its verdict, P or F, which T16 reports as T16-2.

**Harness:**
```
./dcstestharness telnet-newline-client 127.0.0.1 2116
```
Start AFTER the program prints `T16 listening on 2116`.  The harness exits 0
only if every step matched.

**Load:** `T16.rim`

**Expected output:**
```
T16 listening on 2116
T16-1 connected pass
T16-2 newlines pass
T16-3 chan closed pass
3 PASS, 0 FAIL, 0 SKIP
```

---

## T17 -- Hang-up (port 2117)

**What it tests:** what a caller sends before it hangs up is still read, and
the program sees the close before the next caller:

- caller 1 sends "half" and hangs up at once, before T17 reads anything;
  T17 still reads all four, and only then does the channel show closed
  (T17-1), with nothing left ready (T17-2);
- T17 tests dsfcls before dsfrdy, as `Am1Includes/DCS/getach.ac` does, so a
  close shown while a character is unread loses it;
- caller 2 dials while caller 1's characters are unread: DCS2 takes it only
  once T17 has read them and seen the close, so its 'z' is not read as more
  of caller 1's (T17-3).

**Harness:**
```
./dcstestharness hangup-client 127.0.0.1 2117
```
Start AFTER the program prints `T17 listening on 2117`.  Each caller hangs
up with `shutdown()`, so it can still read DCS2's close.  The harness exits
0 only if both callers saw the greeting and then the close, with nothing
sent between; T17 judges what it read.

**Load:** `T17.rim`

**Expected output:**
```
T17 listening on 2117
T17-1 caller 1 half pass
T17-2 caller 1 close pass
T17-3 caller 2 z pass
T17-4 chan closed pass
4 PASS, 0 FAIL, 0 SKIP
```

---

## Legacy tests

`dcstest.am1` and `dcsecho.c` are the original interactive tests and remain
in this directory.  They are still built by `make` and are useful for manual
interactive verification of the basic client-mode path.

```
./dcsecho           # starts echo server on default port 2022
```
Load `dcstest.rim`, type characters on the typewriter; they are echoed back.

---

## File inventory

| File | Description |
|------|-------------|
| `T01.am1` | Client basic |
| `T02.am1` | Server basic |
| `T03.am1` | Error paths |
| `T04.am1` | RRC / ROC |
| `T05.am1` | Multi-channel scanner |
| `T06.am1` | RCS status bits |
| `T07.am1` | SCBREBIND |
| `T08.am1` | RWE wait-for-event |
| `T09.am1` | Flexo mode |
| `T10.am1` | RXL standalone |
| `T11.am1` | SBS interrupt on receive |
| `T12.am1` | Telnet mode |
| `T13.am1` | scb modify, echo and interrupt fixes |
| `T14.am1` | Telnet negotiation |
| `T15.am1` | Clean start per connection |
| `T16.am1` | Telnet newlines, CR NUL |
| `T17.am1` | Hang-up keeps what the caller sent |
| `dcstestharness.c` | C test peer (all modes) |
| `dcstest.am1` | Legacy interactive client test |
| `dcsecho.c` | Legacy simple echo server |
| `RESUME.md` | Session resume file (for development cont