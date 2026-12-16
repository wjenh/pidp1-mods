// args.c - main's command line, __c1_argsmain, which the start-up code
// calls in place of main when the program names #pragma args or main
// takes (int, char **).
// It sets argv[0] to the program's name.
// Under the pragma, on a console with input, it writes the prompt, reads
// one line through the line editor, stdio.c's getchar, splits it into
// words, and calls main with them.
// The typewriter and DCS2 have input, and the punch does not.
// The prompt is the pragma's, or for the bare pragma "> ", the name and a
// blank.
// It returns main's result, which the start-up code keeps as the
// program's status.
//
// main.c defines these when it compiles the library for a program that
// needs this file:
//     __C1_ARGS_MAIN     main's parameters, 0 or 2
//     __C1_ARGS_READ     defined under the pragma
//     __C1_ARGS_NAME     argv[0], a C literal
//     __C1_ARGS_PROMPT   the pragma's prompt, a C literal, when it names one
// Without __C1_ARGS_MAIN the file is empty, so a program without either
// form pays nothing.
//
// The words are split at blanks and tabs, quoted as the shell quotes.
// '...' keeps every char.
// "..." keeps every char but a backslash before ", \, $ or `, which takes
// that char.
// Outside quotes a backslash takes the next char.
// A word may join quoted and plain parts, "" is an empty word, and an
// unended quote runs to the line's end.
// The line and the pointers are uninitialized statics, so each start, a
// restart without reloading included, reads and splits a separate line.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#ifdef __C1_ARGS_MAIN

#include <stdio.h>
#include <pdp1/console.h>

#define ARGS_LINE 128           // the line editor's 127 chars and a 0
#define ARGS_WORDS 66           // argv[0], 64 words in 127 chars, NULL

#if __C1_ARGS_MAIN == 2
int main(int argc, char **argv);
#else
int main(void);
#endif

static char *gArgv[ARGS_WORDS];

#ifdef __C1_ARGS_READ
#ifdef __C1_ARGS_PROMPT
#define ARGS_PROMPT __C1_ARGS_PROMPT
#else
#define ARGS_PROMPT "> " __C1_ARGS_NAME " "  // FIODEC has no $
#endif

static char gArgsLine[ARGS_LINE];

// Writes the prompt and reads one line of the console into gArgsLine, to
// its newline, which is not kept.
// Chars past the line's room, which the line editor never gives, are
// dropped.
static void
argsRead(void)
{
const char *pP;
int c;
int len;

    for( pP = ARGS_PROMPT; *pP; pP++ )
    {
        putchar(*pP);
    }
    len = 0;
    for( ;; )
    {
        c = getchar();
        if( (c == EOF) || (c == '\n') )
        {
            break;
        }
        if( len < (ARGS_LINE - 1) )
        {
            gArgsLine[len] = c;
            len++;
        }
    }
    gArgsLine[len] = 0;
}

// Splits gArgsLine's words into gArgv from argv[1], each made in place,
// its quotes and backslashes taken out by the shell's rules above.
// Returns argc, which counts the words and argv[0].
static int
argsSplit(void)
{
char *sP;
char *dP;
int argc;
int quote;
int c;

    argc = 1;
    sP = gArgsLine;
    for( ;; )
    {
        while( (*sP == ' ') || (*sP == '\t') )
        {
            sP++;
        }
        if( (*sP == 0) || (argc >= (ARGS_WORDS - 1)) )
        {
            break;
        }
        // The word is written over its text, which is safe because dP
        // never passes sP.
        dP = sP;
        gArgv[argc] = dP;
        argc++;
        quote = 0;
        while( (*sP != 0) && (quote || ((*sP != ' ') && (*sP != '\t'))) )
        {
            c = *sP;
            sP++;
            if( quote == '\'' )
            {
                if( c == '\'' )
                {
                    quote = 0;
                }
                else
                {
                    *dP = c;
                    dP++;
                }
            }
            else if( (c == '\\') && (*sP != 0)
                     && (!quote || (*sP == '"') || (*sP == '\\') || (*sP == '$') || (*sP == '`')) )
            {
                *dP = *sP;
                dP++;
                sP++;
            }
            else if( quote && (c == '"') )
            {
                quote = 0;
            }
            else if( !quote && ((c == '"') || (c == '\'')) )
            {
                quote = c;
            }
            else
            {
                *dP = c;
                dP++;
            }
        }
        if( *sP != 0 )
        {
            // Steps past the blank or tab that ended the word, which the
            // word's 0 can overwrite.
            sP++;
        }
        *dP = 0;
    }
    return argc;
}
#endif

// Calls main with its command line, for the start-up code's C1_ARGS call
// in crt0.am1.
// Returns main's result.
int
__c1_argsmain(void)
{
int argc;

    gArgv[0] = __C1_ARGS_NAME;
    argc = 1;
#ifdef __C1_ARGS_READ
    if( console_which() != CONSOLE_PUNCH )
    {
        argsRead();
        argc = argsSplit();
    }
#endif
    gArgv[argc] = NULL;
#if __C1_ARGS_MAIN == 2
    return main(argc, gArgv);
#else
    return main();
#endif
}

#endif
