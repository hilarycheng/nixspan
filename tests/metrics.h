#pragma once
#include <stdint.h>
enum { WARMUP=5, SAMPLES=101, CASES=2 };
typedef struct {
    uint64_t ns[CASES][SAMPLES];
} Samples;
typedef struct {
    unsigned owner,worker,complete;
    Samples data;
} Report;
uint64_t now_ns(void);
int publish(const Samples *data);

#ifdef NATIVE
typedef struct {
    unsigned handles;
    uint64_t allocations,descriptors;
} Resources;
Resources resources(void);
int resources_match(Resources before);
#endif
