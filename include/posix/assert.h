#include <stdlib.h>
#undef assert
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#define assert(e) ((e)?(void)0:abort())
#endif
