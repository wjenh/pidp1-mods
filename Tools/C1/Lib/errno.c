// errno.c - c1's errno, set by the descriptor and stream functions when
// they fail, and by the mathematical functions and strtod (EDOM, ERANGE),
// never cleared by them.
// It is linked only when the program reaches it.
//

#include <errno.h>

int errno;
