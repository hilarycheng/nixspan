#pragma once
#include "phases.h"
#include <stdio.h>

static const char *const handle_fields[]={
    "enable","clone","child_ready","wait_before_child","exit_to_wake",
    "close_process","fork_wait","restore","with_flags"
};

static void handle_header(void)
{
    printf("events,mode,sample,parent_count,child_count,child_base");
    for(unsigned k=0;k<ARRAYSIZE(handle_fields);++k) printf(",%s_ns",handle_fields[k]);
    printf("\n");
}

static int handle_results(const PhaseReport *report,unsigned index,int csv)
{
    unsigned count=handle_counts[index];
    uint64_t values[ARRAYSIZE(handle_fields)][HANDLE_SAMPLES];
    for(int inherit=0;inherit<2;++inherit){
        const char *label=inherit?"inherit":"private";
        unsigned expected=report->child_base+(inherit?count:0);
        for(int i=0;i<HANDLE_SAMPLES;++i){
            const PhaseSample *sample=&report->rows[inherit][i];
            if(sample->child_handles!=expected) return 114;
            const uint64_t *t=sample->stamp;
            uint64_t enable=inherit?report->changes[i].enable:0;
            uint64_t restore=inherit?report->changes[i].restore:0;
            uint64_t total=t[FORK_DONE]-t[FORK_BEGIN];
            uint64_t row[]={
                enable,t[CLONE_RETURN]-t[CLONE_BEGIN],t[CHILD_RETURN]-t[CLONE_BEGIN],
                t[CHILD_RETURN]>t[WAIT_BEGIN]?t[CHILD_RETURN]-t[WAIT_BEGIN]:0,
                t[WAIT_RETURN]-t[CHILD_EXIT],t[PROCESS_CLOSED]-t[EXIT_VERIFIED],
                total,restore,enable+total+restore
            };
            _Static_assert(ARRAYSIZE(row)==ARRAYSIZE(handle_fields),"handle fields");
            if(csv) printf("%u,%s,%d,%u,%u,%u",count,label,i+1,
                           report->parent_base+count,sample->child_handles,report->child_base);
            for(unsigned k=0;k<ARRAYSIZE(row);++k){
                values[k][i]=row[k];
                if(csv) printf(",%llu",(unsigned long long)row[k]);
            }
            if(csv) printf("\n");
        }
        if(csv) continue;
        printf("events=%u mode=%s parent=%u child=%u n=%d\n",count,label,
               report->parent_base+count,expected,HANDLE_SAMPLES);
        for(unsigned k=0;k<ARRAYSIZE(handle_fields);++k){
            uint64_t *v=values[k];
            for(int i=1;i<HANDLE_SAMPLES;++i){
                uint64_t x=v[i];
                int j=i;
                while(j && v[j-1]>x){v[j]=v[j-1];--j;}
                v[j]=x;
            }
            printf("  %-19s p50=%10.3f us p95=%10.3f us\n",handle_fields[k],
                   v[(50*HANDLE_SAMPLES-1)/100]/1000.0,v[(95*HANDLE_SAMPLES-1)/100]/1000.0);
        }
    }
    return fflush(stdout)?110:0;
}
