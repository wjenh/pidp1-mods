/* ctype.h - c1's character classes, ASCII only.
   A char of 0200 or more, and EOF, is in no class, and tolower and toupper
   return it unchanged.
   Each class is a function of a range test or two, returning 1 or 0.
*/

#ifndef _C1_CTYPE_H
#define _C1_CTYPE_H

int isalnum(int c);
int isalpha(int c);
int isblank(int c);
int iscntrl(int c);
int isdigit(int c);
int isgraph(int c);
int islower(int c);
int isprint(int c);
int ispunct(int c);
int isspace(int c);
int isupper(int c);
int isxdigit(int c);
int tolower(int c);
int toupper(int c);

#endif
