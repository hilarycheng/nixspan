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
    unsigned child_handles;
} PhaseSample;

#define HANDLE_SAMPLES SAMPLES
enum { HANDLE_WARMUP=WARMUP, MAX_TEST_HANDLES=16384 };
static const unsigned handle_counts[]={0,16,64,256,1024,4096,MAX_TEST_HANDLES};
#define HANDLE_LEVELS (sizeof(handle_counts)/sizeof(handle_counts[0]))
_Static_assert(HANDLE_SAMPLES<=SAMPLES,"handle sample storage");

typedef struct {
    uint64_t enable,restore;
} InheritTimes;

#define MEMORY_SAMPLES SAMPLES
enum { MEMORY_WARMUP=WARMUP, PAGE_BYTES=4096, MIB=1048576 };
static const unsigned memory_mib[]={0,1,16,64,256,512};
#define MEMORY_LEVELS (sizeof(memory_mib)/sizeof(memory_mib[0]))
_Static_assert(MEMORY_SAMPLES<=SAMPLES,"sample storage");

typedef struct {
    uint64_t first,repeat;
} WriteTimes;

typedef struct {
    uint64_t first_active_by,first_wait,last_wait;
    uint64_t running,ready,waiting,dominant_ns;
    uint64_t signal,woke,kernel,user,cycles;
    unsigned reason,switches,probes;
    unsigned target_ns,offset_ns,pause_ns,rva;
    char image[64];
} ScheduleSample;

typedef struct {
    Report base;
    unsigned paired;
    unsigned memory_case;
    unsigned handle_case,parent_base,child_base;
    unsigned schedule;
    InheritTimes changes[HANDLE_SAMPLES];
    WriteTimes writes[MEMORY_SAMPLES];
    PhaseSample rows[2][SAMPLES];
    ScheduleSample scheduling[SAMPLES];
} PhaseReport;

void phase_mark(enum Phase point);
#ifdef RENEW_PROFILE
#include "core/nt-process.h"
int phase_suspended(void);
void phase_resume(const NativeProcessInfo *info);
int phase_measure(PhaseSample *row,int pause,WriteTimes *writes);
int memory_scale(PhaseReport *report,unsigned level);
int memory_write(WriteTimes *writes);
int handle_scale(PhaseReport *report,unsigned index);
unsigned handle_child_count(void);
int schedule_test(PhaseReport *report);
void schedule_before(const NativeProcessInfo *info);
void schedule_after(const NativeProcessInfo *info,const volatile PhaseSample *sample);
void schedule_child(void);
#endif
