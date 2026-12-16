/* assert.h - c1's diagnostics.
   assert(e) does nothing when e is true.
   When e is false, the library's __assert writes "Assertion failed: e,
   file F, line N" to stderr, as C89 words it, and calls abort, which is
   fault 6.
   The message leaves out C99's function name, since c1 has no __func__.
   With NDEBUG defined where this header is included, assert(e) is
   ((void)0) and e is not evaluated.
   The header has no include guard, as C requires, so each include follows
   NDEBUG as it then stands.

   16-Dec-2026 claude - comments cleaned for the release.
*/

#undef assert

#ifdef NDEBUG

#define assert(e) ((void)0)

#else

void __assert(const char *expr, const char *file, int line);

#define assert(e) ((e) ? (void)0 : __assert(#e, __FILE__, __LINE__))

#endif
