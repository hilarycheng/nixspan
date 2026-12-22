#pragma once
#include <process.h>

enum { PROMPT_LIMIT=4 };
static const WCHAR *const prompt_args[]={
    L"\"rev-parse\" \"--git-dir\"",
    L"\"config\" \"--bool\" \"bash.showDirtyState\"",
    L"\"diff\" \"--no-ext-diff\" \"--quiet\" \"--exit-code\"",
    L"\"diff\" \"--cached\" \"--no-ext-diff\" \"--quiet\" \"--exit-code\"",
    L"\"rev-parse\" \"--verify\" \"--quiet\" \"refs/stash\"",
    L"\"rev-list\" \"--left-right\" \"@{upstream}...HEAD\"",
    L"\"describe\" \"--tags\" \"--exact-match\"",
    L"\"symbolic-ref\" \"--quiet\" \"--short\" \"HEAD\"",
    L"\"config\" \"init.defaultBranch\"",
    L"\"rev-parse\" \"--show-prefix\"",
    L"\"rev-parse\" \"--show-toplevel\""
};

typedef struct {
    HANDLE thread,take,image,dir;
    Launch *child;
    WCHAR cwd[MAX_PATH],path[MAX_PATH];
    size_t query,units;
    WCHAR env[];
} PromptSlot;

static SRWLOCK prompt_lock=SRWLOCK_INIT;
static PromptSlot *prompt_slots[PROMPT_LIMIT];

static void prompt_drop(PromptSlot *slot)
{
    if(slot->child) ns_release(slot->child);
    if(slot->dir) CloseHandle(slot->dir);
    if(slot->image) CloseHandle(slot->image);
    slot->dir=slot->image=NULL;
    slot->child=NULL;
    SecureZeroMemory(slot->env,slot->units*sizeof(WCHAR));
}

static Launch *prompt_start(size_t query,WCHAR *env,const WCHAR *cwd,const ULONG kind[3],
                            const HANDLE handles[3],int *pid,BOOL warm)
{
    WCHAR line[192];
    if(swprintf_s(line,ARRAYSIZE(line),L"\"nxgit\" %ls",prompt_args[query])<0) return NULL;
    return prepare_native(L"nxgit",line,env,kind,handles,pid,FALSE,cwd,warm?NS_WARM:NS_LAUNCH);
}

#ifdef NX_SHARED_HOST
static HANDLE prompt_directory(const WCHAR *path)
{
    HANDLE h=lock_path_access(path,TRUE,READ_CONTROL);
    if(!h) return NULL;
    PSID owner=NULL;
    PSECURITY_DESCRIPTOR sd=NULL;
    LaunchUser who={0};
    BOOL valid=ordinary_user(&who,GetCurrentProcess(),TRUE) &&
        GetSecurityInfo(h,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION,&owner,NULL,NULL,NULL,&sd)==ERROR_SUCCESS &&
        owner && EqualSid(owner,who.user);
    if(sd) LocalFree(sd);
    if(valid) return h;
    CloseHandle(h);
    SetLastError(ERROR_ACCESS_DENIED);
    return NULL;
}
#else
static HANDLE prompt_directory(const WCHAR *path){return lock_path(path,TRUE);}
#endif

