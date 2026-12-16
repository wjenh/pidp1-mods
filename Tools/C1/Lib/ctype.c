// ctype.c - c1's character classes, ASCII only, each by range tests on c.
// A value outside 0 to 0177, EOF and the 9-bit chars above ASCII among
// them, is in no class.
// Each class test returns 1 when c is in the class, else 0.
// A test or two costs less than a table, whose entry needs a byte load and
// a call.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <ctype.h>

// Returns 1 when c is a digit or a letter, else 0.
// The letter test is isalpha's.
int
isalnum(int c)
{
    return ( ((c >= '0') && (c <= '9')) || (((c | 040) >= 'a') && ((c | 040) <= 'z')) );
}

// Returns 1 when c is a letter, else 0.
// c | 040 makes an upper case letter lower case, and it moves only a value
// whose 040 bit is clear, 040 up, so no other value becomes a letter.
int
isalpha(int c)
{
    return ( ((c | 040) >= 'a') && ((c | 040) <= 'z') );
}

// Returns 1 when c is a blank, which separates words within a line, else 0.
// In the "C" locale a blank is space or tab.
int
isblank(int c)
{
    return ( (c == ' ') || (c == '\t') );
}

// Returns 1 when c is a control character, below space or DEL, else 0.
int
iscntrl(int c)
{
    return ( ((c >= 0) && (c < ' ')) || (c == 0177) );
}

// Returns 1 when c is a decimal digit, else 0.
int
isdigit(int c)
{
    return ( (c >= '0') && (c <= '9') );
}

// Returns 1 when c is printable and not space, else 0.
int
isgraph(int c)
{
    return ( (c > ' ') && (c < 0177) );
}

// Returns 1 when c is a lower case letter, else 0.
int
islower(int c)
{
    return ( (c >= 'a') && (c <= 'z') );
}

// Returns 1 when c is printable, space included, else 0.
int
isprint(int c)
{
    return ( (c >= ' ') && (c < 0177) );
}

// Returns 1 when c is printable and neither space, a letter nor a digit, else 0.
int
ispunct(int c)
{
    return ( (c > ' ') && (c < 0177) && !isalnum(c) );
}

// Returns 1 when c is space, tab, newline, vertical tab, form feed or
// carriage return, else 0.
int
isspace(int c)
{
    return ( (c == ' ') || ((c >= '\t') && (c <= '\r')) );
}

// Returns 1 when c is an upper case letter, else 0.
int
isupper(int c)
{
    return ( (c >= 'A') && (c <= 'Z') );
}

// Returns 1 when c is a hexadecimal digit of either case, else 0.
int
isxdigit(int c)
{
    return ( ((c >= '0') && (c <= '9')) || (((c | 040) >= 'a') && ((c | 040) <= 'f')) );
}

// Returns c in lower case when it is an upper case letter, else c.
int
tolower(int c)
{
    if( (c >= 'A') && (c <= 'Z') )
    {
        return (c + ('a' - 'A'));
    }
    return c;
}

// Returns c in upper case when it is a lower case letter, else c.
int
toupper(int c)
{
    if( (c >= 'a') && (c <= 'z') )
    {
        return (c - ('a' - 'A'));
    }
    return c;
}
