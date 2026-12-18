#include "session.h"
#include <sys/wait.h>
#include "phases.h"

static volatile PhaseSample *current;
static int suspended;
static int tracking_handles;
static int scheduling;
NTSYSAPI NTSTATUS NTAPI NtResumeThread(HANDLE,PULONG);

int phase_suspended(void)
{
    return suspended;
}

void phase_mark(enum Phase point)
{
    uint64_t now=now_ns();
    if(!now) _exit(80);
    current->stamp[point]=now;
}

void phase_resume(const NativeProcessInfo *info)
{
    struct {
        NTSTATUS code;
        PVOID teb;
        HANDLE pid,tid;
        ULONG_PTR affinity;
        LONG priority,base;
    } thread;
    if(!info->tid || !info->thread || !info->pid ||
       (ULONG_PTR)info->pid==(ULONG_PTR)getpid() ||
       NtQueryInformationThread(info->thread,(THREADINFOCLASS)0,&thread,sizeof(thread),NULL)!=0 ||
       thread.pid!=info->pid || thread.tid!=info->tid ||
       current->stamp[CHILD_RETURN] || current->child) _exit(87);
    ULONG previous=0;
    if(scheduling) schedule_before(info);
    phase_mark(RESUME_BEGIN);
    NTSTATUS status=NtResumeThread(info->thread,&previous);
    phase_mark(RESUME_END);
    if(status!=0 || previous!=1) _exit(88);
    current->previous_count=previous;
    if(scheduling) schedule_after(info,current);
}

int phase_measure(PhaseSample *row,int pause,WriteTimes *writes)
{
    current=row;
    suspended=pause;
    current->child=0;
    current->previous_count=0;
    current->child_handles=0;
    for(int j=0;j<PHASE_COUNT;++j) current->stamp[j]=0;
    uint64_t before=now_ns();
    current->clock_pair=now_ns()-before;
    phase_mark(FORK_BEGIN);
    pid_t child=fork();
    if(child<0) return 82;
    if(!child){
        current->child=getpid();
        if(scheduling) schedule_child();
        if(tracking_handles) current->child_handles=handle_child_count();
        if(writes && memory_write(writes)) _exit(43);
        phase_mark(CHILD_EXIT);
        _exit(42);
    }
    int status;
    if(waitpid(child,&status,0)!=child || !WIFEXITED(status) || WEXITSTATUS(status)!=42)
        return 83;
    phase_mark(FORK_DONE);
    if(current->child!=child) return 84;
    const volatile uint64_t *t=current->stamp;
    for(int j=CLONE_BEGIN;j<=FORK_DONE;++j)
        if(t[j]<t[j-1]) return 85;
    if(t[CHILD_RETURN]<t[CLONE_BEGIN] || t[CHILD_EXIT]<t[CHILD_RETURN] ||
       t[WAIT_RETURN]<t[CHILD_EXIT]) return 86;
    if(pause && (current->previous_count!=1 || t[RESUME_BEGIN]<t[CHILD_RECORDED] ||
                 t[RESUME_END]<t[RESUME_BEGIN] || t[THREAD_CLOSED]<t[RESUME_END] ||
                 t[CHILD_RETURN]<t[RESUME_BEGIN])) return 89;
    return 0;
}

int main(int argc,char **argv)
{
    (void)argc;
    (void)argv;
    PhaseReport *report=open_session(L"TEST_REPORT",sizeof(PhaseReport));
    if(report->base.owner!=(DWORD)getppid() || report->base.worker!=(DWORD)getpid()) return 81;
    unsigned paired=report->paired;
    if(paired>1) return 90;
    unsigned memory_case=report->memory_case;
    unsigned handle_case=report->handle_case;
    unsigned schedule=report->schedule;
    if(schedule){
        if(schedule>2 || paired || memory_case || handle_case) return 108;
        scheduling=1;
        return schedule_test(report);
    }
    if(handle_case){
        if(paired || memory_case || handle_case>HANDLE_LEVELS) return 96;
        tracking_handles=1;
        return handle_scale(report,handle_case-1);
    }
    if(memory_case){
        if(paired || memory_case>MEMORY_LEVELS) return 91;
        return memory_scale(report,memory_case-1);
    }
    for(int i=-WARMUP;i<SAMPLES;++i){
        for(unsigned k=0;k<=paired;++k){
            int pause=paired?((i+WARMUP+(int)k)%2):0;
            int rc=phase_measure(&report->rows[pause][i<0?0:i],pause,NULL);
            if(rc) return rc;
        }
    }
    report->base.complete=SAMPLES;
    return 0;
}
