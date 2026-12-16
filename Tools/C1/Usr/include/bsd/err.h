#ifndef COMPAT_BSD_ERR_H
#define COMPAT_BSD_ERR_H
// This is part of a compatibility library for helping with compiling BSD C programs.
// Implemented here are the errx functions.

#pragma library(bsd)

#include <sys/cdefs.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>

// The errx functions
void verrx( int eval, const char *fmt, va_list ap );
void errx( int eval, const char *fmt, ... );
void verr( int eval, const char *fmt, va_list ap );
void err( int eval, const char *fmt, ... );
void vwarnx( const char *fmt, va_list ap );
void warnx( const char *fmt, ... );
void vwarn( const char *fmt, va_list ap );
void warn( const char *fmt, ... );

// The c forms name the error code given, not errno's.
void verrc( int eval, int code, const char *fmt, va_list ap );
void errc( int eval, int code, const char *fmt, ... );
void vwarnc( int code, const char *fmt, va_list ap );
void warnc( int code, const char *fmt, ... );

#endif
