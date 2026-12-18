#pragma once
#include "metrics.h"

enum Phase {
    FORK_BEGIN, CLONE_BEGIN, CLONE_RETURN, CHILD_RECORDED, THREAD_CLOSED,
    WAIT_BEGIN, WAIT_RETURN, EXIT_VERIFIED, PROCESS_CLOSED, FORK_DONE,
    CHILD_RETURN, CHILD_EXIT, PHASE_COUNT
};

typedef struct {
    uint64_t stamp[PHASE_COUNT];
    uint64_t clock_pair;
    int child;
} PhaseSample;

typedef struct {
    Report base;
    PhaseSample rows[SAMPLES];
} PhaseReport;

void phase_mark(enum Phase point);
