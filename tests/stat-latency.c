#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

#ifdef NATIVE
__declspec(dllimport) long __stdcall NtQueryPerformanceCounter(long long *,long long *);
#endif

static uint64_t ticks(void)
{
#ifdef NATIVE
    long long t,f;
    if(NtQueryPerformanceCounter(&t,&f) || f<=0) return 0;
    return (uint64_t)(t/f)*1000000000+(uint64_t)(t%f)*1000000000/(uint64_t)f;
#else
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (uint64_t)t.tv_sec*1000000000+(uint64_t)t.tv_nsec;
#endif
}

int main(int argc,char **argv)
{
    if(argc!=2) return 2;
    struct stat st;
    for(int i=-10;i<99;i++){
        for(int k=0;k<2;k++){
            int which=(i+k+10)%2;
            uint64_t start=ticks();
            for(int j=0;j<64;j++){
                if((which?lstat(argv[1],&st):stat(argv[1],&st)) || !S_ISREG(st.st_mode)) return 3;
            }
            uint64_t end=ticks();
            if(!start || end<=start) return 4;
            if(i>=0) printf("%d %llu\n",which,(unsigned long long)((end-start)/64));
        }
    }
    return 0;
}
