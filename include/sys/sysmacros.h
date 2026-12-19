#pragma once
#include <sys/types.h>
/* Synthetic device pairs. The filesystem does not expose device nodes. */
static inline unsigned major(dev_t dev){return dev>>16;}
static inline unsigned minor(dev_t dev){return dev&65535u;}
static inline dev_t makedev(unsigned a,unsigned b){return (a<<16)|(b&65535u);}
