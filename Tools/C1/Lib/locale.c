// locale.c - c1's localization, which has only the "C" locale.
// setlocale answers for it, and localeconv gives its fixed values.
// decimal_point is ".", every other string is empty, and every char member
// is CHAR_MAX, which C says means the value is not available.
//
// 07-Dec-2026 claude - function definitions and locals laid out to the standard.
// 16-Dec-2026 claude - comments cleaned for the release.

#include <locale.h>
#include <limits.h>

// The "C" locale's name, setlocale's answer.
// C does not let the program change it.
static char gNameC[] = "C";

static struct lconv gConvC =
{
    ".", "", "", "", "", "", "", "", "", "",
    CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX,
    CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX
};

// Sets or queries the locale of a category, or of all with LC_ALL.
// "C" and "", the native locale, are the only names, and a NULL name queries.
// Returns "C", or NULL with nothing changed for another name or category.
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

// Returns the "C" locale's numeric and monetary conventions.
struct lconv *
localeconv(void)
{
    return &gConvC;
}
