#pragma once
HANDLE shared_fish_connect(const WCHAR *);
BOOL shared_transfer(HANDLE,BYTE *,DWORD,BOOL,DWORD);

static Launch *nx_dispatch(const WCHAR *name,const WCHAR *line,WCHAR *env,
                           const ULONG kind[3],const HANDLE handles[3],int *pid)
{
    BYTE req[536]={'N','X','P','1',NX_CLAIM,1};
    size_t n=wcsnlen(name,65);
    if(!n || n>64 || !nx_endpoint.server) return NULL;
    req[6]=(BYTE)n;
    for(size_t i=0;i<n;i++){
        if(!nx_tool_char(name[i])) return NULL;
        req[16+i]=(BYTE)name[i];
    }
    WCHAR image[MAX_PATH],cwd[NS_BASE]={0},path[MAX_PATH];
    DWORD len=GetCurrentDirectoryW(NS_BASE,cwd);
    if(cwd[0]>='a' && cwd[0]<='z') cwd[0]-=32;
    if(!len || len>=NS_BASE ||
       swprintf_s(image,MAX_PATH,L"%ls\\bin\\%ls.exe",session.entry[0].base,name)<0 ||
       swprintf_s(path,MAX_PATH,L"%ls\\bin\\nxworker.exe",session.entry[0].base)<0) return NULL;
    Launch *child=calloc(1,sizeof *child);
    if(!child) return NULL;
    HANDLE pipe=NULL;
    child->tool_exe=lock_path(image,FALSE);
    child->late_image=lock_path(path,FALSE);
    child->late_dir=lock_path_sharing(cwd,TRUE,0,FILE_SHARE_READ|FILE_SHARE_WRITE);
    if(!child->tool_exe || !child->late_image || !child->late_dir ||
       !verified_pe(child->tool_exe,IMAGE_SUBSYSTEM_NATIVE,FALSE) ||
       !verified_pe(child->late_image,IMAGE_SUBSYSTEM_NATIVE,FALSE)) goto fail;
    pipe=shared_fish_connect(session.entry[0].base);
    NxLease r={0};
    ULONG server=0;
    if(!pipe || !GetNamedPipeServerProcessId(pipe,&server) || server!=nx_endpoint.server ||
       !shared_transfer(pipe,req,sizeof req,TRUE,1000) ||
       !shared_transfer(pipe,(BYTE *)&r,sizeof r,FALSE,4000) || r.magic!=NS_TOOL ||
       r.caller!=GetCurrentProcessId() || r.server!=server || memcmp(r.key,nx_endpoint.key,NX_KEY)) goto fail;
    child->joined=child->leased=TRUE;
    child->job=r.job;
    child->pi.hProcess=r.process;
    child->pi.dwProcessId=r.pid;
    child->release=r.release;
    child->section=r.section;
    ULONG cap=MAX_PATH;
    WCHAR actual[MAX_PATH];
    BOOL member=FALSE;
    LaunchUser user={0};
    if(!r.pid || r.pid>INT_MAX || GetProcessId(r.process)!=r.pid ||
       !QueryFullProcessImageNameW(r.process,0,actual,&cap) || _wcsicmp(path,actual) ||
       !IsProcessInJob(r.process,r.job,&member) || !member ||
       WaitForSingleObject(r.process,0)!=WAIT_TIMEOUT ||
       !ordinary_user(&user,GetCurrentProcess(),TRUE) || !ordinary_user(&user,r.process,FALSE)) goto fail;
    NxToolMailbox *box=MapViewOfFile(r.section,FILE_MAP_WRITE,0,0,sizeof *box);
    if(!box) goto fail;
    child->box=&box->warm.launch;
    if(box->caller!=r.caller || box->tool[64] || wcscmp(box->tool,name) ||
       !nx_tool_args(&box->warm.binding,line,env,cwd)) goto fail;
    LaunchOffer offer={.magic=NS_LAUNCH,.parent=r.caller,.child=r.pid};
    if(!bind_native(child,&offer,kind,handles)) goto fail;
    /* For an interactive pager the pipe carries the document. Console
       keystrokes still travel over the foreground tty, never through fd 0. */
    if(!wcscmp(name,L"more") && kind[1]==NS_OUTPUT && kind[2]==NS_ERROR &&
       (kind[0]==NS_READER || kind[0]==NS_STREAM_IN || kind[0]==NS_READ_FILE)){
        DWORD mode;
        if(GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),&mode))
            child->allowed|=1u<<NS_INPUT;
    }
    box->warm.launch.offer=offer;
    box->warm.launch.mounts=session;
    NsMounts *mounts=&box->warm.launch.mounts;
    int matched;
    if(len>3 && ns_find(mounts,cwd,1,&matched)<0){
        if(mounts->count>=NS_MOUNTS || cwd[0]<'A' || cwd[0]>'Z' || cwd[1]!=':' ||
           cwd[2]!='\\') goto fail;
        NsMount *m=&mounts->entry[mounts->count++];
        if(wcscpy_s(m->base,NS_BASE,cwd) || wcscpy_s(m->key,NS_POINT,cwd)) goto fail;
        m->key[0]='/';
        m->key[1]=cwd[0]+('a'-'A');
        for(WCHAR *p=m->key+2;*p;p++) if(*p=='\\') *p='/';
        if(!components(m->key+3)) goto fail;
    }
    box->endpoint=nx_endpoint;
    BYTE ack=1;
    if(!shared_transfer(pipe,&ack,1,TRUE,1000)) goto fail;
    CloseHandle(pipe);
    InterlockedExchange(&child->late_state,2);
    *pid=(int)r.pid;
    if(GetEnvironmentVariableW(L"NIXSPAN_POOL_TRACE",NULL,0))
        fprintf(stderr,"pool-tool %ls %lu %lu\n",name,server,r.pid);
    return child;
fail:
    if(pipe) CloseHandle(pipe);
    ns_release(child);
    return NULL;
}
