#pragma once
#include <errno.h>

/* Native sockets have no named IPv6 scopes. Libevent also accepts a
   numeric zone and checks that syntax after a failed name lookup. */
static inline unsigned if_nametoindex(const char *name)
{
    (void)name;
    errno=ENXIO;
    return 0;
}
