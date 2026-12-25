#pragma once
#include <stdio.h>
#include "metrics.h"

static void summarize(Samples *data,int alloc)
{
    for(int k=0;k<CASES;++k){
        uint64_t *v=data->ns[k];
        for(int i=1;i<SAMPLES;++i){
            uint64_t x=v[i];
            int j=i;
            while(j>0 && v[j-1]>x){
                v[j]=v[j-1];
                --j;
            }
            v[j]=x;
        }
        printf("%s warmup=%d n=%d p50=%.3f us p95=%.3f us\n",
               alloc==6?(k?"ftell-x256":"readdir-192"):
               alloc==5?(k?"snprintf-mixed-x256":"snprintf-dec-x256"):
               alloc==4?(k?"nsh-line-pipe":"nsh-line-external"):
               alloc==3?(k?"fork+execvp+wait":"fork+execve+wait"):
               alloc==2?(k?"open+read-4KiB+close":"stat"):
               alloc?(k?"map+touch+unmap-64KiB":"malloc+touch+free-256Bx256"):
                     (k?"pipe+fork+byte+wait":"fork+wait"),WARMUP,SAMPLES,
               v[(50*SAMPLES-1)/100]/1000.0,v[(95*SAMPLES-1)/100]/1000.0);
    }
}