static BOOL prompt_repository(const WCHAR *cwd,const WCHAR *ceiling,NsMount *mount,
                              HANDLE *marker,HANDLE *repo,BOOL *missing)
{
    WCHAR drive[]={cwd[0],':','\\',0};
    if(GetDriveTypeW(drive)!=DRIVE_FIXED) return FALSE;
    NsMount m={0};
    if(wcscpy_s(m.base,NS_BASE,cwd) || wcscpy_s(m.key,NS_POINT,cwd)) return FALSE;
    m.key[1]=cwd[0]+('a'-'A');
    m.key[0]='/';
    for(WCHAR *p=m.key+2;*p;p++) if(*p=='\\') *p='/';
    if(!components(m.key+3)) return FALSE;
    int boundary=0;
    ns_find(&session,cwd,1,&boundary);
    size_t stop=boundary>2?(size_t)boundary-1:2;
    if(ceiling && *ceiling){
        WCHAR limit[MAX_PATH];
        if(wcscpy_s(limit,ARRAYSIZE(limit),ceiling) || wcschr(limit,';')) return FALSE;
        if(limit[0]=='/' && limit[1]){
            limit[0]=limit[1];
            limit[1]=':';
        }
        for(WCHAR *p=limit;*p;p++) if(*p=='\\') *p='/';
        size_t n=wcslen(limit);
        if(n>2 && limit[n-1]=='/') limit[--n]=0;
        if(n<2 || limit[1]!=':' || (n>2 && (limit[2]!='/' || !components(limit+3)))) return FALSE;
        if((limit[0]|32)==m.key[1] && !_wcsnicmp(m.key+2,limit+2,n-2) &&
           (!m.key[n] || m.key[n]=='/') && n>stop) stop=n;
    }
    for(;;){
        size_t n=wcslen(m.base);
        if(n+6>NS_BASE) return FALSE;
        wcscpy_s(m.base+n,NS_BASE-n,L"\\.git");
        *marker=prompt_directory(m.base);
        DWORD error=GetLastError();
        m.base[n]=0;
        if(*marker) break;
        if(error!=ERROR_FILE_NOT_FOUND && error!=ERROR_PATH_NOT_FOUND) return FALSE;
        WCHAR *slash=wcsrchr(m.base,L'\\');
        if(!slash || (size_t)(slash-m.base)<=stop){
            if(missing && slash) *missing=TRUE;
            return FALSE;
        }
        *slash=0;
    }
    *repo=prompt_directory(m.base);
    if(!*repo){
        CloseHandle(*marker);
        *marker=NULL;
        return FALSE;
    }
    m.key[wcslen(m.base)]=0;
    *mount=m;
    return TRUE;
}

static BOOL prompt_mount(Launch *child,const WCHAR *cwd,const WCHAR *ceiling)
{
    int matched;
    if(ns_find(&session,cwd,1,&matched)>=0) return TRUE;
    NsMount m;
    if(session.count>=NS_MOUNTS ||
       !prompt_repository(cwd,ceiling,&m,&child->marker,&child->repo,NULL)) return FALSE;
    child->box->mounts.entry[session.count]=m;
    child->box->mounts.count=session.count+1;
    return TRUE;
}

static unsigned __stdcall prompt_worker(void *data)
{
    PromptSlot *slot=data;
#ifdef NX_FISH_PREWARM
    if(slot->query==SIZE_MAX){
        slot->child=ns_prewarm(L"nxgit");
        if(slot->child && WaitForSingleObject(slot->take,750)!=WAIT_OBJECT_0) prompt_drop(slot);
        return 0;
    }
#endif
    ULONG closed[3]={0};
    int pid=0;
    slot->dir=lock_path(slot->cwd,TRUE);
    slot->image=lock_path(slot->path,FALSE);
    if(slot->dir && slot->image)
        slot->child=prompt_start(slot->query,slot->env,slot->cwd,closed,NULL,&pid,git_prewarm);
    if(!slot->child || (git_prewarm && !warm_gate(slot->child)) ||
       WaitForSingleObject(slot->take,750)!=WAIT_OBJECT_0) prompt_drop(slot);
    return 0;
}

static void prompt_free(PromptSlot *slot)
{
    prompt_drop(slot);
    if(slot->thread) CloseHandle(slot->thread);
    if(slot->take) CloseHandle(slot->take);
    free(slot);
}

static BOOL prompt_same_env(const WCHAR *a,const WCHAR *b)
{
    if(!*a || !*b) return !*a && !*b;
    for(const WCHAR *p=a;*p;p+=wcslen(p)+1){
        size_t key=wcscspn(p,L"=");
        if(!key || !p[key]) return FALSE;
        for(const WCHAR *prev=a;prev<p;prev+=wcslen(prev)+1)
            if(!_wcsnicmp(p,prev,key+1)) return FALSE;
        const WCHAR *other=b;
        while(*other && wcscmp(p,other)) other+=wcslen(other)+1;
        if(!*other) return FALSE;
    }
    return TRUE;
}

