#include "internal.h"
#include "phases.h"
#include <intrin.h>

API NtCreateEvent(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,ULONG,BOOLEAN);
API NtSetEvent(HANDLE,PLONG);
API NtSuspendThread(HANDLE,PULONG);
API NtResumeThread(HANDLE,PULONG);
API NtGetContextThread(HANDLE,PCONTEXT);
API NtQueryVirtualMemory(HANDLE,PVOID,ULONG,PVOID,SIZE_T,PSIZE_T);

enum { POLL_NS=25000, LIMIT_NS=100000000, REASONS=64 };
enum { READY=1, RUNNING=2, STANDBY=3, WAITING=5, DEFERRED=7 };
static HANDLE gate;
static volatile ScheduleSample *result;
static ULONG before_switches;
static uint64_t reasons[REASONS];

static void sample_pc(const NativeProcessInfo *info,const volatile PhaseSample *sample)
{
    static CONTEXT context;
    static struct { UNICODE_STRING name; WCHAR path[1024]; } file;
    ULONG old=0;
    context.ContextFlags=CONTEXT_CONTROL;
    uint64_t begin=now_ns();
    if(begin-sample->stamp[RESUME_END]>=5000000 || sample->stamp[CHILD_RETURN]) return;
    if(NtSuspendThread(info->thread,&old)!=0) _exit(143);
    NTSTATUS status=NtGetContextThread(info->thread,&context);
    int late=sample->stamp[CHILD_RETURN]!=0;
    ULONG count=0;
    if(NtResumeThread(info->thread,&count)!=0 || old!=0 || count!=1) _exit(144);
    if(status!=0) _exit(145);
    uint64_t end=now_ns();
    result->offset_ns=(unsigned)(begin-sample->stamp[RESUME_END]);
    result->pause_ns=(unsigned)(end-begin);
    if(late || end-sample->stamp[RESUME_END]>5000000) return;
    MEMORY_BASIC_INFORMATION region;
    PVOID pc=(PVOID)context.Rip;
    if(NtQueryVirtualMemory(info->process,pc,0,&region,sizeof(region),NULL)!=0 ||
       region.Type!=MEM_IMAGE || !region.AllocationBase ||
       NtQueryVirtualMemory(info->process,pc,2,&file,sizeof(file),NULL)!=0) return;
    unsigned n=file.name.Length/sizeof(WCHAR);
    if(!n || n>ARRAYSIZE(file.path) || file.name.Buffer!=file.path) return;
    unsigned start=n;
    while(start && file.path[start-1]!=L'\\') --start;
    if(n-start>=sizeof(result->image)) return;
    for(unsigned i=start;i<n;++i){
        WCHAR c=file.path[i];
        result->image[i-start]=(c>=33 && c<=126 && c!=',')?(char)c:'_';
    }
    result->image[n-start]=0;
    result->rva=(unsigned)(context.Rip-(ULONG_PTR)region.AllocationBase);
}

typedef struct {
    LARGE_INTEGER created,exited,kernel,user;
} ThreadTimes;

typedef struct {
    ULONG64 accumulated,current;
} ThreadCycles;

static ThreadTimes initial_times;
static ThreadCycles initial_cycles;

static void counters(HANDLE thread,ThreadTimes *times,ThreadCycles *cycles)
{
    if(NtQueryInformationThread(thread,(THREADINFOCLASS)1,times,sizeof(*times),NULL)!=0 ||
       NtQueryInformationThread(thread,(THREADINFOCLASS)23,cycles,sizeof(*cycles),NULL)!=0)
        _exit(141);
}

static void snapshot(const NativeProcessInfo *info,SYSTEM_THREAD_INFORMATION *state)
{
    NTSTATUS status=NtQueryInformationThread(info->thread,(THREADINFOCLASS)40,
                                            state,sizeof(*state),NULL);
    if(status!=0) _exit(130);
    if(state->ClientId.UniqueProcess!=info->pid || state->ClientId.UniqueThread!=info->tid)
        _exit(131);
}

static int parked(const SYSTEM_THREAD_INFORMATION *state)
{
    return state->ThreadState==WAITING && (state->WaitReason==5 || state->WaitReason==12);
}

void schedule_before(const NativeProcessInfo *info)
{
    if(!result) return;
    SYSTEM_THREAD_INFORMATION state;
    snapshot(info,&state);
    before_switches=state.Reserved3;
    counters(info->thread,&initial_times,&initial_cycles);
}

static void account(const SYSTEM_THREAD_INFORMATION *state,uint64_t ns)
{
    switch(state->ThreadState){
    case RUNNING:
        result->running+=ns;
        break;
    case READY:
    case STANDBY:
    case DEFERRED:
        result->ready+=ns;
        break;
    case WAITING:
        if(parked(state)) break;
        result->waiting+=ns;
        if(state->WaitReason<REASONS) reasons[state->WaitReason]+=ns;
        break;
    }
}

