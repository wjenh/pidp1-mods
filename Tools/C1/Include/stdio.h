/* stdio.h - c1's standard I/O, characters, lines, strings and formatted
   output on the console, formatted output into a buffer, and streams on
   the devices.
   The console is the one <pdp1/console.h> chooses, at start-up the
   typewriter while sense switch 6 is on, else DCS2 line 0, unless c1's
   -console named another.
   getchar and fgets on stdin read from a line the library collects and
   edits.
   Backspace and DEL erase, and RETURN ends the line.
   A lost DCS2 caller reads as EOF.
   stdin, stdout and stderr are descriptors 0, 1 and 2, all the console.

   fopen opens a device by name, as <fcntl.h>'s open does.
   It takes C's mode, "r", "w" or "a", each with an optional "+", and a
   "b" for binary.
   The device's options follow the mode after a comma, as in
   fopen("dcs:2031", "r+,echo").
   A host file opened with a "b" holds PDP-1 words, 4 host bytes each, so
   every char keeps its 9 bits and fwrite's values read back whole.
   Without the "b" it holds 8-bit bytes, and each char's 9th bit is lost,
   as <fcntl.h> describes.
   #pragma device(ufs(binary)) opens every host file as if with a "b", for
   a program whose sources cannot be changed to say it.
   fdopen makes an open descriptor a stream.
   Its mode's letters are checked, but the descriptor's access and binary
   mode are those its open gave.

   A stream is not buffered, except for a file on a volume, which holds a
   block, and a host file under #pragma device(ufs).
   A host file's reads are buffered, and its writes also under
   #pragma device(ufs(buffered)).
   setvbuf and setbuf are accepted and keep that buffer, _IOLBF flushing
   it at each '\n' and _IONBF at each call.
   What a buffer holds unwritten is in core only until fflush, fclose or
   the program's end.
   A halt and a start, or the emulator's end, loses it.
   A halt that is continued keeps it.
   ufs(N), N 1 to 5, is how many host files can be open simultaneously,
   each with its buffer.
   Without it the number is 5.
   fs(N, F), F 1 to 5, is how many volume files can be open, each with its
   block.

   remove, rename, tmpfile and tmpnam work on a file-system volume's
   files.
   A temporary goes on the first volume mounted, or on the one #pragma
   tmpdir "PATH" names, named PATH:TMPnnnn.
   With #pragma device(ufs), remove, tmpfile and tmpnam also work on the
   host's files, and rename refuses a host name with EINVAL.
   A temporary is then PATH/TMPnnnn in a host directory #pragma tmpdir
   names.
   With no tmpdir and no volume mounted it is ufs:TMPnnnn, in the
   emulator's working directory.
   tmpfile's host file is deleted as it is opened.

   gets reads a line as fgets does on stdin, without its bound and without
   the newline.
   It is provided with no warning.
   getc and putc are macros for fgetc and fputc.
   freopen has C's meaning.
   printf, puts, putchar, getchar and gets follow stdout and stdin where
   freopen puts them, and the name "console" puts a standard stream back.
   printf takes C99's hh, z, j and t, %p and %n.
   %p writes the word address in six octal digits, +1 for a word's low
   half.
   ll is written out as it stands.
   The v functions take a va_list, written here as its type, int *, since
   this header cannot define the name that <stdarg.h> defines.
   The scanf family reads C99's conversions but %a, with the lengths hh,
   h, l, j, z, t and L.
   ll and %a stop the scan.
   An integer past its target's range saturates there with errno ERANGE.
   The char a scan stops at is pushed back, for the next read of its
   source.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#ifndef _C1_STDIO_H
#define _C1_STDIO_H

#include <stddef.h>

#define EOF (-1)
#define FOPEN_MAX 8
#define BUFSIZ 256
#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2
#define FILENAME_MAX 85
#define L_tmpnam 24
#define TMP_MAX 10000

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

/* A stream is its descriptor.
   Its end-of-file and error flags are the descriptor's. */
typedef struct __c1_file
{
    int __fd;
} FILE;

/* A position is the offset fseek and ftell use. */
typedef long fpos_t;

extern FILE __c1_stdin;
extern FILE __c1_stdout;
extern FILE __c1_stderr;
#define stdin (&__c1_stdin)
#define stdout (&__c1_stdout)
#define stderr (&__c1_stderr)

int putchar(int c);
int puts(const char *s);
int printf(const char *format, ...);
int sprintf(char *buf, const char *format, ...);
int getchar(void);
char *fgets(char *s, int n, FILE *stream);

FILE *fopen(const char *name, const char *mode);
FILE *fdopen(int fd, const char *mode);
int fclose(FILE *stream);
int fgetc(FILE *stream);
int getc(FILE *stream);
int fputc(int c, FILE *stream);
int putc(int c, FILE *stream);
int fputs(const char *s, FILE *stream);
int fprintf(FILE *stream, const char *format, ...);
int fread(void *buf, int size, int count, FILE *stream);
int fwrite(const void *buf, int size, int count, FILE *stream);
int fseek(FILE *stream, long offset, int whence);
long ftell(FILE *stream);
int feof(FILE *stream);
int ferror(FILE *stream);
void clearerr(FILE *stream);
int fflush(FILE *stream);
int fileno(FILE *stream);

/* getc and putc are fgetc and fputc, each argument used once.
   The functions stay for a program that takes their address or #undefs
   them. */
#define getc(stream) fgetc(stream)
#define putc(c, stream) fputc(c, stream)

int snprintf(char *buf, size_t n, const char *format, ...);
int vprintf(const char *format, int *ap);
int vfprintf(FILE *stream, const char *format, int *ap);
int vsprintf(char *buf, const char *format, int *ap);
int vsnprintf(char *buf, size_t n, const char *format, int *ap);
char *gets(char *s);
int ungetc(int c, FILE *stream);
void rewind(FILE *stream);
int fgetpos(FILE *stream, fpos_t *pos);
int fsetpos(FILE *stream, const fpos_t *pos);
FILE *freopen(const char *name, const char *mode, FILE *stream);
void setbuf(FILE *stream, char *buf);
int setvbuf(FILE *stream, char *buf, int mode, size_t size);
int remove(const char *name);
int rename(const char *oldname, const char *newname);
FILE *tmpfile(void);
char *tmpnam(char *s);
void perror(const char *s);

int scanf(const char *format, ...);
int fscanf(FILE *stream, const char *format, ...);
int sscanf(const char *s, const char *format, ...);
int vscanf(const char *format, int *ap);
int vfscanf(FILE *stream, const char *format, int *ap);
int vsscanf(const char *s, const char *format, int *ap);

#endif
