/* The host owns the pseudoconsole, its pipes and the pane's nested job.
   Each request runs under the corresponding Rust session lock. No Windows
   handle, executable path or process ID comes from an application packet. */
typedef struct {
    HANDLE server,job,tree,input,output,shell,image;
    HPCON console;
    COORD size;
} PaneHost;

static BOOL pane_size(COORD *size,const BYTE *data)
{
    UINT rows=data[0]|((UINT)data[1]<<8),cols=data[2]|((UINT)data[3]<<8);
    if(!cols || !rows || rows>1000 || cols>1000 || rows*cols>250000) return FALSE;
    *size=(COORD){(SHORT)cols,(SHORT)rows};
    return TRUE;
}

void pool_pane_close(PaneHost *p)
{
    if(!p) return;
    if(p->tree) CloseHandle(p->tree);
    if(p->input) CloseHandle(p->input);
    if(p->output) CloseHandle(p->output);
    if(p->console) ClosePseudoConsole(p->console);
    if(p->shell) CloseHandle(p->shell);
    if(p->image) CloseHandle(p->image);
    if(p->job) CloseHandle(p->job);
    if(p->server) CloseHandle(p->server);
    HeapFree(GetProcessHeap(),0,p);
}

PaneHost *pool_pane_open(HANDLE pipe,const BYTE size[8])
{
    DWORD pid;
    if(!GetNamedPipeClientProcessId(pipe,&pid) || !pid) return NULL;
    COORD cells;
    if(!pane_size(&cells,size)) return NULL;
    PaneHost *p=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof *p);
    if(!p) return NULL;
    p->size=cells;
    HANDLE self=GetCurrentProcess();
    AcquireSRWLockShared(&clients_lock);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        HANDLE server=leases[i].server;
        if(!server || GetProcessId(server)!=pid || WaitForSingleObject(server,0)!=WAIT_TIMEOUT) continue;
        if(DuplicateHandle(self,server,self,&p->server,0,FALSE,DUPLICATE_SAME_ACCESS))
            DuplicateHandle(self,leases[i].helpers,self,&p->job,
                            JOB_OBJECT_QUERY|JOB_OBJECT_ASSIGN_PROCESS,FALSE,0);
        break;
    }
    ReleaseSRWLockShared(&clients_lock);
    if(!p->job){pool_pane_close(p);return NULL;}
    return p;
}

static BOOL pane_child(PaneHost *p,HANDLE pipe)
{
    DWORD id;
    if(WaitForSingleObject(p->server,0)!=WAIT_TIMEOUT ||
       !GetNamedPipeClientProcessId(pipe,&id) || !id) return FALSE;
    HANDLE child=shared_active(id);
    if(!child) return FALSE;
    BOOL member=FALSE;
    PROCESS_BASIC_INFORMATION info={0};
    BOOL valid=IsProcessInJob(child,p->job,&member) && member &&
        !NtQueryInformationProcess(child,ProcessBasicInformation,&info,sizeof info,NULL) &&
        info.UniqueProcessId==id && (ULONG_PTR)info.Reserved3==GetProcessId(p->server) &&
        WaitForSingleObject(child,0)==WAIT_TIMEOUT;
    CloseHandle(child);
    return valid;
}

static HANDLE pane_directory(const char *name,WCHAR cwd[NS_BASE])
{
    WCHAR path[NS_BASE];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,path,NS_BASE) ||
       path[0]!='/' || wcschr(path,L'\\')) return NULL;
    int len;
    int index=ns_find(&session,path,0,&len);
    if(index<0) return NULL;
    WCHAR *tail=path+len;
    if(*tail=='/') tail++;
    for(WCHAR *s=tail;*s;s++) if(*s=='/') *s='\\';
    if(swprintf_s(cwd,NS_BASE,L"%ls%ls%ls",session.entry[index].base,*tail?L"\\":L"",tail)<0 ||
       !ns_valid_cwd(cwd,&session)) return NULL;
    return nx_pin(cwd,TRUE);
}

static BOOL pane_console(PaneHost *p)
{
    HANDLE in=NULL,out=NULL;
    DWORD mode=PIPE_NOWAIT;
    BOOL ok=CreatePipe(&in,&p->input,NULL,65536) &&
        CreatePipe(&p->output,&out,NULL,65536) &&
        SetNamedPipeHandleState(p->input,&mode,NULL,NULL) &&
        CreatePseudoConsole(p->size,in,out,0,&p->console)==S_OK;
    if(in) CloseHandle(in);
    if(out) CloseHandle(out);
    return ok;
}

/* Only the installed, pinned console launchers are allowed. The shell
   receives one quoted command. Windows never parses it through cmd.exe. */
static BOOL pane_command(WCHAR *command,size_t capacity,const WCHAR *path,BOOL fish,const char *text)
{
    if(!*text)
        return swprintf_s(command,capacity,L"\"%ls\" %ls",path,
            fish?L"-N -i -C \"source /etc/fish/nixspan.fish\"":L"-i")>0;
    WCHAR arg[4096];
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,arg,ARRAYSIZE(arg))) return FALSE;
    int start=swprintf_s(command,capacity,L"\"%ls\" %ls-c \"",path,fish?L"-N -P ":L"");
    if(start<0) return FALSE;
    size_t n=(size_t)start;
    for(WCHAR *s=arg;;){
        size_t count=0;
        while(*s=='\\'){s++;count++;}
        if(!*s || *s=='"') count=2*count+(*s=='"');
        if(n+count+3>capacity) return FALSE;
        while(count--) command[n++]='\\';
        if(!*s) break;
        command[n++]=*s++;
    }
    command[n++]='"';
    command[n]=0;
    return TRUE;
}

