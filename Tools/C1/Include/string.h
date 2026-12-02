/* string.h - c1's string functions, in C over byte addresses.
   The mem functions count chars, as C requires, so a count of n is n
   halves of a word, not n words.
   The locale is always "C", so strcoll compares as strcmp does and
   strxfrm copies.
   strerror's text for each errno value is in the library's data only
   when a program reaches strerror or perror.
*/

#ifndef _C1_STRING_H
#define _C1_STRING_H

#include <stddef.h>

size_t strlen(const char *s);
char *strcpy(char *dst, const char *src);
char *strncpy(char *dst, const char *src, size_t n);
char *strcat(char *dst, const char *src);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
char *strchr(const char *s, int c);
void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memchr(const void *s, int c, size_t n);
char *strncat(char *dst, const char *src, size_t n);
char *strrchr(const char *s, int c);
char *strstr(const char *s, const char *sub);
size_t strspn(const char *s, const char *accept);
size_t strcspn(const char *s, const char *reject);
char *strpbrk(const char *s, const char *accept);
char *strtok(char *s, const char *delim);
char *strerror(int errnum);
int strcoll(const char *a, const char *b);
size_t strxfrm(char *dst, const char *src, size_t n);

#endif
