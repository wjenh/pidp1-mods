// vars.c - ncurses' variables that describe the terminal.
//
// There is no color, a tab is 8 columns, and the terminal is the VT100.
//
// 21-Dec-2026 claude - written.

#include "cursescore.h"

int COLORS = 0;
int COLOR_PAIRS = 0;
int TABSIZE = 8;
char ttytype[] = "vt100";
