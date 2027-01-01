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
        double total=0;
        for(int i=0;i<SAMPLES;i++) total+=(double)v[i];
        printf("%s us mean=%.6f median=%.6f low=%.6f high=%.6f p90=%.6f p95=%.6f p99=%.6f\n",
               alloc==6?(k?"ftell-x256":"readdir-192"):
               alloc==5?(k?"snprintf-mixed-x256":"snprintf-dec-x256"):
               alloc==4?(k?"nsh-line-pipe":"nsh-line-external"):
               alloc==3?(k?"fork+execvp+wait":"fork+execve+wait"):
               alloc==2?(k?"open+read-4KiB+close":"stat"):
               alloc?(k?"map+touch+unmap-64KiB":"malloc+touch+free-256Bx256"):
                     (k?"pipe+fork+byte+wait":"fork+wait"),total/SAMPLES/1000.0,
               v[SAMPLES/2]/1000.0,v[0]/1000.0,v[SAMPLES-1]/1000.0,
               v[(90*SAMPLES-1)/100]/1000.0,v[(95*SAMPLES-1)/100]/1000.0,
               v[(99*SAMPLES-1)/100]/1000.0);
    }
}
