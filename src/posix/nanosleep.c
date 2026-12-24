#include <time.h>
#include <errno.h>

__declspec(dllimport) long __stdcall NtDelayExecution(unsigned char,const long long *);
int nanosleep(const struct timespec *value,struct timespec *remaining)
{
    (void)remaining;
    if(!value || value->tv_sec<0 || value->tv_nsec<0 || value->tv_nsec>=1000000000){
        errno=EINVAL;
        return -1;
    }
    if(value->tv_sec>=922337203685){errno=EOVERFLOW;return -1;}
    long long interval=-(value->tv_sec*10000000+(value->tv_nsec+99)/100);
    if(interval && NtDelayExecution(0,&interval)<0){errno=EIO;return -1;}
    return 0;
}
