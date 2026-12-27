#pragma once
#include <config.h>
#include <errno.h>

/* libpipeline only calls nice for nonzero adjustments. Keep Windows job
   priorities unchanged and report the unsupported request to its caller. */
static inline int nice(int increment)
{
    (void)increment;
    errno = ENOTSUP;
    return -1;
}

/* libpipeline and man-db both use these private names. The Windows static
   archive has no ELF symbol visibility to separate the two debug states. */
#define init_debug nx_pipeline_init_debug
#define debug_level nx_pipeline_debug_level
#define debug nx_pipeline_debug
