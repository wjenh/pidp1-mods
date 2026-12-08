// ctype.c - c1's character classes, over one 128-entry table of ASCII,
// a char a class mask (64 words, two entries a word).
// A value outside 0 to 0177, EOF and the 9-bit chars above ASCII among
// them, is in no class.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

#include <ctype.h>

#define CU 01       // upper case letter
#define CL 02       // lower case letter
#define CD 04       // decimal digit
#define CS 010      // white space: space, \t \n \v \f \r
#define CP 020      // punctuation: printing, not a letter, digit or space
#define CC 040      // control
#define CX 0100     // hexadecimal digit
#define CB 0200     // the space character, printing but not graphic

static const unsigned char gClass[128] =
{
    CC, CC, CC, CC, CC, CC, CC, CC,                         // 000-007
    CC, (CC | CS), (CC | CS), (CC | CS), (CC | CS), (CC | CS), CC, CC,  // 010-017
    CC, CC, CC, CC, CC, CC, CC, CC,                         // 020-027
    CC, CC, CC, CC, CC, CC, CC, CC,                         // 030-037
    (CS | CB), CP, CP, CP, CP, CP, CP, CP,                  // space ! " # $ % & '
    CP, CP, CP, CP, CP, CP, CP, CP,                         // ( ) * + , - . /
    (CD | CX), (CD | CX), (CD | CX), (CD | CX), (CD | CX), (CD | CX), (CD | CX), (CD | CX),  // 0-7
    (CD | CX), (CD | CX), CP, CP, CP, CP, CP, CP,           // 8 9 : ; < = > ?
    CP, (CU | CX), (CU | CX), (CU | CX), (CU | CX), (CU | CX), (CU | CX), CU,  // @ A-G
    CU, CU, CU, CU, CU, CU, CU, CU,                         // H-O
    CU, CU, CU, CU, CU, CU, CU, CU,                         // P-W
    CU, CU, CU, CP, CP, CP, CP, CP,                         // X Y Z [ \ ] ^ _
    CP, (CL | CX), (CL | CX), (CL | CX), (CL | CX), (CL | CX), (CL | CX), CL,  // ` a-g
    CL, CL, CL, CL, CL, CL, CL, CL,                         // h-o
    CL, CL, CL, CL, CL, CL, CL, CL,                         // p-w
    CL, CL, CL, CP, CP, CP, CP, CC                          // x y z { | } ~ DEL
};

// The class mask of c, 0 outside ASCII.
static int
classOf(int c)
{
    if( (c < 0) || (c > 0177) )
    {
        return 0;
    }
    return gClass[c];
}

// Each class test returns nonzero when c is in the class, else 0.

int
isalnum(int c)
{
    return (classOf(c) & (CU | CL | CD));
}

int
isalpha(int c)
{
    return (classOf(c) & (CU | CL));
}

// A blank separates words within a line.
// In the "C" locale it is space and tab only, so it needs no class bit.
int
isblank(int c)
{
    return ( (c == ' ') || (c == '\t') );
}

int
iscntrl(int c)
{
    return (classOf(c) & CC);
}

int
isdigit(int c)
{
    return (classOf(c) & CD);
}

int
isgraph(int c)
{
    return (classOf(c) & (CU | CL | CD | CP));
}

int
islower(int c)
{
    return (classOf(c) & CL);
}

int
isprint(int c)
{
    return (classOf(c) & (CU | CL | CD | CP | CB));
}

int
ispunct(int c)
{
    return (classOf(c) & CP);
}

int
isspace(int c)
{
    return (classOf(c) & CS);
}

int
isupper(int c)
{
    return (classOf(c) & CU);
}

int
isxdigit(int c)
{
    return (classOf(c) & CX);
}

// c in lower case when it is an upper case letter, else c.
int
tolower(int c)
{
    if( classOf(c) & CU )
    {
        return (c + ('a' - 'A'));
    }
    return c;
}

// c in upper case when it is a lower case letter, else c.
int
toupper(int c)
{
    if( classOf(c) & CL )
    {
        return (c - ('a' - 'A'));
    }
    return c;
}