static Launch *prompt_take(PromptSlot *slot,const WCHAR *cwd,const WCHAR *env,size_t units,
                           const ULONG kind[3],const HANDLE handles[3],int *pid)
{
    Launch *child=slot->child;
    if(!child || wcscmp(slot->cwd,cwd) || units!=slot->units ||
       !prompt_same_env(slot->env,env) ||
       !warm_owned(child,slot->path)) return NULL;
    LaunchOffer offer={.magic=NS_LAUNCH,.parent=GetCurrentProcessId(),.child=child->pi.dwProcessId};
    if(!bind_native(child,&offer,kind,handles)) return NULL;
    if(child->release) child->box->mounts=session;
    child->box->offer=offer;
    slot->child=NULL;
    *pid=(int)child->pi.dwProcessId;
    return child;
}

static void prompt_queue(size_t query,const WCHAR *cwd,const WCHAR *path,const WCHAR *env,size_t units)
{
    PromptSlot **entry=&prompt_slots[query%PROMPT_LIMIT];
    if(*entry) return;
    PromptSlot *s=calloc(1,sizeof *s+units*sizeof(WCHAR));
    if(!s) return;
    s->query=query;
    s->units=units;
    memcpy(s->env,env,units*sizeof(WCHAR));
    if(!wcscpy_s(s->cwd,ARRAYSIZE(s->cwd),cwd) && !wcscpy_s(s->path,ARRAYSIZE(s->path),path)){
        s->take=CreateEventW(NULL,FALSE,FALSE,NULL);
        if(s->take) s->thread=(HANDLE)_beginthreadex(NULL,0,prompt_worker,s,0,NULL);
    }
    if(s->thread) *entry=s;
    else prompt_free(s);
}

static BOOL prompt_cwd(WCHAR cwd[MAX_PATH])
{
    DWORD len=GetCurrentDirectoryW(MAX_PATH,cwd);
    if(!len || len>=MAX_PATH) return FALSE;
    if(!wcsncmp(cwd,L"\\\\?\\",4)) {
        wmemmove(cwd,cwd+4,len-3);
        len-=4;
    }
    if(len<4 || cwd[1]!=':' || cwd[2]!='\\') return FALSE;
    if(cwd[0]>='a' && cwd[0]<='z') cwd[0]-=32;
    if(cwd[0]<'A' || cwd[0]>'Z' || cwd[len-1]=='\\') return FALSE;
    return TRUE;
}

#ifdef NX_FISH_PREWARM
#include "fish-prewarm.h"
#endif

#ifdef NX_FISH_DAEMON
#include "fish-daemon.h"
#endif

