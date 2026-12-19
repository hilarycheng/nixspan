#include <unistd.h>
#include <time.h>
#include <stddef.h>
#include <errno.h>
#include <limits.h>

/* Nixspan uses UTC until the runtime has timezone data. */
typedef struct { short year,month,day,hour,minute,second,millis,weekday; } Fields;
__declspec(dllimport) long __stdcall NtQuerySystemTime(long long *);
__declspec(dllimport) void __stdcall RtlTimeToTimeFields(const long long *,Fields *);
__declspec(dllimport) unsigned char __stdcall RtlTimeFieldsToTime(const Fields *,long long *);

#define EPOCH 11644473600LL
#define TICKS 10000000LL

time_t time(time_t *out)
{
    long long ticks;
    if(NtQuerySystemTime(&ticks)<0){errno=EIO;return -1;}
    time_t now=ticks/TICKS-EPOCH;
    if(out) *out=now;
    return now;
}

struct tm *localtime(const time_t *seconds)
{
    static struct tm result;
    if(!seconds || *seconds < -EPOCH || *seconds > LLONG_MAX/TICKS-EPOCH){
        errno=EOVERFLOW;
        return NULL;
    }
    long long ticks=(*seconds+EPOCH)*TICKS;
    Fields f;
    RtlTimeToTimeFields(&ticks,&f);
    Fields jan={f.year,1,1,0,0,0,0,0};
    long long start;
    if(!RtlTimeFieldsToTime(&jan,&start)){errno=EOVERFLOW;return NULL;}
    result=(struct tm){f.second,f.minute,f.hour,f.day,f.month-1,f.year-1900,
        f.weekday,(int)((ticks-start)/(86400*TICKS)),0,0,"UTC"};
    return &result;
}

time_t mktime(struct tm *t)
{
    if(!t || t->tm_year < -299 || t->tm_year > 28927 || t->tm_mon<0 || t->tm_mon>11 ||
       t->tm_mday<1 || t->tm_mday>31 || t->tm_hour<0 || t->tm_hour>23 ||
       t->tm_min<0 || t->tm_min>59 || t->tm_sec<0 || t->tm_sec>59){
        errno=EINVAL;
        return -1;
    }
    Fields f={(short)(t->tm_year+1900),(short)(t->tm_mon+1),(short)t->tm_mday,
        (short)t->tm_hour,(short)t->tm_min,(short)t->tm_sec,0,0};
    long long ticks;
    if(!RtlTimeFieldsToTime(&f,&ticks)){errno=EINVAL;return -1;}
    time_t seconds=ticks/TICKS-EPOCH;
    struct tm *full=localtime(&seconds);
    if(!full) return -1;
    *t=*full;
    return seconds;
}

/* Numeric, fixed-width date and time fields used by touch. */
char *strptime(const char *s,const char *fmt,struct tm *t)
{
    while(*fmt){
        if(*fmt++!='%'){
            if(*s++!=fmt[-1]) return NULL;
            continue;
        }
        int width=*fmt=='Y'?4:2,value=0;
        while(width--){
            if(*s<'0' || *s>'9') return NULL;
            value=value*10+(*s++-'0');
        }
        switch(*fmt++){
        case 'Y': t->tm_year=value-1900;break;
        case 'y': t->tm_year=value+(value<69?100:0);break;
        case 'm': t->tm_mon=value-1;break;
        case 'd': t->tm_mday=value;break;
        case 'H': t->tm_hour=value;break;
        case 'M': t->tm_min=value;break;
        case 'S': t->tm_sec=value;break;
        default: return NULL;
        }
    }
    struct tm copy=*t;
    errno=0;
    if(mktime(&copy)==-1 && errno) return NULL;
    t->tm_gmtoff=0;
    t->tm_zone="UTC";
    return (char *)s;
}

__declspec(dllimport) long __stdcall NtDelayExecution(unsigned char,const long long *);

unsigned sleep(unsigned seconds)
{
    long long interval=-(long long)seconds*TICKS;
    if(seconds && NtDelayExecution(0,&interval)<0){errno=EIO;return seconds;}
    return 0;
}

int clock_gettime(int clock,struct timespec *out)
{
    if(clock!=CLOCK_REALTIME || !out){errno=EINVAL;return -1;}
    long long ticks;
    if(NtQuerySystemTime(&ticks)<0){errno=EIO;return -1;}
    out->tv_sec=ticks/TICKS-EPOCH;
    out->tv_nsec=(long)(ticks%TICKS)*100;
    return 0;
}
