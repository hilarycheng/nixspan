#pragma once
#include "phases.h"
#include <stdio.h>

static uint64_t after_resume(const PhaseSample *row)
{
    uint64_t start=row->stamp[RESUME_END],end=row->stamp[CHILD_RETURN];
    return end>start?end-start:0;
}

static int schedule_results(const PhaseReport *report,int csv)
{
    static const char *const labels[]={
        "control","observed","first_active_by","first_wait","last_wait",
        "running","ready","waiting","unclassified","dominant_wait","warm_wake",
        "return_to_signal","kernel_counter","user_counter"
    };
    enum { FIELDS=sizeof(labels)/sizeof(labels[0]) };
    uint64_t values[FIELDS][SAMPLES],sums[FIELDS]={0};
    unsigned reasons[65]={0};
    if(csv){
        printf("sample,probes,switches,reason,cycles");
        for(int k=0;k<FIELDS;++k) printf(",%s_ns",labels[k]);
        putchar('\n');
    }
    for(int i=0;i<SAMPLES;++i){
        const ScheduleSample *s=&report->scheduling[i];
        uint64_t duration=after_resume(&report->rows[1][i]);
        uint64_t accounted=s->running+s->ready+s->waiting;
        if(report->rows[0][i].previous_count!=1 || report->rows[1][i].previous_count!=1 ||
           accounted>duration || s->dominant_ns>s->waiting || s->reason>64 ||
           s->first_active_by>duration || s->first_wait>s->last_wait || s->last_wait>duration ||
           s->woke<s->signal || s->signal<report->rows[1][i].stamp[CHILD_RETURN]) return 140;
        ++reasons[s->reason];
        uint64_t row[]={
            after_resume(&report->rows[0][i]),duration,s->first_active_by,s->first_wait,
            s->last_wait,s->running,s->ready,s->waiting,duration-accounted,
            s->dominant_ns,s->woke-s->signal,s->signal-report->rows[1][i].stamp[CHILD_RETURN],
            s->kernel,s->user
        };
        _Static_assert(ARRAYSIZE(row)==FIELDS,"schedule fields");
        if(csv) printf("%d,%u,%u,%u,%llu",i+1,s->probes,s->switches,s->reason,
                       (unsigned long long)s->cycles);
        for(int k=0;k<FIELDS;++k){
            values[k][i]=row[k];
            sums[k]+=row[k];
            if(csv) printf(",%llu",(unsigned long long)row[k]);
        }
        if(csv) putchar('\n');
    }
    if(csv) return fflush(stdout)?110:0;
    printf("warmup=%d pairs=%d first_* zero means unobserved\n",WARMUP,SAMPLES);
    puts("State times are sampled estimates. CPU counters can be coarser than one trial.");
    for(int k=0;k<FIELDS;++k){
        uint64_t *v=values[k];
        for(int i=1;i<SAMPLES;++i){
            uint64_t x=v[i];
            int j=i;
            while(j && v[j-1]>x){v[j]=v[j-1];--j;}
            v[j]=x;
        }
        printf("%-18s p50=%10.3f us p95=%10.3f us",labels[k],
               v[(50*SAMPLES-1)/100]/1000.0,v[(95*SAMPLES-1)/100]/1000.0);
        if(k>=5 && k<=8 && sums[1]) printf(" %6.2f%%",100.0*sums[k]/sums[1]);
        putchar('\n');
    }
    for(unsigned i=0;i<64;++i) if(reasons[i]) printf("dominant_reason=%u samples=%u\n",i,reasons[i]);
    if(reasons[64]) printf("no_stable_wait=%u\n",reasons[64]);
    return 0;
}