void schedule_after(const NativeProcessInfo *info,const volatile PhaseSample *sample)
{
    if(!result) return;
    SYSTEM_THREAD_INFORMATION previous={0},state;
    uint64_t start=sample->stamp[RESUME_END],last=0;
    while(!sample->stamp[CHILD_RETURN]){
        uint64_t begin=now_ns();
        if(begin<start || begin-start>LIMIT_NS) break;
        if(last && begin-last<POLL_NS){YieldProcessor();continue;}
        snapshot(info,&state);
        uint64_t end=now_ns();
        if(sample->stamp[CHILD_RETURN]) break;
        if(end<begin) _exit(132);
        if(result->target_ns && !result->offset_ns && !result->first_wait &&
           state.ThreadState==RUNNING && end-start>=result->target_ns && end-start<5000000)
            sample_pc(info,sample);
        ++result->probes;
        result->switches=state.Reserved3-before_switches;
        if(!result->first_active_by && (result->switches || state.ThreadState==RUNNING ||
           (state.ThreadState==WAITING && !parked(&state))))
            result->first_active_by=end-start;
        if(state.ThreadState==WAITING && !parked(&state)){
            if(!result->first_wait) result->first_wait=end-start;
            result->last_wait=end-start;
        }
        if(last && end-last<=4*POLL_NS && state.ThreadState==previous.ThreadState &&
           state.Reserved3==previous.Reserved3 &&
           (state.ThreadState!=WAITING || state.WaitReason==previous.WaitReason))
            account(&state,end-last);
        previous=state;
        last=end;
    }
    for(unsigned i=0;i<REASONS;++i){
        if(reasons[i]>result->dominant_ns){
            result->reason=i;
            result->dominant_ns=reasons[i];
        }
    }
    uint64_t limit=now_ns()+LIMIT_NS;
    for(;;){
        if(now_ns()>limit) _exit(133);
        if(sample->child!=(pid_t)(ULONG_PTR)info->pid){YieldProcessor();continue;}
        snapshot(info,&state);
        if(state.ThreadState==WAITING && (state.WaitReason==6 || state.WaitReason==13)) break;
        YieldProcessor();
    }
    ThreadTimes times;
    ThreadCycles cycles;
    counters(info->thread,&times,&cycles);
    if(times.created.QuadPart!=initial_times.created.QuadPart ||
       times.kernel.QuadPart<initial_times.kernel.QuadPart ||
       times.user.QuadPart<initial_times.user.QuadPart ||
       cycles.accumulated<initial_cycles.accumulated) _exit(142);
    result->kernel=(times.kernel.QuadPart-initial_times.kernel.QuadPart)*100;
    result->user=(times.user.QuadPart-initial_times.user.QuadPart)*100;
    result->cycles=cycles.accumulated-initial_cycles.accumulated;
    result->signal=now_ns();
    if(NtSetEvent(gate,NULL)!=0) _exit(134);
}

void schedule_child(void)
{
    if(!result) return;
    LARGE_INTEGER timeout={.QuadPart=-20000000};
    if(NtWaitForSingleObject(gate,FALSE,&timeout)!=0) _exit(135);
    result->woke=now_ns();
}

static void reset_sample(ScheduleSample *row)
{
    result=row;
    result->first_active_by=result->first_wait=result->last_wait=0;
    result->running=result->ready=result->waiting=result->dominant_ns=0;
    result->signal=result->woke=0;
    result->target_ns=result->offset_ns=result->pause_ns=result->rva=0;
    result->image[0]=0;
    result->user=result->kernel=result->cycles=0;
    result->reason=REASONS;
    result->switches=result->probes=0;
    for(unsigned i=0;i<REASONS;++i) ((volatile uint64_t *)reasons)[i]=0;
}

int schedule_test(PhaseReport *report)
{
    if(NtCreateEvent(&gate,SYNCHRONIZE|EVENT_MODIFY_STATE,NULL,1,FALSE)!=0) return 136;
    if(rt_inherit(gate,TRUE)) return 137;
    for(int i=-WARMUP;i<SAMPLES;++i){
        int slot=i<0?0:i;
        for(int j=0;j<2;++j){
            int observe=(i+WARMUP+j)%2;
            result=NULL;
            if(observe) reset_sample(&report->scheduling[slot]);
            if(observe && report->schedule==2)
                result->target_ns=(unsigned)((slot*37)%SAMPLES)*5000000u/SAMPLES+1000u;
            PhaseSample *sample=&report->rows[observe][slot];
            int rc=phase_measure(sample,1,NULL);
            if(rc) return rc;
            if(observe && (!result->signal || result->woke<result->signal ||
               result->signal<sample->stamp[CHILD_RETURN] ||
               result->woke>sample->stamp[CHILD_EXIT])) return 138;
        }
    }
    if(NtClose(gate)!=0) return 139;
    report->base.complete=SAMPLES;
    return 0;
}
