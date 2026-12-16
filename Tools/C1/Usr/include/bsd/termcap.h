#ifndef COMPAT_BSD_TERMCAP_H
#define COMPAT_BSD_TERMCAP_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here are the termcap calls, over one built-in entry.
// The console is a fixed 80 by 24 VT100, so every terminal name finds it.
// The entry has these capabilities:
// - strings cl ho cm ce cd up do le nd cr nl so se us ue md me mr ks ke sc
//   rc cs sf sr
// - numbers co 80, li 24, it 8
// - flags am bs ms pt xn
// 16-Dec-2026 claude - comments cleaned for the release.

#pragma library(bsd)

// The pad char, and the backspace and cursor-up strings tgoto() can use.
// The program sets them from tgetstr().
extern char PC;
extern char *BC;
extern char *UP;
extern short ospeed;

// Returns 1, the VT100's entry found, whatever name and buffer it is given.
int tgetent(char *bp, const char *name);
// Copies the capability's string to *area, which moves past it.
// Returns the copy, or NULL when the entry has none.
char *tgetstr(const char *id, char **area);
// Returns 1 when the entry has the flag, else 0.
int tgetflag(const char *id);
// Returns the entry's number, or -1 when it has none.
int tgetnum(const char *id);
// Returns the cursor-move string cm with the column and row put in, in a
// static buffer, or "OOPS" for a % form it does not know.
// The forms are %d, %2, %3, %., %+c, %>xy, %r, %i and %%.
char *tgoto(const char *cm, int destcol, int destline);
// Sends str through outc, its leading padding count of digits, a '.' and a
// '*' skipped, since nothing needs padding.
// Returns 0.
int tputs(const char *str, int affcnt, int (*outc)(int));

#endif
