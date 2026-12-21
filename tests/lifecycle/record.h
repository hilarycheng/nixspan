#pragma once

typedef struct {
    DWORD pid,code;
#ifdef NX_PROMPT_TIMING
    long long data[34];
#else
    long long data[22];
#endif
} LifeSample;
static LifeSample life_rows[2048];
static unsigned life_count;
static SRWLOCK life_lock=SRWLOCK_INIT;

static void life_dump(void)
{
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    for(unsigned n=0;n<life_count;n++){
        const LifeSample *r=&life_rows[n];
        char line[1024];
        int len=snprintf(line,sizeof line,"LIFE %lu %lu %lld",r->pid,r->code,f.QuadPart);
        for(size_t i=0;i<ARRAYSIZE(r->data);i++){
            if(len<0 || (size_t)len>=sizeof line) return;
            int bytes=snprintf(line+len,sizeof line-(size_t)len," %lld",r->data[i]);
            if(bytes<0 || bytes>22) return;
            len+=bytes;
        }
        if((size_t)len>=sizeof line) return;
        line[len++]='\n';
        fwrite(line,1,(size_t)len,stderr);
    }
}

static void life_record(const Launch *child,DWORD code)
{
#ifdef NX_PROMPT_TIMING
    if(!child->prompt.begin) return;
#endif
    AcquireSRWLockExclusive(&life_lock);
    static unsigned wanted;
    if(!life_count){
        char value[8];
        DWORD n=GetEnvironmentVariableA("NX_LIFE_SAMPLES",value,sizeof value);
        if(!n || n>=sizeof value) ExitProcess(125);
        for(DWORD i=0;i<n;i++){
            if(value[i]<'0' || value[i]>'9') ExitProcess(125);
            wanted=wanted*10+(unsigned)(value[i]-'0');
        }
        if(!wanted || wanted>ARRAYSIZE(life_rows)) ExitProcess(125);
    }
    if(life_count>=wanted) ExitProcess(125);
    LifeSample *r=&life_rows[life_count++];
    r->pid=child->pi.dwProcessId;
    r->code=code;
    for(int i=0;i<12;i++) r->data[i]=child->life[i];
#ifdef NX_LIFE_TRACE
    for(int i=0;i<10;i++) r->data[i+12]=child->box->message.life[i];
#endif
#ifdef NX_PROMPT_TIMING
    const PromptTimes *p=&child->prompt;
    r->data[22]=p->query;
    r->data[23]=p->hit;
    r->data[24]=p->begin;
    r->data[25]=p->wait;
    r->data[26]=p->ready;
    r->data[27]=p->bound;
    r->data[28]=p->mounted;
    r->data[29]=p->queued;
    r->data[30]=p->resumed;
    r->data[31]=child->box->message.builtin_start;
    r->data[32]=child->box->message.builtin_end;
    r->data[33]=child->warm_ready;
#endif
    if(life_count==wanted){
        life_dump();
        fflush(stderr);
    }
    ReleaseSRWLockExclusive(&life_lock);
}
