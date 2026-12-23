#include "internal.h"
#include <stdlib.h>

API RtlUnicodeToUTF8N(char *,ULONG,PULONG,PCWSTR,ULONG);
enum { LIMIT=1024, CAP=131072 };
static char initial[CAP];
static char *items[LIMIT+1];
static char *owned[LIMIT];
static size_t count;
#undef environ
char **environ=items;
char ***__cdecl __p__environ(void)
{
    return &environ;
}

int rt_env_init(const WCHAR *bound)
{
    typedef struct { RTL_USER_PROCESS_PARAMETERS params; PVOID env; } Parameters;
    _Static_assert(sizeof(RTL_USER_PROCESS_PARAMETERS)==128,"x64 parameters");
    Parameters *p=(Parameters *)NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters;
    const WCHAR *w=bound?bound:p->env;
    ULONG pos=0;
    while(w && *w){
        ULONG n=0,bytes;
        while(w[n]) if(++n>=32767) return fail(E2BIG);
        if(*w!='='){
            if(count==LIMIT || pos>=CAP ||
               RtlUnicodeToUTF8N(initial+pos,CAP-pos-1,&bytes,w,n*2)!=0) return fail(E2BIG);
            items[count++]=initial+pos;
            pos+=bytes+1;
        }
        w+=n+1;
    }
    return 0;
}

/* POSIX applications such as GNU env -i can replace environ with an
   empty vector. Drop ownership of the previous entries before appending. */
static void sync_empty_environment(void)
{
    if(environ==items || (environ && *environ)) return;
    while(count){
        --count;
        free(owned[count]);
        items[count]=owned[count]=NULL;
    }
    environ=items;
}

static int lookup(const char *name,size_t *len)
{
    sync_empty_environment();
    size_t n=0;
    if(!name || !*name) return fail(EINVAL);
    while(name[n]){
        if(name[n]=='=') return fail(EINVAL);
        if(++n>=32767) return fail(E2BIG);
    }
    *len=n;
    for(size_t i=0;i<count;i++){
        size_t j=0;
        while(j<n && name[j]==items[i][j]) ++j;
        if(j==n && items[i][j]=='=') return (int)i;
    }
    return (int)count;
}

char *getenv(const char *name)
{
    size_t n;
    int i=lookup(name,&n);
    return i<0 || (size_t)i==count?NULL:items[i]+n+1;
}

int setenv(const char *name,const char *value,int overwrite)
{
    size_t n,m=0;
    int i=lookup(name,&n);
    if(i<0) return -1;
    if(!value) return fail(EINVAL);
    if((size_t)i<count && !overwrite) return 0;
    if(i==LIMIT) return fail(E2BIG);
    while(value[m]) if(++m+n>=32766) return fail(E2BIG);
    char *entry=malloc(n+m+2);
    if(!entry) return -1;
    volatile char *dst=entry;
    for(size_t j=0;j<n;j++) dst[j]=name[j];
    dst[n]='=';
    for(size_t j=0;j<=m;j++) dst[n+1+j]=value[j];
    free(owned[i]);
    items[i]=owned[i]=entry;
    if((size_t)i==count) count++;
    return 0;
}

int unsetenv(const char *);
int nx_putenv(char *entry)
{
    sync_empty_environment();
    if(!entry) return fail(EINVAL);
    char *eq=strchr(entry,'=');
    if(!eq) return unsetenv(entry);
    size_t n=(size_t)(eq-entry);
    if(!n || n>=32767) return fail(EINVAL);
    if(strnlen(entry,32767)>=32767) return fail(E2BIG);
    size_t i=0;
    while(i<count && (strncmp(items[i],entry,n) || items[i][n]!='=')) ++i;
    if(i==LIMIT) return fail(E2BIG);
    if(items[i]==entry) return 0;
    free(owned[i]);
    owned[i]=NULL;
    items[i]=entry;
    if(i==count) count++;
    return 0;
}

int unsetenv(const char *name)
{
    size_t n;
    int i=lookup(name,&n);
    if(i<0) return -1;
    if((size_t)i<count){
        free(owned[i]);
        count--;
        items[i]=items[count];
        owned[i]=owned[count];
        items[count]=owned[count]=NULL;
    }
    return 0;
}

API RtlGetVersion(PRTL_OSVERSIONINFOW);
int rt_nt_version(unsigned *major,unsigned *minor,unsigned *build)
{
    RTL_OSVERSIONINFOW v={0};
    v.dwOSVersionInfoSize=sizeof v;
    if(RtlGetVersion(&v)<0) return fail(EIO);
    *major=v.dwMajorVersion;
    *minor=v.dwMinorVersion;
    *build=v.dwBuildNumber;
    return 0;
}
