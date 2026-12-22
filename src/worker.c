#include <stdint.h>
#include <stdlib.h>
#include "core/worker-binding.h"

int nx_command(int,const char *const [],char [32]);

#ifndef WORKER_MARK
#define WORKER_MARK(field) ((void)0)
#define WORKER_RESULT(d) ((void)0)
#endif

static int run(const NxDispatch *d,HANDLE stop)
{
    const NsBinding *b=&d->binding;
    if(d->magic!=NX_WORKER_MAGIC || !nx_args((NxCommand)d->command,b) ||
       !b->cwd[0] || !wmemchr(b->cwd,0,NS_BASE) ||
       (d->command==NX_DATE?(!d->output || GetFileType(d->output)!=FILE_TYPE_PIPE):!!d->output))
        return 125;
    if(!SetCurrentDirectoryW(b->cwd)) return 125;
    WORKER_MARK(bound);
    size_t bytes=b->env*sizeof(WCHAR);
    WCHAR *block=calloc(b->env+1,sizeof(WCHAR));
    if(!block) return 125;
    memcpy(block,b->text+b->args,bytes);
    BOOL installed=SetEnvironmentStringsW(block);
    SecureZeroMemory(block,bytes);
    free(block);
    if(!installed) return 125;
    WORKER_MARK(env);
    char text[32],out[32];
    const char *argv[4]={0};
    if(b->args>sizeof text || !WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,b->text,(int)b->args,
                                                  text,sizeof text,NULL,NULL)) return 125;
    for(ULONG i=0,pos=0;i<b->argc;i++){
        argv[i]=text+pos;
        pos+=(ULONG)strlen(argv[i])+1;
    }
    if(WaitForSingleObject(stop,0)!=WAIT_TIMEOUT) return 130;
    WORKER_MARK(args);
    int n=nx_command((int)b->argc,argv,out);
    DWORD sent=0;
    if(n<0 || n>=(int)sizeof out || (n && (!d->output ||
       !WriteFile(d->output,out,(DWORD)n,&sent,NULL) || sent!=(DWORD)n))) return 1;
    WORKER_MARK(end);
    WORKER_RESULT(d);
    return 0;
}

int wmain(int argc,WCHAR **argv)
{
    WORKER_MARK(entry);
    if(argc!=5 || !SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) return 125;
    HANDLE h[4];
    for(int i=0;i<4;i++){
        WCHAR *end;
        DWORD flags;
        h[i]=(HANDLE)(uintptr_t)wcstoull(argv[i+1],&end,16);
        if(!h[i] || *end || !GetHandleInformation(h[i],&flags) ||
           !SetHandleInformation(h[i],HANDLE_FLAG_INHERIT,0)) return 125;
    }
    const NxDispatch *data=MapViewOfFile(h[0],FILE_MAP_READ,0,0,sizeof *data);
    CloseHandle(h[0]);
    WORKER_MARK(ready);
    if(!data || !SetEvent(h[1])) return 125;
    CloseHandle(h[1]);
    DWORD ready=WaitForMultipleObjects(2,h+2,FALSE,5500);
    WORKER_MARK(wake);
    int rc=ready==WAIT_OBJECT_0+1?run(data,h[2]):130;
    UnmapViewOfFile(data);
    return rc;
}
