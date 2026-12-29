// algol.h - what every program a60 writes includes, the runtime library.
//
// A real is a float and a long real a double, the library uses double.
// A value is not rounded before it is stored.
// The argument line of a routine is the ALGOL line for its fault reporting.
// Every fault prints its message on the console and ends the program with
// status 1.
//
// a60 gives c1 these names for what the program uses:
//   A_REALS     a READ or WRITE has a real value or a phrase for one
//   A_FILES     there are files other than the console's
//   A_PRINTER   one may be on a line printer
//   A_CHANNELS  a file may have a channel number
//   A_FORMATS   there are formats
//   A_NAMES     a fault can be in an included file
// gcc is given the same names for a program that runs on Linux, and A_LINUX,
// which a_linux.h defines.

#ifndef _ALGOL_H
#define _ALGOL_H

#include <float.h>
#include <math.h>
#include <setjmp.h>
#include <stdio.h>

#define A_MAXINT 131071

// The characters of an integer with its sign, and the zero after them.
#ifndef A_INTEGER_SIZE
#define A_INTEGER_SIZE 8
#endif

// The operations that can be a fault only on Linux.
// a_linux.h has forms of them that are given the line.
#ifndef A_LINUX
#define A_MUL(left, right, line) ((left) * (right))
#define A_RMUL(left, right, line) ((left) * (right))
#define A_RDIV(left, right, line) ((left) / (right))
#define A_ROUND(value, line) a_round(value)
#define A_LOADINTEGER(atP, type, line) a_loadInteger(atP, type)
#define A_LOADREAL(atP, type, line) a_loadReal(atP, type)
#endif

// The words of a type on the stack.
// The host needs an even number for its pointers, and defines A_EVEN.
#ifndef A_EVEN
#define A_EVEN(words) (words)
#endif
#define A_WORDS(type) A_EVEN((int)(sizeof(type) / sizeof(int)))
// The words of an array's element.
#define A_ELEMENT(type) ((int)(sizeof(type) / sizeof(int)))

// The bits of an integer, and the integer with those bits.
// The host's integers are not a PDP-1's, and it defines both.
#ifndef A_BITS
#define A_BITS(value) ((__word)(value))
#define A_INT(bits) ((int)(bits))
#endif
#define a_land(left, right) A_INT(A_BITS(left) & A_BITS(right))
#define a_lor(left, right) A_INT(A_BITS(left) | A_BITS(right))
#define a_lxor(left, right) A_INT(A_BITS(left) ^ A_BITS(right))
#define a_lnot(value) A_INT(A_BITS(value) ^ 0777777)

// A line in an included file is negative, the file's number times A_LINES and
// the line.
// The program has the names.
#define A_LINES 4096
extern const char *const a_fileNames[];

// The stack, which the program declares.
// It grows upward.
extern int *a_topP;                 // the first free word
extern int *a_limitP;               // the end

// Where a goto from another procedure comes back to its label's.
typedef struct a_landing
{
    jmp_buf a_where;
} a_landing;

extern a_landing *a_landP;          // that of the last label given as a number

// One subscript of an array, its bounds and the elements between two values.
typedef struct a_dim
{
    int a_lower;
    int a_upper;
    int a_step;
} a_dim;

// What a parameter by name refers to, when that is not known until it is used.
// None is an integer variable.
#define A_REAL 1                    // it is real or long real
#define A_ROUNDED 2                 // it is seen through an integer parameter
#define A_VALUE 4                   // it is an expression, not a variable
#define A_LONG 16                   // with A_REAL, it is long real
// Only for an element of a list.
#define A_BOOLEAN 8                 // it is Boolean

// The ways a file can be used, or is open for.
#define A_IN 1
#define A_OUT 2

// A file.
// The program has one for each it declares, and enters it in a_filesP while
// its block is active.
typedef struct a_file
{
    const char *a_nameP;            // c1's name for it, or NULL before "open"
    const char *a_optionsP;         // c1's options, or NULL
    int a_direction;                // the ways it can be used
    int a_mode;                     // the ways it is open for, 0 if it is closed
    int a_record;                   // the words of a record, 0 for a text file
    int *a_bufferP;                 // the record moved last
    int a_at;                       // the record that comes next
    int a_channel;                  // its channel number, or -1
    FILE *a_streamP;
    struct a_file *a_outerP;        // the file entered before it
} a_file;

// What is written after the text of a WRITE, when it is not a line printer's
// spacing format, 0 to 7.
#define A_ONELINE 131001
#define A_NOLINE 131002
#define A_DOUBLE 131003
#define A_PAGE 131004
// The record after the last one moved.
#define A_NEXT 131005

// Why a READ or WRITE has ended before its list, a_reason.
// The first two are a label's bit, and what its end routine returns for it.
#define A_ATEND 1
#define A_ATERROR 2
#define A_ENOUGH 3                  // there is no more for the list, which is no fault

// A format's operations, and the numbers after each.
// A number is -1 if the list gives it.
#define A_FEND 0
#define A_FTEXT 1                   // characters, then a word for each two
#define A_FLINE 2
#define A_FOPEN 3                   // repeat, words up to and with the A_FCLOSE
#define A_FCLOSE 4
#define A_FX 5                      // repeat, width
#define A_FI 6                      // repeat, width
#define A_FL 7                      // repeat, width
#define A_FA 8                      // repeat, width
#define A_FO 9                      // repeat, width
#define A_FF 10                     // repeat, width, decimals
#define A_FE 11                     // repeat, width, decimals
#define A_FR 12                     // repeat, width, decimals

