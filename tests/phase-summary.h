#pragma once
#include "phases.h"
#include <stdio.h>

static uint64_t clip_wait(uint64_t t,uint64_t start,uint64_t stop)
{
    return t<start?start:(t>stop?stop:t);
}

static int phase_results(const PhaseReport *report,int csv,int suspended)
{
    static const char *const labels[]={
        "prepare","clone","record","verify_thread","resume","thread_close","wait_setup",
        "wait_before_child_return","wait_in_child","wait_after_exit_call",
        "verify_exit","process_close","finish","total",
        "wait_total","clone_start_to_child_return","child_return_to_exit_call","clock_pair",
        "clone_return_to_child_return","resume_begin_to_child_return","resume_end_to_child_return"
    };
    enum { VERIFY_THREAD=3, RESUME=4, TOTAL=13, RETURN_GAP=18,
           COLUMNS=sizeof(labels)/sizeof(labels[0]) };
    uint64_t values[COLUMNS][SAMPLES],sums[COLUMNS]={0};
    int early=0,overlap=0;
    if(csv && !suspended){
        if(report->paired) printf("mode,previous_count,");
        printf("sample");
        for(int k=0;k<COLUMNS;++k){
            if(!report->paired && (k==VERIFY_THREAD || k==RESUME || k>=RETURN_GAP)) continue;
            printf(",%s_ns",labels[k]);
        }
        printf("\n");
    }
    for(int i=0;i<SAMPLES;++i){
        const PhaseSample *row=&report->rows[suspended][i];
        const uint64_t *t=row->stamp;
        if(row->previous_count!=(unsigned)suspended) return 111;
        uint64_t begin=suspended?t[RESUME_BEGIN]:t[CHILD_RECORDED];
        uint64_t end=suspended?t[RESUME_END]:begin;
        uint64_t first=clip_wait(t[CHILD_RETURN],t[WAIT_BEGIN],t[WAIT_RETURN]);
        uint64_t last=clip_wait(t[CHILD_EXIT],t[WAIT_BEGIN],t[WAIT_RETURN]);
        uint64_t d[]={
            t[CLONE_BEGIN]-t[FORK_BEGIN],t[CLONE_RETURN]-t[CLONE_BEGIN],
            t[CHILD_RECORDED]-t[CLONE_RETURN],begin-t[CHILD_RECORDED],end-begin,
            t[THREAD_CLOSED]-end,
            t[WAIT_BEGIN]-t[THREAD_CLOSED],first-t[WAIT_BEGIN],last-first,t[WAIT_RETURN]-last,
            t[EXIT_VERIFIED]-t[WAIT_RETURN],t[PROCESS_CLOSED]-t[EXIT_VERIFIED],
            t[FORK_DONE]-t[PROCESS_CLOSED],t[FORK_DONE]-t[FORK_BEGIN],
            t[WAIT_RETURN]-t[WAIT_BEGIN],t[CHILD_RETURN]-t[CLONE_BEGIN],
            t[CHILD_EXIT]-t[CHILD_RETURN],row->clock_pair,
            t[CHILD_RETURN]>t[CLONE_RETURN]?t[CHILD_RETURN]-t[CLONE_RETURN]:0,
            suspended?t[CHILD_RETURN]-begin:0,
            suspended && t[CHILD_RETURN]>end?t[CHILD_RETURN]-end:0
        };
        _Static_assert(sizeof(d)/sizeof(d[0])==COLUMNS,"phase count");
        if(t[CHILD_RETURN]<t[CLONE_RETURN]) ++early;
        if(suspended && t[CHILD_RETURN]<end) ++overlap;
        uint64_t total=0;
        for(int k=0;k<TOTAL;++k) total+=d[k];
        if(!total || total!=d[TOTAL]) return 109;
        if(csv && report->paired)
            printf("%s,%u,",suspended?"suspended":"normal",row->previous_count);
        if(csv) printf("%d",i+1);
        for(int k=0;k<COLUMNS;++k){
            values[k][i]=d[k];
            sums[k]+=d[k];
            if(csv && (report->paired || (k!=VERIFY_THREAD && k!=RESUME && k<RETURN_GAP)))
                printf(",%llu",(unsigned long long)d[k]);
        }
        if(csv) printf("\n");
    }
    if(csv) return ferror(stdout)?110:0;
    printf("mode=%s warmup=%d samples=%d child_return_before_parent=%d\n",
           suspended?"suspended":"normal",WARMUP,SAMPLES,early);
    if(suspended) printf("previous_count=1 child_return_before_resume_end=%d\n",overlap);
    printf("%-30s %12s %12s %10s\n","phase","p50_us","p95_us","time_pct");
    for(int k=0;k<COLUMNS;++k){
        if(!suspended && (k==VERIFY_THREAD || k==RESUME || k>=COLUMNS-2)) continue;
        uint64_t *v=values[k];
        for(int j=1;j<SAMPLES;++j){
            uint64_t x=v[j];
            int n=j;
            while(n && v[n-1]>x){v[n]=v[n-1];--n;}
            v[n]=x;
        }
        if(k==TOTAL+1) puts("Overlapping intervals and clock calibration");
        printf("%-30s %12.3f %12.3f",labels[k],v[(50*SAMPLES-1)/100]/1000.0,
               v[(95*SAMPLES-1)/100]/1000.0);
        if(k<=TOTAL) printf(" %10.3f",100.0*sums[k]/sums[TOTAL]);
        printf("\n");
    }
    return 0;
}
