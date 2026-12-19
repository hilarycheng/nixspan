#include <stdio.h>
#include <string.h>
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

static int utc_seconds(const struct tm *t,time_t *seconds)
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
    *seconds=ticks/TICKS-EPOCH;
    return 0;
}

time_t mktime(struct tm *t)
{
    time_t seconds;
    if(utc_seconds(t,&seconds)) return -1;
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

int clock_settime(int clock,const struct timespec *value)
{
    if(!value){errno=EFAULT;return -1;}
    errno=(clock!=CLOCK_REALTIME || value->tv_nsec<0 || value->tv_nsec>=1000000000)?EINVAL:ENOTSUP;
    return -1;
}

/* UTC calendar fields. An unsupported conversion never leaves a partial string. */
size_t strftime(char *restrict dst,size_t cap,const char *restrict fmt,const struct tm *restrict t)
{
    static const char *const months[]={"Jan","Feb","Mar","Apr","May","Jun",
        "Jul","Aug","Sep","Oct","Nov","Dec"};
    static const char *const weekdays[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    if(!cap || !dst || !fmt || !t) return 0;
    size_t used=0;
    while(*fmt){
        if(used==cap-1) goto fail;
        if(*fmt!='%'){dst[used++]=*fmt++;continue;}
        const char *word=NULL,*sub=NULL;
        int field=0,width=2;
        switch(*++fmt){
        case '%': word="%";break;
        case 'a':
            if((unsigned)t->tm_wday>=7) goto fail;
            word=weekdays[t->tm_wday];
            break;
        case 'b':
            if((unsigned)t->tm_mon>=12) goto fail;
            word=months[t->tm_mon];
            break;
        case 'Y':
            if(t->tm_year>INT_MAX-1900) goto fail;
            width=4;field=t->tm_year+1900;break;
        case 'm':
            if((unsigned)t->tm_mon>=12) goto fail;
            field=t->tm_mon+1;break;
        case 'd': field=t->tm_mday;break;
        case 'e': field=t->tm_mday;break;
        case 'F': sub="%Y-%m-%d";break;
        case 'T': sub="%H:%M:%S";break;
        case 'R': sub="%H:%M";break;
        case 's': {
            time_t seconds;
            if(utc_seconds(t,&seconds)) goto fail;
            int n=snprintf(dst+used,cap-used,"%lld",seconds);
            if(n<0 || (size_t)n>=cap-used) goto fail;
            used+=(size_t)n;
            ++fmt;
            continue;
        }
        case 'H': field=t->tm_hour;break;
        case 'M': field=t->tm_min;break;
        case 'S': field=t->tm_sec;break;
        case 'Z': word="UTC";break;
        case 'z': word="+0000";break;
        default: goto fail;
        }
        ++fmt;
        if(sub){
            /* Only fixed formats without further composites reach this call. */
            size_t n=strftime(dst+used,cap-used,sub,t);
            if(!n) goto fail;
            used+=n;
            continue;
        }
        int n=word?snprintf(dst+used,cap-used,"%s",word):
                   snprintf(dst+used,cap-used,fmt[-1]=='e'?"%*d":"%0*d",width,field);
        if(n<0 || (size_t)n>=cap-used) goto fail;
        used+=(size_t)n;
    }
    dst[used]=0;
    return used;
fail:
    dst[0]=0;
    return 0;
}
