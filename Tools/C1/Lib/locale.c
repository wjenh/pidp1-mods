// locale.c - c1's localization, which has only the "C" locale.
// setlocale answers for it, and localeconv gives its fixed values,
// decimal_point "." and every other string empty, every char member
// CHAR_MAX, which C says means the value is not available.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.

#include <locale.h>
#include <limits.h>

// The "C" locale's name, setlocale's answer; C does not let the program
// change it.
static char gNameC[] = "C";

static struct lconv gConvC =
{
    ".", "", "", "", "", "", "", "", "", "",
    CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX,
    CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX
};

// Set or query the locale of a category, or of all with LC_ALL.
// "C" and "" (the native locale, which is "C") are the only names, and a
// NULL name queries.
// Returns "C", or NULL for any other name or a category C does not have,
// the locale then unchanged.
char *
setlocale(int category, const char *localeP)
{
    if( (category < LC_CTYPE) || (category > LC_ALL) || (category == 5) )
    {
        return NULL;
    }
    if( !localeP || (localeP[0] == '\0') || ((localeP[0] == 'C') && (localeP[1] == '\0')) )
    {
        return gNameC;
    }
    return NULL;
}

// The "C" locale's numeric and monetary conventions.
struct lconv *
localeconv(void)
{
    return &gConvC;
}
