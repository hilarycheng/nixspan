#pragma once
#include <string.h>

typedef struct { short year,month,day,hour,minute,second,millis,weekday; } Fields;
typedef struct { int month,week,weekday,seconds; } Transition;
typedef struct {
    int offset[2];
    char name[2][100];
    Transition start,end;
} Zone;
typedef struct {
    long bias;
    unsigned short standard[32];
    Fields end;
    long standard_bias;
    unsigned short daylight[32];
    Fields start;
    long daylight_bias;
    unsigned short key[128];
    unsigned char disabled;
} WindowsZone;
__declspec(dllimport) long __stdcall RtlQueryDynamicTimeZoneInformation(WindowsZone *);
__declspec(dllimport) void __stdcall RtlTimeToTimeFields(const long long *,Fields *);
__declspec(dllimport) unsigned char __stdcall RtlTimeFieldsToTime(const Fields *,long long *);
__declspec(dllimport) long __stdcall RtlUnicodeToUTF8N(char *,unsigned long,unsigned long *,const unsigned short *,unsigned long);

#define EPOCH 11644473600LL
#define TICKS 10000000LL

static int tz_number(const char **p,int max)
{
    const char *s=*p;
    int v=0;
    while(**p>='0' && **p<='9'){
        v=v*10+*(*p)++-'0';
        if(v>max) return -1;
    }
    return *p==s?-1:v;
}

static int tz_clock(const char **p,int *value,int max)
{
    int neg=**p=='-';
    if(neg || **p=='+') ++*p;
    int h=tz_number(p,max),m=0,s=0;
    if(**p==':'){
        ++*p;
        m=tz_number(p,59);
        if(**p==':'){++*p;s=tz_number(p,59);}
    }
    if(h<0 || m<0 || s<0) return 0;
    *value=(neg?-1:1)*(h*3600+m*60+s);
    return 1;
}

static int tz_rule(const char **p,Transition *r)
{
    if(**p!=',') return 0;
    ++*p;
    if(**p!='M') return 0;
    ++*p;
    r->month=tz_number(p,12);
    if(r->month<1 || **p!='.') return 0;
    ++*p;
    r->week=tz_number(p,5);
    if(r->week<1 || **p!='.') return 0;
    ++*p;
    r->weekday=tz_number(p,6);
    r->seconds=7200;
    if(**p=='/'){++*p;if(!tz_clock(p,&r->seconds,167)) return 0;}
    return r->weekday>=0;
}

static int tz_name(const char **p,char *dst)
{
    int n=0,quoted=**p=='<';
    if(quoted) ++*p;
    for(;;){
        char c=**p;
        if(!((c>='A' && c<='Z') || (c>='a' && c<='z') ||
             (quoted && ((c>='0' && c<='9') || c=='+' || c=='-')))) break;
        if(n>=39) return 0;
        dst[n++]=c;
        ++*p;
    }
    if(quoted){if(**p!='>') return 0;++*p;}
    dst[n]=0;
    return n>=3;
}

static int tz_parse(const char *p,Zone *z)
{
    if(!*p || !strcmp(p,"UTC") || !strcmp(p,"GMT")){
        memcpy(z->name[0],*p?p:"UTC",4);
        return 1;
    }
    if(!tz_name(&p,z->name[0]) || !tz_clock(&p,&z->offset[0],24)) return 0;
    z->offset[0]=-z->offset[0];
    if(!*p) return 1;
    if(!tz_name(&p,z->name[1])) return 0;
    z->offset[1]=z->offset[0]+3600;
    if(*p && *p!=','){
        if(!tz_clock(&p,&z->offset[1],24)) return 0;
        z->offset[1]=-z->offset[1];
    }
    if(!*p) p=",M3.2.0,M11.1.0";
    return tz_rule(&p,&z->start) && tz_rule(&p,&z->end) && !*p;
}

static Transition tz_transition(Fields f)
{
    return (Transition){f.month,f.day,f.weekday,f.hour*3600+f.minute*60+f.second};
}

int ns_zone_history(const unsigned short *,int,void *);
static Fields tz_fields(const unsigned short *v)
{
    return (Fields){(short)v[0],(short)v[1],(short)v[3],(short)v[4],(short)v[5],
                    (short)v[6],(short)v[7],(short)v[2]};
}

static int tz_year(long long seconds)
{
    long long ticks=(seconds+EPOCH)*TICKS;
    Fields f;
    RtlTimeToTimeFields(&ticks,&f);
    return f.year;
}

static int tz_system(Zone *z,int year)
{
    WindowsZone w={0};
    if(RtlQueryDynamicTimeZoneInformation(&w)<0) return 0;
    struct { long bias,standard,summer; unsigned short end[8],start[8]; } history;
    if(!w.disabled && ns_zone_history(w.key,year,&history)){
        w.bias=history.bias;
        w.standard_bias=history.standard;
        w.daylight_bias=history.summer;
        w.start=tz_fields(history.start);
        w.end=tz_fields(history.end);
    }
    for(int i=0;i<2;i++){
        long long bias=(long long)w.bias+(i?w.daylight_bias:w.standard_bias);
        if(bias < -1440 || bias>1440) return 0;
        z->offset[i]=(int)(-60*bias);
        const unsigned short *s=i?w.daylight:w.standard;
        unsigned long n=0,bytes=0;
        while(n<32 && s[n]) n++;
        if(!n || RtlUnicodeToUTF8N(z->name[i],99,&bytes,s,n*2)!=0) return 0;
        z->name[i][bytes]=0;
        if(w.disabled || !w.start.month || !w.end.month) break;
    }
    if(!w.disabled && w.start.month && w.end.month){
        z->start=tz_transition(w.start);
        z->end=tz_transition(w.end);
    }
    return 1;
}

static int tz_load(const char *p,Zone *z,int year)
{
    *z=(Zone){0};
    if(p?tz_parse(p,z):tz_system(z,year)) return 1;
    *z=(Zone){0};
    memcpy(z->name[0],"UTC",4);
    return 0;
}

static long long tz_boundary(int year,Transition r,int offset)
{
    Fields f={(short)year,(short)r.month,1,0,0,0,0,0};
    long long ticks;
    if(!RtlTimeFieldsToTime(&f,&ticks)) return 0;
    RtlTimeToTimeFields(&ticks,&f);
    int day=(7+r.weekday-f.weekday)%7+7*(r.week-1);
    f.day=(short)(1+day);
    long long check;
    if(!RtlTimeFieldsToTime(&f,&check)) day-=7;
    return ticks/TICKS-EPOCH+day*86400LL+r.seconds-offset;
}

static int tz_daylight(const Zone *z,long long seconds)
{
    if(!z->start.month) return 0;
    long long local=seconds+z->offset[0]+EPOCH;
    if(local<0 || local>922337203685LL) return 0;
    long long ticks=local*TICKS;
    Fields f;
    RtlTimeToTimeFields(&ticks,&f);
    long long a=tz_boundary(f.year,z->start,z->offset[0]);
    long long b=tz_boundary(f.year,z->end,z->offset[1]);
    return a<b?(seconds>=a && seconds<b):(seconds>=a || seconds<b);
}
