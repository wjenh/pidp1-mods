// error.c - the errors of a run, and its end.
#include <stdlib.h>
#ifdef CHECK
#include <stdio.h>
#endif
#include "snobol.h"

static const char *const messages[] =
{
    "ILLEGAL DATA TYPE",
    "ERROR IN ARITHMETIC OPERATION",
    "ERRONEOUS ARRAY OR TABLE REFERENCE",
    "NULL STRING IN ILLEGAL CONTEXT",
    "UNDEFINED FUNCTION OR OPERATION",
    "ERRONEOUS PROTOTYPE",
    "UNKNOWN KEYWORD",
    "VARIABLE NOT PRESENT WHERE REQUIRED",
    "ENTRY POINT OF FUNCTION NOT LABEL",
    "ILLEGAL ARGUMENT TO PRIMITIVE FUNCTION",
    "READING ERROR",
    "ILLEGAL I/O UNIT",
    "LIMIT ON DEFINED DATA TYPES EXCEEDED",
    "NEGATIVE NUMBER IN ILLEGAL CONTEXT",
    "STRING OVERFLOW",
    "OVERFLOW DURING PATTERN MATCHING",
    "ERROR IN SNOBOL4 SYSTEM",
    "RETURN FROM LEVEL ZERO",
    "FAILURE DURING GOTO EVALUATION",
    "INSUFFICIENT STORAGE TO CONTINUE",
    "STACK OVERFLOW",
    "LIMIT ON STATEMENT EXECUTION EXCEEDED",
    "OBJECT EXCEEDS SIZE LIMIT",
    "UNDEFINED OR ERRONEOUS GOTO",
    "INCORRECT NUMBER OF ARGUMENTS",
    "LIMIT ON COMPILATION ERRORS EXCEEDED",
    "ERRONEOUS END STATEMENT",
    "EXECUTION OF STATEMENT WITH COMPILATION ERROR",
    "ERRONEOUS INCLUDE STATEMENT",
    "CANNOT OPEN INCLUDE FILE"
};

static int over;                // 1 once the run has ended by itself

static void leave(int status) NEVER_RETURNS;

// Ends the program with a status, after what is written at the end of a run.
static void
leave(int status)
{
    over = 1;
    reportEnd();
#ifdef CHECK
    fprintf(stderr, "collections: %d young, %d whole\n", machine.youngCollections,
            machine.fullCollections);
#endif
    exit(status);
}

// Tells which statement was being run.
static void
tellWhere(void)
{
    tell(" IN STATEMENT ");
    tellNumber(NUMBER(machine.statement));
    tell(" AT LEVEL ");
    tellNumber(machine.level);
    tellLine();
}

// Tells what an error is and ends the run.
// It does not return, and does not allocate.
void
stopRun(int error)
{
    tell("ERROR ");
    tellNumber(error);
    tellWhere();
    tell(messages[error - 1]);
    tellLine();
    leave(1);
}

// Counts an error against &ERRLIMIT.
// Returns when the program goes on, with the statement to be failed.
// The value is NULL_STRING, or WANT_TRACE when &ERRTYPE has a trace that run() must do first.
word
raiseError(int error)
{
    machine.errorType = error;
    if( (error > LAST_ORDINARY) || (machine.keyword[KEY_ERRLIMIT] <= 0) )
    {
        stopRun(error);
    }
    machine.keyword[KEY_ERRLIMIT]--;
    return( machine.tracing? traceKeyword(KEY_ERRTYPE): NULL_STRING );
}

// Ends a run that came to its end.
void
endRun(void)
{
    leave((int)machine.keyword[KEY_CODE]);
}

#ifdef __c1__
// Tells that the run was stopped from the console, when it had not ended by itself.
// exit calls it.
void
cutRun(void)
{
    if( !over )
    {
        over = 1;
        tell("CUT BY SYSTEM");
        tellWhere();
        reportEnd();
    }
}
#endif
