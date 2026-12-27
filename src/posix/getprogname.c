#include <stdlib.h>

const char *nx_program_name(void);

/* Keep this in its own archive member. Applications such as coreutils
   can supply a program name override without pulling in a second copy. */
const char *getprogname(void)
{
    return nx_program_name();
}
