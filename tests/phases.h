#pragma once
#include "metrics.h"

enum Phase {
    FORK_BEGIN, CLONE_BEGIN, CLONE_RETURN, CHILD_RECORDED, THREAD_CLOSED,
    WAIT_BEGIN, WAIT_RETURN, EXIT_VERIFIED, PROCESS_CLOSED, FORK_DONE,
    CHILD_RETURN, CHILD_EXIT, RESUME_BEGIN, RESUME_END, PHASE_COUNT
};

typedef struct {
    uint64_t stamp[PHASE_COUNT];
    uint64_t clock_pair;
    int child;
    unsigned previous_count;
} PhaseSample;

typedef struct {
    Report base;
    unsigned paired;
    PhaseSample rows[2][SAMPLES];
} PhaseReport;

void phase_mark(enum Phase point);
#ifdef RENEW_PROFILE
#include "nt-process.h"
int phase_suspended(void);
void phase_resume(const NativeProcessInfo *info);
#endif
