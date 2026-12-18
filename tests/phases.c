#include "session.h"
#include <sys/wait.h>
#include "phases.h"

static volatile PhaseSample *current;

void phase_mark(enum Phase point)
{
    uint64_t now=now_ns();
    if(!now) _exit(80);
    current->stamp[point]=now;
}

int main(void)
{
    PhaseReport *report=open_session(L"TEST_REPORT",sizeof(PhaseReport));
    if(report->base.owner!=(DWORD)getppid() || report->base.worker!=(DWORD)getpid()) return 81;
    for(int i=-WARMUP;i<SAMPLES;++i){
        current=&report->rows[i<0?0:i];
        current->child=0;
        uint64_t before=now_ns();
        current->clock_pair=now_ns()-before;
        phase_mark(FORK_BEGIN);
        pid_t child=fork();
        if(child<0) return 82;
        if(!child){
            current->child=getpid();
            phase_mark(CHILD_EXIT);
            _exit(42);
        }
        int status;
        if(waitpid(child,&status,0)!=child || !WIFEXITED(status) || WEXITSTATUS(status)!=42)
            return 83;
        phase_mark(FORK_DONE);
        if(current->child!=child) return 84;
        for(int j=CLONE_BEGIN;j<=FORK_DONE;++j)
            if(current->stamp[j]<current->stamp[j-1]) return 85;
        if(current->stamp[CHILD_RETURN]<current->stamp[CLONE_BEGIN] ||
           current->stamp[CHILD_EXIT]<current->stamp[CHILD_RETURN] ||
           current->stamp[WAIT_RETURN]<current->stamp[CHILD_EXIT]) return 86;
    }
    report->base.complete=SAMPLES;
    return 0;
}