static Launch *prompt_git(const WCHAR *path,const WCHAR *line,WCHAR *env,const ULONG kind[3],
                          const HANDLE handles[3],int *pid,BOOL *handled)
{
#ifdef NX_PROMPT_TIMING
    PromptTimes times={.begin=life_now()};
#endif
    const WCHAR *leaf=wcsrchr(path,L'\\');
    if(!leaf || _wcsicmp(leaf,L"\\git.exe")) return NULL;
    const WCHAR *args=line[0]=='"'?wcschr(line+1,'"'):NULL;
    args=args && args[1]==' '?args+2:L"";
    size_t query=0;
    while(query<ARRAYSIZE(prompt_args) && wcscmp(args,prompt_args[query])) query++;
    const WCHAR key[]=L"NIXSPAN_PROMPT_POOL=";
    const WCHAR *ceiling=NULL;
    size_t units=0;
    BOOL enabled=FALSE,unsupported=FALSE;
    BOOL native_only=!wcscmp(git_precreate,L"native");
    size_t depth=native_only?0:(size_t)(git_precreate[0]-'0');
    BOOL daemon=FALSE;
    if(depth>PROMPT_LIMIT) return NULL;
    while(env[units]){
        const WCHAR *v=env+units;
        size_t n=wcslen(v);
        if(!_wcsnicmp(v,L"GIT_DIR=",8) || !_wcsnicmp(v,L"GIT_WORK_TREE=",14) ||
           !_wcsnicmp(v,L"GIT_COMMON_DIR=",15)) unsupported=TRUE;
        if(!_wcsnicmp(v,L"GIT_CEILING_DIRECTORIES=",24)){
            if(ceiling) unsupported=TRUE;
            ceiling=v+24;
        }
#ifdef NX_FISH_DAEMON
        if(!wcscmp(v,L"NIXSPAN_PROMPT_DAEMON=1")) daemon=TRUE;
#endif
        if(!_wcsnicmp(v,key,ARRAYSIZE(key)-1)){
            if(enabled || wcscmp(v+ARRAYSIZE(key)-1,L"1")) unsupported=TRUE;
            enabled=TRUE;
        }
        units+=n+1;
        if(units>=32766) unsupported=TRUE;
    }
    units++;
    if(!enabled || (!depth && !native_only && !daemon)) return NULL;
    *handled=TRUE;
    if(unsupported || query==ARRAYSIZE(prompt_args)) return NULL;
    WCHAR cwd[MAX_PATH],image[MAX_PATH];
    if(!prompt_cwd(cwd)) return NULL;
#ifdef NX_POOL_CLIENT
    if(!TryAcquireSRWLockExclusive(&prompt_lock)) return NULL;
    Launch *leased=daemon?daemon_dispatch(query,cwd,ceiling,env,kind,handles,pid):NULL;
    ReleaseSRWLockExclusive(&prompt_lock);
    return leased;
#endif
    DWORD len=GetModuleFileNameW(NULL,image,ARRAYSIZE(image));
    if(!len || len>=ARRAYSIZE(image)) return NULL;
    WCHAR *base=wcsrchr(image,L'\\');
    if(!base || wcscpy_s(base,ARRAYSIZE(image)-(size_t)(base-image),L"\\nxgit.exe")) return NULL;
    if(!TryAcquireSRWLockExclusive(&prompt_lock)) return NULL;
#ifdef NX_FISH_DAEMON
    if(daemon){
        prompt_seen=FALSE;
        if(!query) prompt_fill(0,"cleanup");
        Launch *reply=daemon_dispatch(query,cwd,ceiling,env,kind,handles,pid);
        if(reply){
            ReleaseSRWLockExclusive(&prompt_lock);
            return reply;
        }
    }else if(git_session.worker){
        daemon_close();
    }
#endif
#ifdef NX_FISH_PREWARM
    if(git_prewarm && depth){
        Launch *bound=prompt_dispatch(query,depth,cwd,ceiling,env,kind,handles,pid);
        ReleaseSRWLockExclusive(&prompt_lock);
        return bound;
    }
#endif
    Launch *child=NULL;
    for(size_t i=0;i<PROMPT_LIMIT;i++){
        PromptSlot *slot=prompt_slots[i];
        if(!slot) continue;
        if(query && slot->query>query && slot->query<=query+depth &&
           WaitForSingleObject(slot->thread,0)==WAIT_TIMEOUT) continue;
#ifdef NX_PROMPT_TIMING
        if(slot->query==query) times.wait=life_now();
#endif
        if(!SetEvent(slot->take) || WaitForSingleObject(slot->thread,5000)!=WAIT_OBJECT_0) continue;
        if(depth && slot->query==query){
#ifdef NX_PROMPT_TIMING
            times.ready=life_now();
#endif
            child=prompt_take(slot,cwd,env,units,kind,handles,pid);
        }
        prompt_free(slot);
        prompt_slots[i]=NULL;
    }
    BOOL hit=child!=NULL;
    if(!child) child=prompt_start(query,env,cwd,kind,handles,pid,FALSE);
#ifdef NX_PROMPT_TIMING
    times.bound=life_now();
#endif
    if(child && !prompt_mount(child,cwd,ceiling)){
        ns_release(child);
        child=NULL;
    }
#ifdef NX_PROMPT_TIMING
    times.mounted=life_now();
#endif
    if(child && query)
        for(size_t j=query+1;j<ARRAYSIZE(prompt_args) && j<=query+depth;j++)
            prompt_queue(j,cwd,image,env,units);
    ReleaseSRWLockExclusive(&prompt_lock);
#ifdef NX_PROMPT_TIMING
    times.queued=life_now();
    times.query=(long long)query;
    times.hit=hit;
    if(child) child->prompt=times;
#endif
    if(GetEnvironmentVariableW(L"NIXSPAN_POOL_TRACE",NULL,0))
        fprintf(stderr,"prompt-pool %zu %zu %s\n",depth,query,!child?"denied":hit?"hit":"fresh");
    return child;
}
