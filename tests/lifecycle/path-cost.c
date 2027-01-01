#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

__declspec(dllimport) long __stdcall NtQueryPerformanceCounter(long long *,long long *);

static int spellings(void)
{
    struct stat a,b;
    char name[1024];
    if(!getcwd(name,sizeof name) || name[0]!='/' || name[2]!='/' ||
       stat(name,&a) || stat(".",&b) || a.st_dev!=b.st_dev || a.st_ino!=b.st_ino) return 1;
    name[0]=name[1]&~32;
    name[1]=':';
    if(stat(name,&b) || a.st_dev!=b.st_dev || a.st_ino!=b.st_ino) return 2;
    for(char *p=name;*p;p++) if(*p=='/') *p='\\';
    if(stat(name,&b) || a.st_dev!=b.st_dev || a.st_ino!=b.st_ino) return 3;
    return 0;
}

int main(void)
{
    static const char *paths[]={
        ".git/refs/heads/nxbranch",
        ".git/refs/heads/nx-absent",
        ".git/refs/heads/nx-missing/leaf"
    };
    int rc=spellings();
    if(rc) return rc;
    for(int i=-10;i<99;i++){
        for(int j=0;j<3;j++){
            int entry=(i+j+12)%3;
            long long begin,end,freq;
            if(NtQueryPerformanceCounter(&begin,&freq)<0 || freq<=0) return 4;
            for(int k=0;k<32;k++){
                struct stat st;
                int result=lstat(paths[entry],&st);
                if(entry?(result!=-1 || errno!=ENOENT):(result || !S_ISREG(st.st_mode))) return 5;
            }
            if(NtQueryPerformanceCounter(&end,NULL)<0 || end<begin) return 6;
            if(i>=0) printf("%d %lld\n",entry,(end-begin)*1000000000/freq/32);
        }
    }
    return 0;
}