static BOOL pane_environment(WCHAR *env,size_t capacity,const char *tmux,const char *pane)
{
    WCHAR win[MAX_PATH],session_name[260],pane_name[32];
    DWORD n=GetWindowsDirectoryW(win,ARRAYSIZE(win));
    if(!n || n>=ARRAYSIZE(win) ||
       !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,tmux,-1,session_name,ARRAYSIZE(session_name)) ||
       !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,pane,-1,pane_name,ARRAYSIZE(pane_name))) return FALSE;
    const WCHAR *root=session.entry[0].base;
    /* An explicit block avoids inheriting the build host's environment. */
    return swprintf_s(env,capacity,L"LANG=C.UTF-8%lcPATH=/bin%lcSystemRoot=%ls%lc"
        L"TEMP=%ls\\tmp%lcTERM=xterm-256color%lcTMP=%ls\\tmp%lcTMUX=%ls%lc"
        L"TMUX_PANE=%ls%lcWINDIR=%ls%lc",0,0,win,0,root,0,0,root,0,session_name,0,
        pane_name,0,win,0)>0;
}

int pool_pane_start(PaneHost *p,HANDLE pipe,BYTE *data,DWORD length)
{
    if(!p || p->shell || p->tree || length<5 || length>4096 || data[0]>1 ||
       !pane_child(p,pipe)) return -13;
    const char *field[4],*s=(const char *)data+1,*end=(const char *)data+length;
    for(size_t i=0;i<ARRAYSIZE(field);i++){
        field[i]=s;
        const char *next=memchr(s,0,(size_t)(end-s));
        if(!next) return -22;
        s=next+1;
    }
    if(s!=end) return -22;
    WCHAR path[MAX_PATH],cwd[NS_BASE],command[9200],env[2048]={0};
    BOOL fish=data[0]!=0;
    if(swprintf_s(path,MAX_PATH,L"%ls\\bin\\%ls.exe",session.entry[0].base,
                   fish?L"fish":L"bash")<0 ||
       !pane_command(command,ARRAYSIZE(command),path,fish,field[3]) ||
       !pane_environment(env,ARRAYSIZE(env),field[1],field[2])) return -22;
    HANDLE directory=pane_directory(field[0],cwd);
    if(!directory) return -13;
    int result=-5;
    STARTUPINFOEXW start={0};
    start.StartupInfo.cb=sizeof start;
    SIZE_T bytes=0;
    BOOL initialized=FALSE;
    PROCESS_INFORMATION pi={0};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    p->tree=CreateJobObjectW(NULL,NULL);
    p->image=nx_pin(path,FALSE);
    HANDLE jobs[]={group_job,p->job,p->tree};
    if(!p->image || !p->tree ||
       !SetInformationJobObject(p->tree,JobObjectExtendedLimitInformation,&limits,sizeof limits) ||
       !pane_console(p)) goto done;
    InitializeProcThreadAttributeList(NULL,2,0,&bytes);
    if(!bytes || bytes>65536) goto done;
    start.lpAttributeList=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,bytes);
    if(!start.lpAttributeList || !InitializeProcThreadAttributeList(start.lpAttributeList,2,0,&bytes))
        goto done;
    initialized=TRUE;
    /* Enroll atomically. No uncontained child is ever resumed. */
    if(!UpdateProcThreadAttribute(start.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                  p->console,sizeof p->console,NULL,NULL) ||
       !UpdateProcThreadAttribute(start.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                  jobs,sizeof jobs,NULL,NULL) ||
       !CreateProcessW(path,command,NULL,NULL,FALSE,EXTENDED_STARTUPINFO_PRESENT|CREATE_UNICODE_ENVIRONMENT,
                       env,cwd,&start.StartupInfo,&pi)) goto done;
    CloseHandle(pi.hThread);
    p->shell=pi.hProcess;
    result=0;
done:
    if(initialized) DeleteProcThreadAttributeList(start.lpAttributeList);
    if(start.lpAttributeList) HeapFree(GetProcessHeap(),0,start.lpAttributeList);
    CloseHandle(directory);
    return result;
}

int pool_pane_request(PaneHost *p,unsigned op,unsigned flags,BYTE *data,DWORD size)
{
    if(op==28 && size==8){
        COORD coord;
        if(!pane_size(&coord,data)) return -22;
        if(p->console && ResizePseudoConsole(p->console,coord)!=S_OK) return -5;
        p->size=coord;
        return 0;
    }
    if(!p->shell) return op==5?0:-11;
    BOOL done=WaitForSingleObject(p->shell,0)!=WAIT_TIMEOUT;
    DWORD count=0;
    if(op==27){
        if(!done) return -11;
        if(!GetExitCodeProcess(p->shell,&count)) return -5;
        return count<256?(int)count:125;
    }
    if(op==3){
        if(done) return -32;
        if(!WriteFile(p->input,data,size,&count,NULL)) return GetLastError()==ERROR_NO_DATA?-11:-32;
        return count?(int)count:-11;
    }
    DWORD avail=0;
    if(!PeekNamedPipe(p->output,NULL,0,NULL,&avail,NULL)) done=TRUE;
    if(op==5) return (avail && (flags&1)?1:0) | (done && !avail?16:0) | (!done && (flags&4)?4:0);
    if(op!=2) return -22;
    if(!avail) return done?0:-11;
    if(!ReadFile(p->output,data,min(avail,size),&count,NULL)) return -5;
    return (int)count;
}
