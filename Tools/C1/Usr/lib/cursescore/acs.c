// acs.c - ncurses' acs_map, the char each line-drawing letter draws.
//
// The ACS_ names in curses.h are plain chars.
// A program that reads the map by the VT100's letter finds the same plain
// char, as in ncurses' ASCII form.
// This is a separate file so only a program that names acs_map links it.
//
// 21-Dec-2026 claude - written.
// 22-Dec-2026 claude - comments cleaned for the release.

#include "cursescore.h"

chtype acs_map[128] =
{
    ['l'] = '+', ['m'] = '+', ['k'] = '+', ['j'] = '+',
    ['t'] = '+', ['u'] = '+', ['v'] = '+', ['w'] = '+',
    ['q'] = '-', ['x'] = '|', ['n'] = '+', ['o'] = '-',
    ['s'] = '_', ['`'] = '+', ['a'] = ':', ['f'] = '\'',
    ['g'] = '#', ['~'] = 'o', [','] = '<', ['+'] = '>',
    ['.'] = 'v', ['-'] = '^', ['h'] = '#', ['i'] = '#',
    ['0'] = '#', ['p'] = '-', ['r'] = '-', ['y'] = '<',
    ['z'] = '>', ['{'] = '*', ['|'] = '!', ['}'] = 'f'
};
