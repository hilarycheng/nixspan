#pragma once
HANDLE nx_session_connect(const WCHAR *,NxEndpoint *);
BOOL shared_transfer(HANDLE,BYTE *,DWORD,BOOL,DWORD);

static int tool_error(DWORD error)
{
    switch(error){
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: return ENOENT;
    case ERROR_DIRECTORY: return ENOTDIR;
    case ERROR_FILENAME_EXCED_RANGE: return ENAMETOOLONG;
    case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: return EBUSY;
    case ERROR_ACCESS_DENIED: return EACCES;
    case ERROR_NOT_ENOUGH_MEMORY: case ERROR_OUTOFMEMORY: return ENOMEM;
    case ERROR_PIPE_BUSY: case ERROR_TIMEOUT: case ERROR_NO_SYSTEM_RESOURCES: return EAGAIN;
    case ERROR_BROKEN_PIPE: case ERROR_PIPE_NOT_CONNECTED: case ERROR_NO_DATA: return EPIPE;
    default: return EIO;
    }
}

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
    const char *stage="cwd";
    int error=0;
    DWORD winerr=0;
    HANDLE pipe=NULL;
    Launch *child=NULL;
    NxLease r={0};
    DWORD len=GetCurrentDirectoryW(NS_BASE,cwd);
    if(!len) goto fail;
    if(len>=NS_BASE){error=ENAMETOOLONG;goto fail;}
    if(cwd[0]>='a' && cwd[0]<='z') cwd[0]-=32;
    if(!ns_drive_cwd(cwd)){error=EINVAL;goto fail;}
    stage="image-path";
    if(swprintf_s(image,MAX_PATH,L"%ls\\bin\\%ls.exe",session.entry[0].base,name)<0 ||
       swprintf_s(path,MAX_PATH,L"%ls\\bin\\nxworker.exe",session.entry[0].base)<0){
        error=ENAMETOOLONG;
        goto fail;
    }
    child=calloc(1,sizeof *child);
    if(!child){error=ENOMEM;goto fail;}
    stage="tool-open";
    child->tool_exe=lock_path(image,FALSE);
    if(!child->tool_exe) goto fail;
    stage="worker-open";
    child->late_image=lock_path(path,FALSE);
    if(!child->late_image) goto fail;
    stage="cwd-open";
    child->late_dir=lock_path_sharing(cwd,TRUE,0,FILE_SHARE_READ|FILE_SHARE_WRITE);
    if(!child->late_dir) goto fail;
    stage="image-check";
    if(!verified_pe(child->tool_exe,IMAGE_SUBSYSTEM_NATIVE,FALSE) ||
       !verified_pe(child->late_image,IMAGE_SUBSYSTEM_NATIVE,FALSE)){
        error=ENOEXEC;
        goto fail;
    }
    /* A dropped claim has no runnable worker. Only the later ack and
       ns_resume release it. Retry once here, never after a lease arrives. */
    for(int attempt=0;;attempt++){
        stage="connect";
        pipe=nx_session_connect(session.entry[0].base,&nx_endpoint);
        if(!pipe) goto fail;
        stage="claim";
        if(shared_transfer(pipe,req,sizeof req,TRUE,1000) &&
           shared_transfer(pipe,(BYTE *)&r,sizeof r,FALSE,4000)) break;
        if(attempt || tool_error(GetLastError())!=EPIPE) goto fail;
        CloseHandle(pipe);
        pipe=NULL;
        Sleep(10);
    }
    stage="lease";
    if(r.magic!=NS_TOOL || r.caller!=GetCurrentProcessId() ||
       r.server!=nx_endpoint.server || memcmp(r.key,nx_endpoint.key,NX_KEY)){
        error=EACCES;
        goto fail;
    }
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
    stage="worker-check";
    error=EACCES;
    if(!r.pid || r.pid>INT_MAX || GetProcessId(r.process)!=r.pid ||
       !QueryFullProcessImageNameW(r.process,0,actual,&cap) || _wcsicmp(path,actual) ||
       !IsProcessInJob(r.process,r.job,&member) || !member ||
       WaitForSingleObject(r.process,0)!=WAIT_TIMEOUT ||
       !ordinary_user(&user,GetCurrentProcess(),TRUE) || !ordinary_user(&user,r.process,FALSE)) goto fail;
    stage="map";
    error=0;
    NxToolMailbox *box=MapViewOfFile(r.section,FILE_MAP_WRITE,0,0,sizeof *box);
    if(!box) goto fail;
    child->box=&box->warm.launch;
    stage="binding";
    error=EINVAL;
    if(box->caller!=r.caller || box->tool[64] || wcscmp(box->tool,name) ||
       !nx_tool_args(&box->warm.binding,line,env,cwd)) goto fail;
    LaunchOffer offer={.magic=NS_LAUNCH,.parent=r.caller,.child=r.pid};
    stage="stdio";
    error=EBADF;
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
    /* nx_tool_args already carries cwd. The runtime resolves unmapped
       paths through its drive handles without consuming a mount slot. */
    stage="ack";
    error=0;
    box->endpoint=nx_endpoint;
    BYTE ack=1;
    if(!shared_transfer(pipe,&ack,1,TRUE,1000)) goto fail;
    CloseHandle(pipe);
    InterlockedExchange(&child->late_state,2);
    *pid=(int)r.pid;
    if(GetEnvironmentVariableW(L"NIXSPAN_POOL_TRACE",NULL,0))
        fprintf(stderr,"pool-tool %ls %lu %lu\n",name,r.server,r.pid);
    return child;
fail:
    if(!error){
        winerr=GetLastError();
        error=tool_error(winerr);
    }
    if(pipe) CloseHandle(pipe);
    if(child) ns_release(child);
    *pid=-error;
    if(GetEnvironmentVariableW(L"NIXSPAN_POOL_TRACE",NULL,0))
        fprintf(stderr,"pool-fail %ls stage=%s errno=%d win32=%lu server=%lu worker=%lu cwd=%ls\n",
                name,stage,error,winerr,nx_endpoint.server,r.pid,len && len<NS_BASE?cwd:L"<unavailable>");
    return NULL;
}
