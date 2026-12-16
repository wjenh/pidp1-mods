// Replacements for the BSD versions of err.h's err, warn and their families.
// Each message starts with the program's name and goes to stderr.
// 16-Dec-2026 claude - headers added and comments cleaned for the release.
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>

/* The program's name, which c1 gives a package's files as __C1_PROG_NAME.
   BSD's crt0 gives it as __progname. */
#ifdef __C1_PROG_NAME
static const char *__compat_progname = __C1_PROG_NAME;
#else
static const char *__compat_progname = "prog";
#endif

// Prints the program's name and the formatted message, then exits with
// status eval.
void
verrx( int eval, const char *fmt, va_list ap )
{
    fprintf( stderr, "%s: ", __compat_progname );
    if( fmt != NULL )
    {
        vfprintf( stderr, fmt, ap );
    }

    fputc( '\n', stderr );
    exit( eval );
}

// Reports and exits as verrx does, the message's arguments given directly.
void
errx( int eval, const char *fmt, ... )
{
va_list ap;

    va_start( ap, fmt );
    verrx( eval, fmt, ap );
    va_end( ap );
}

// Prints the program's name, the formatted message and errno's text, then
// exits with status eval.
void
verr( int eval, const char *fmt, va_list ap )
{
int sverr;

    sverr = errno;
    fprintf( stderr, "%s: ", __compat_progname );
    if( fmt != NULL )
    {
        vfprintf( stderr, fmt, ap );
        fprintf( stderr, ": " );
    }

    fprintf( stderr, "%s\n", strerror(sverr) );
    exit( eval );
}

// Reports and exits as verr does, the message's arguments given directly.
void
err( int eval, const char *fmt, ... )
{
va_list ap;
    va_start( ap, fmt );
    verr( eval, fmt, ap );
    va_end( ap );
}

// Prints the program's name and the formatted message.
void
vwarnx( const char *fmt, va_list ap )
{
    fprintf( stderr, "%s: ", __compat_progname );
    if( fmt != NULL )
    {
        vfprintf( stderr, fmt, ap );
    }

    fputc( '\n', stderr );
}

// Reports as vwarnx does, the message's arguments given directly.
void
warnx( const char *fmt, ... )
{
va_list ap;
    va_start( ap, fmt );
    vwarnx( fmt, ap );
    va_end( ap );
}

// Prints the program's name, the formatted message and errno's text.
void
vwarn( const char *fmt, va_list ap )
{
int sverr;
    sverr = errno;

    fprintf( stderr, "%s: ", __compat_progname );
    if( fmt != NULL )
    {
        vfprintf( stderr, fmt, ap );
        fprintf( stderr, ": " );
    }

    fprintf( stderr, "%s\n", strerror(sverr) );
}

// Reports as vwarn does, the message's arguments given directly.
void
warn( const char *fmt, ... )
{
va_list ap;
    va_start( ap, fmt );
    vwarn( fmt, ap );
    va_end( ap );
}

// Reports and exits as verr does, naming the error code given rather than
// errno's.
void
verrc( int eval, int code, const char *fmt, va_list ap )
{
    fprintf( stderr, "%s: ", __compat_progname );
    if( fmt != NULL )
    {
        vfprintf( stderr, fmt, ap );
        fprintf( stderr, ": " );
    }

    fprintf( stderr, "%s\n", strerror(code) );
    exit( eval );
}

// Reports and exits as verrc does, the message's arguments given directly.
void
errc( int eval, int code, const char *fmt, ... )
{
va_list ap;
    va_start( ap, fmt );
    verrc( eval, code, fmt, ap );
    va_end( ap );
}

// Reports as vwarn does, naming the error code given rather than errno's.
void
vwarnc( int code, const char *fmt, va_list ap )
{
    fprintf( stderr, "%s: ", __compat_progname );
    if( fmt != NULL )
    {
        vfprintf( stderr, fmt, ap );
        fprintf( stderr, ": " );
    }

    fprintf( stderr, "%s\n", strerror(code) );
}

// Reports as vwarnc does, the message's arguments given directly.
void
warnc( int code, const char *fmt, ... )
{
va_list ap;
    va_start( ap, fmt );
    vwarnc( code, fmt, ap );
    va_end( ap );
}
