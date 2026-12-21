#pragma once

typedef struct {
    DWORD pid,code;
    long long data[22];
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
        char line[640];
        int len=snprintf(line,sizeof line,"LIFE %lu %lu %lld",r->pid,r->code,f.QuadPart);
        for(int i=0;i<22;i++){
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
    if(life_count==wanted){
        life_dump();
        fflush(stderr);
    }
    ReleaseSRWLockExclusive(&life_lock);
}
