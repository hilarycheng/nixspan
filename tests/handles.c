#include "internal.h"
#include "phases.h"

API NtCreateEvent(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,ULONG,BOOLEAN);
static HANDLE events[MAX_TEST_HANDLES];
static unsigned probe_count;

static unsigned self_count(void)
{
    ULONG count=0;
    if(NtQueryInformationProcess((HANDLE)(LONG_PTR)-1,(PROCESSINFOCLASS)20,
                                 &count,sizeof(count),NULL)!=0) _exit(97);
    return count;
}

unsigned handle_child_count(void)
{
    unsigned count=self_count();
    LARGE_INTEGER zero={0};
    for(unsigned i=0;i<probe_count;++i)
        if(NtWaitForSingleObject(events[i],FALSE,&zero)!=0) _exit(44);
    return count;
}

static int set_inheritance(unsigned count,BOOLEAN enabled,uint64_t *elapsed)
{
    uint64_t start=now_ns();
    for(unsigned i=0;i<count;++i)
        if(rt_inherit(events[i],enabled)) return 98;
    uint64_t stop=now_ns();
    if(!start || stop<start) return 99;
    *elapsed=stop-start;
    return 0;
}

static int samples(PhaseReport *report,unsigned count,unsigned parent,unsigned child)
{
    for(int i=-HANDLE_WARMUP;i<HANDLE_SAMPLES;++i){
        int slot=i<0?0:i;
        InheritTimes *change=&report->changes[slot];
        for(int j=0;j<2;++j){
            int inherit=(i+HANDLE_WARMUP+j)%2;
            PhaseSample *row=&report->rows[inherit][slot];
            probe_count=inherit && i<0?count:0;
            if(inherit){
                int rc=set_inheritance(count,TRUE,&change->enable);
                if(rc) return rc;
            }
            int rc=phase_measure(row,0,NULL);
            if(inherit){
                int restore=set_inheritance(count,FALSE,&change->restore);
                if(restore) return restore;
            }
            if(rc) return rc;
            if(row->child_handles!=child+(inherit?count:0)) return 100;
            if(self_count()!=parent+count) return 101;
        }
    }
    return 0;
}

int handle_scale(PhaseReport *report,unsigned index)
{
    if(index>=HANDLE_LEVELS) return 102;
    unsigned count=handle_counts[index];
    if(count>MAX_TEST_HANDLES) return 102;
    unsigned parent=self_count();
    PhaseSample *baseline=&report->rows[0][0];
    int rc=phase_measure(baseline,0,NULL);
    if(rc) return rc;
    if(self_count()!=parent) return 103;
    unsigned child=baseline->child_handles;
    report->parent_base=parent;
    report->child_base=child;
    unsigned created=0;
    for(;created<count;++created){
        if(NtCreateEvent(&events[created],SYNCHRONIZE,NULL,0,TRUE)!=0){
            rc=104;
            break;
        }
    }
    if(!rc && self_count()!=parent+count) rc=105;
    if(!rc) rc=samples(report,count,parent,child);
    while(created){
        if(NtClose(events[--created])!=0) rc=106;
    }
    if(self_count()!=parent) return 107;
    if(!rc) report->base.complete=HANDLE_SAMPLES;
    return rc;
}
