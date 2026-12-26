#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <stddef.h>
#include <errno.h>
#include <limits.h>

#include <stdlib.h>
#include "core/timezone.h"
__declspec(dllimport) long __stdcall NtQuerySystemTime(long long *);
__declspec(dllimport) long __stdcall NtQueryPerformanceCounter(long long *,long long *);
static Zone zone;
static char cached[256];
static int ready,system_zone;
static struct tm shared;

static int cached_year;
static void load_zone(int year)
{
    const char *p=getenv("TZ");
    system_zone=!p;
    ready=1;
    if(p && strnlen(p,sizeof cached)>=sizeof cached){p="";ready=0;}
    if(p) memcpy(cached,p,strlen(p)+1);
    cached_year=year;
    tz_load(p,&zone,year);
}

void tzset(void){load_zone(tz_year(time(NULL)));}

static void ensure_zone(time_t stamp)
{
    const char *p=getenv("TZ");
    int year=tz_year(stamp);
    if(!ready || (p?(system_zone || strcmp(p,cached)):(!system_zone || year!=cached_year))) load_zone(year);
}

time_t time(time_t *out)
{
    long long ticks;
    if(NtQuerySystemTime(&ticks)<0){errno=EIO;return -1;}
    time_t now=ticks/TICKS-EPOCH;
    if(out) *out=now;
    return now;
}

struct tm *gmtime_r(const time_t *seconds,struct tm *out)
{
    if(!out){errno=EINVAL;return NULL;}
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
    *out=(struct tm){f.second,f.minute,f.hour,f.day,f.month-1,f.year-1900,
        f.weekday,(int)((ticks-start)/(86400*TICKS)),0,0,"UTC"};
    return out;
}

struct tm *gmtime(const time_t *seconds){return gmtime_r(seconds,&shared);}

struct tm *localtime_r(const time_t *seconds,struct tm *out)
{
    if(!seconds || *seconds < -EPOCH || *seconds>LLONG_MAX/TICKS-EPOCH){
        errno=EOVERFLOW;
        return NULL;
    }
    ensure_zone(*seconds);
    int dst=tz_daylight(&zone,*seconds);
    time_t local=*seconds+zone.offset[dst];
    if(!gmtime_r(&local,out)) return NULL;
    out->tm_isdst=dst;
    out->tm_gmtoff=zone.offset[dst];
    out->tm_zone=zone.name[dst];
    return out;
}

struct tm *localtime(const time_t *seconds)
{
    return localtime_r(seconds,&shared);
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

time_t timegm(struct tm *t)
{
    time_t seconds;
    if(utc_seconds(t,&seconds)) return -1;
    return gmtime_r(&seconds,t)?seconds:-1;
}

time_t mktime(struct tm *t)
{
    time_t seconds;
    if(utc_seconds(t,&seconds)) return -1;
    ensure_zone(seconds);
    int dst=zone.start.month && t->tm_isdst>0;
    time_t utc=seconds-zone.offset[dst];
    if(zone.start.month && t->tm_isdst<0 && tz_daylight(&zone,utc)){
        time_t summer=seconds-zone.offset[1];
        if(tz_daylight(&zone,summer)) utc=summer;
    }
    return localtime_r(&utc,t)?utc:-1;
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
    copy.tm_isdst=-1;
    errno=0;
    if(mktime(&copy)==-1 && errno) return NULL;
    *t=copy;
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
    if(!out){errno=EFAULT;return -1;}
    long long ticks;
    if(clock==CLOCK_MONOTONIC){
        long long freq;
        if(NtQueryPerformanceCounter(&ticks,&freq)<0 || ticks<0 || freq<=0){
            errno=EIO;return -1;
        }
        /* Split before scaling. Even years of uptime fit in seconds. */
        long long rem=ticks%freq;
        if(rem>LLONG_MAX/1000000000){errno=EOVERFLOW;return -1;}
        out->tv_sec=ticks/freq;
        out->tv_nsec=(long)(rem*1000000000/freq);
        return 0;
    }
    if(clock!=CLOCK_REALTIME){errno=EINVAL;return -1;}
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

size_t strftime(char *restrict dst,size_t cap,const char *restrict fmt,const struct tm *restrict t)
{
    static const char *const months[]={"Jan","Feb","Mar","Apr","May","Jun",
        "Jul","Aug","Sep","Oct","Nov","Dec"};
    static const char *const weekdays[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    static const char *const full_months[]={"January","February","March","April","May","June",
        "July","August","September","October","November","December"};
    static const char *const full_weekdays[]={"Sunday","Monday","Tuesday","Wednesday",
        "Thursday","Friday","Saturday"};
    if(!cap || !dst || !fmt || !t) return 0;
    size_t used=0;
    while(*fmt){
        if(used==cap-1) goto fail;
        if(*fmt!='%'){dst[used++]=*fmt++;continue;}
        const char *word=NULL,*sub=NULL;
        char offset[8];
        int field=0,width=2;
        switch(*++fmt){
        case '%': word="%";break;
        case 'a': case 'A':
            if((unsigned)t->tm_wday>=7) goto fail;
            word=(*fmt=='A'?full_weekdays:weekdays)[t->tm_wday];
            break;
        case 'b': case 'h': case 'B':
            if((unsigned)t->tm_mon>=12) goto fail;
            word=(*fmt=='B'?full_months:months)[t->tm_mon];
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
            int n=snprintf(dst+used,cap-used,"%lld",seconds-t->tm_gmtoff);
            if(n<0 || (size_t)n>=cap-used) goto fail;
            used+=(size_t)n;
            ++fmt;
            continue;
        }
        case 'H': field=t->tm_hour;break;
        case 'M': field=t->tm_min;break;
        case 'S': field=t->tm_sec;break;
        case 'Z': word=t->tm_zone?t->tm_zone:"";break;
        case 'z': {
            int m=(int)(t->tm_gmtoff/60);
            if(m < -5999 || m>5999) goto fail;
            int v=m<0?-m:m;
            if(snprintf(offset,sizeof offset,"%c%02d%02d",m<0?'-':'+',v/60,v%60)!=5) goto fail;
            word=offset;
            break;
        }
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
