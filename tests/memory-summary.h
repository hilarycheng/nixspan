#pragma once
#include "phases.h"
#include <stdio.h>

static int memory_ready(unsigned index)
{
    SYSTEM_INFO system;
    GetSystemInfo(&system);
    MEMORYSTATUSEX available={0};
    available.dwLength=sizeof(available);
    ULONGLONG required=(2ULL*memory_mib[index]+512)*MIB;
    return system.dwPageSize==PAGE_BYTES && GlobalMemoryStatusEx(&available) &&
           available.ullAvailPhys>=required && available.ullAvailPageFile>=required;
}

static int memory_results(const PhaseReport *report,unsigned index,int csv)
{
    static const char *const names[]={
        "clone","child_ready","wait_before_child","first_write","repeat_write","total"
    };
    enum { FIELDS=sizeof(names)/sizeof(names[0]) };
    uint64_t values[FIELDS][MEMORY_SAMPLES];
    unsigned mib=memory_mib[index];
    for(int mode=0;mode<2;++mode){
        const char *label=mode?"write":"idle";
        for(int i=0;i<MEMORY_SAMPLES;++i){
            const uint64_t *t=report->rows[mode][i].stamp;
            uint64_t first=mode?report->writes[i].first:0;
            uint64_t repeat=mode?report->writes[i].repeat:0;
            if(t[CHILD_EXIT]<t[CHILD_RETURN] || first>t[CHILD_EXIT]-t[CHILD_RETURN] ||
               repeat>t[CHILD_EXIT]-t[CHILD_RETURN]-first) return 112;
            uint64_t row[]={
                t[CLONE_RETURN]-t[CLONE_BEGIN],t[CHILD_RETURN]-t[CLONE_BEGIN],
                t[CHILD_RETURN]>t[WAIT_BEGIN]?t[CHILD_RETURN]-t[WAIT_BEGIN]:0,
                first,repeat,t[FORK_DONE]-t[FORK_BEGIN]
            };
            _Static_assert(sizeof(row)/sizeof(row[0])==FIELDS,"memory fields");
            if(csv) printf("%u,%u,%s,%d",mib,mib*(MIB/PAGE_BYTES),label,i+1);
            for(int k=0;k<FIELDS;++k){
                values[k][i]=row[k];
                if(csv) printf(",%llu",(unsigned long long)row[k]);
            }
            if(csv) printf("\n");
        }
        if(csv) continue;
        printf("%u MiB %s n=%d\n",mib,label,MEMORY_SAMPLES);
        for(int k=0;k<FIELDS;++k){
            if(!mode && (k==3 || k==4)) continue;
            uint64_t *v=values[k];
            for(int i=1;i<MEMORY_SAMPLES;++i){
                uint64_t x=v[i];
                int j=i;
                while(j && v[j-1]>x){v[j]=v[j-1];--j;}
                v[j]=x;
            }
            printf("  %-19s p50=%10.3f us p95=%10.3f us\n",names[k],
                   v[(50*MEMORY_SAMPLES-1)/100]/1000.0,v[(95*MEMORY_SAMPLES-1)/100]/1000.0);
        }
    }
    return fflush(stdout)?110:0;
}