// How deep a format's groups can be, MAX_LEVELS in format.c.
#define A_LEVELS 5

// The READ or WRITE being done.
// A procedure that does another, and can be called from a list, keeps this and
// puts it back.
typedef struct a_transfer
{
    a_file *a_fileP;
    FILE *a_streamP;
    int (*a_moveP)(int *atP, int type); // moves an element, and is 0 if the list must end
    int a_reason;                   // 0 while the list goes on
    const char *a_whyP;             // of a fault, what goes before the file's name
    int a_line;
    int a_spacing;
    int a_isWriting;
    int a_used;                     // the words of the record moved
    int a_last;                     // the character read last, or 0 at a line's start
    int a_held;                     // a character read and not used, or 0
    int a_inText;                   // the list is being filled from a string
#ifdef A_FORMATS
    const int *a_formP;
    const int *a_phraseP;           // the operation that is next
    int a_numbers[3];               // its numbers
    int a_known;                    // how many of them are
    int a_hasMoved;                 // the format has used an element since its start
    int a_idle;                     // rounds of an endless group that used no element
    int a_level;
    const int *a_groupsP[A_LEVELS];
    int a_rounds[A_LEVELS];         // those left, or 0 if endless
#endif
} a_transfer;

extern a_transfer a_now;
extern a_file a_console;
extern a_file *a_filesP;            // the last file entered

// a_core.c, which uses no floating point.
char *a_integerText(int value);
void a_putInteger(int value);
void a_endFault(int line);
int a_subscript(int subscript, int line);
void a_badSwitch(int index, int line);
void a_badCase(int index, int line);
void a_shortRow(int line);
void a_noValue(const char *nameP, int line);
void a_notVariable(int line);
void a_badParameters(const char *nameP, int line);
int a_ipower(int base, int exponent, int line);
int a_isquare(int value);
int a_icube(int value);
int a_iabs(int value);
int a_isign(int value);
int a_imax(int left, int right);
int a_imin(int left, int right);
int a_length(const char *textP);
void a_stop(void);
void a_full(int line);
int *a_take(int words, int line);
int a_elements(const a_dim *dimsP, int count);
int a_origin(const a_dim *dimsP, int count);
int *a_array(a_dim *dimsP, int count, int words, int line);
void a_copy(int *toP, const int *fromP, int words);
void a_goTo(int number);
int *a_variable(int *atP, int type, int line);

// a_math.c.
int a_round(double value);
int a_entier(double value);
double a_abs(double value);
int a_sign(double value);
double a_max(double left, double right);
double a_min(double left, double right);
double a_rsquare(double value);
double a_rcube(double value);
double a_npower(double base, int exponent, int line);
double a_rpower(double base, double exponent, int line);
double a_sqrt(double value, int line);
double a_ln(double value, int line);
double a_exp(double value, int line);
void a_fault(const char *textP, double value, int line);
void a_copyMixed(int *toP, int toType, const int *fromP, int fromType, int count);
int a_wordsOf(int type);
int a_loadInteger(const int *atP, int type);
double a_loadReal(const int *atP, int type);
int a_storeInteger(int *atP, int type, int value, int line);
double a_storeReal(int *atP, int type, double value, int line);

int a_realValue(const char *textP, double *valueP);

// a_text.c, READ and WRITE.
int a_fail(int reason, const char *whyP);
int a_startRead(a_file *fileP, int line);
int a_startWrite(a_file *fileP, int spacing, int line);
int a_end(int labels);
int a_endRead(int labels);
int a_endWrite(int labels);
void a_begin(a_file *fileP, int isWriting, int line);
int a_getCharacter(void);
void a_putCharacter(int c);
void a_putText(const char *textP);
void a_skipLine(void);
int a_integerValue(const char *textP, int *valueP);
int a_getInteger(const int *atP, int type);
int a_setInteger(int *atP, int type, int value);

// a_free.c, free field.
int a_readFree(int *atP, int type);
int a_writeFree(int *atP, int type);

// a_form.c, formats.
void a_startForm(const int *formP);
void a_endForm(void);
int a_readForm(int *atP, int type);
int a_writeForm(int *atP, int type);

// a_file.c, files other than the console's, and records.
void a_enterFile(a_file *fileP, const char *nameP, const char *optionsP, int direction, int record, int *bufferP);
void a_leave(a_file *outerP, int line);
void a_open(a_file *fileP, const char *nameP, int line);
void a_close(a_file *fileP, int line);
const char *a_openText(a_file *fileP, int direction);
int a_readRecord(a_file *fileP, int number, int line);
int a_writeRecord(a_file *fileP, int number, int line);
void a_moveRow(int *atP, int words, int number);
int a_endRecord(int labels);
void a_setChannel(int channel, a_file *fileP, int line);
a_file *a_findChannel(int channel);

// a_chan.c, the Modified Report's channels.
int a_inchar(int channel, const char *setP, int line);
void a_outchar(int channel, const char *setP, int index, int line);
void a_outstring(int channel, const char *textP, int line);
void a_outterminator(int channel, int line);
int a_ininteger(int channel, int line);
void a_outinteger(int channel, int value, int line);
double a_inreal(int channel, int line);
void a_outreal(int channel, double value, int line);
void a_outlong(int channel, double value, int line);

// a_time.c, for -timing and -wait.
void a_wait(void);
void a_startTiming(void);

#endif
