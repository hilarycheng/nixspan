/* Test-only. The fixture issues one external command at a time. */
#ifdef NX_POOL_CLIENT
typedef struct {
    LONGLONG time[19];
    LONGLONG waiting,connected;
    DWORD pid,handles;
    WCHAR line[128];
} Flow;
static Flow rows[256];
static LONG count,active,dates;
static Flow *current;
static LONGLONG tick(void)
{
    LARGE_INTEGER t;
    if(!QueryPerformanceCounter(&t)) abort();
    return t.QuadPart;
}
void flow_begin(void)
{
    if(InterlockedExchange(&active,1) || count>=256) abort();
    current=&rows[count];
    current->time[0]=tick();
}
void flow_done(int pid)
{
    current->time[18]=tick();
    if(!active || current->pid!=(DWORD)pid ||
       !GetProcessHandleCount(GetCurrentProcess(),&current->handles)) abort();
    count++;
    if(!wcsncmp(current->line,L"\"date\" ",7) && ++dates==35){
        DWORD bytes=(DWORD)count*sizeof(Flow);
        LARGE_INTEGER hz;
        DWORD n=0;
        HANDLE h=CreateFileW(FLOW_LOG,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
        if(h==INVALID_HANDLE_VALUE) abort();
        BOOL ok=QueryPerformanceFrequency(&hz) &&
            WriteFile(h,&hz,sizeof hz,&n,NULL) && n==sizeof hz &&
            WriteFile(h,rows,bytes,&n,NULL) && n==bytes;
        if(!CloseHandle(h) || !ok) abort();
    }
    InterlockedExchange(&active,0);
}
#define FLOW(i) (current->time[i]=tick())
#define FLOW_WAIT() (current->waiting=tick())
#else
#define FLOW(i) ((void)0)
#define FLOW_WAIT() ((void)0)
#endif
