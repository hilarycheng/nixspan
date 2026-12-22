#pragma once

static BOOL prompt_seen;

static void prompt_fill(size_t depth,const char *source)
{
    size_t kept=0;
    for(size_t i=0;i<PROMPT_LIMIT;i++){
        PromptSlot *s=prompt_slots[i];
        if(!s) continue;
        prompt_slots[i]=NULL;
        if(WaitForSingleObject(s->thread,0)==WAIT_OBJECT_0){
            prompt_free(s);
            continue;
        }
        prompt_slots[kept++]=s;
    }
    size_t start=kept;
    while(kept<depth){
        PromptSlot *s=calloc(1,sizeof *s);
        if(!s) break;
        s->query=SIZE_MAX;
        s->take=CreateEventW(NULL,FALSE,FALSE,NULL);
        if(s->take) s->thread=(HANDLE)_beginthreadex(NULL,0,prompt_worker,s,0,NULL);
        if(!s->thread){
            prompt_free(s);
            break;
        }
        prompt_slots[kept++]=s;
    }
    if(kept>start && GetEnvironmentVariableW(L"NIXSPAN_POOL_TRACE",NULL,0))
        fprintf(stderr,"prompt-warm %s %zu\n",source,kept-start);
}

static void prompt_seed(BOOL startup)
{
#ifdef NX_POOL_CLIENT
    (void)startup;
    return;
#endif
    if(!git_prewarm || git_precreate[0]<'1' || git_precreate[0]>'4') return;
    if(startup){
        BOOL interactive=FALSE;
        for(int i=1;i<__argc;i++){
            if(!strcmp(__argv[i],"-c") || !strcmp(__argv[i],"--")) break;
            if(!strcmp(__argv[i],"-i") || !strcmp(__argv[i],"--interactive")) interactive=TRUE;
        }
        if(!interactive) return;
    }
    WCHAR ceiling[MAX_PATH]={0};
    if(GetEnvironmentVariableW(L"GIT_DIR",NULL,0) ||
       GetEnvironmentVariableW(L"GIT_WORK_TREE",NULL,0) ||
       GetEnvironmentVariableW(L"GIT_COMMON_DIR",NULL,0) ||
       GetEnvironmentVariableW(L"GIT_CEILING_DIRECTORIES",ceiling,MAX_PATH)>=MAX_PATH) return;
    if(!TryAcquireSRWLockExclusive(&prompt_lock)) return;
    WCHAR cwd[MAX_PATH];
    NsMount m;
    HANDLE marker=NULL,repo=NULL;
    if((startup || prompt_seen) && prompt_cwd(cwd) &&
       prompt_repository(cwd,ceiling,&m,&marker,&repo,NULL)){
        CloseHandle(repo);
        CloseHandle(marker);
        prompt_fill((size_t)(git_precreate[0]-'0'),startup?"startup":"command");
    }
    ReleaseSRWLockExclusive(&prompt_lock);
}

static int prompt_bind(Launch *child,size_t query,const WCHAR *cwd,const WCHAR *ceiling,
                       const WCHAR *env,const ULONG kind[3],const HANDLE handles[3])
{
    NsMounts mounts=session;
    int matched;
    if(ns_find(&mounts,cwd,1,&matched)<0){
        if(mounts.count>=NS_MOUNTS || !prompt_repository(cwd,ceiling,
           &mounts.entry[mounts.count],&child->marker,&child->repo,NULL)) return 0;
        mounts.count++;
    }
    WCHAR text[192];
    const WCHAR *argv[16],*envp[NS_ITEMS+1];
    if(wcscpy_s(text,ARRAYSIZE(text),prompt_args[query])) return 0;
    size_t n=0;
    argv[n++]=L"nxgit";
    for(WCHAR *p=text;*p;){
        if(*p++!='"' || n+1>=ARRAYSIZE(argv)) return 0;
        argv[n++]=p;
        p=wcschr(p,'"');
        if(!p) return 0;
        *p++=0;
        if(*p && *p++!=' ') return 0;
    }
    argv[n]=NULL;
    n=0;
    for(const WCHAR *p=env;*p;p+=wcslen(p)+1){
        if(n==NS_ITEMS) return 0;
        envp[n++]=p;
    }
    envp[n]=NULL;
    NsFd fd[3]={0};
    for(int i=0;i<3;i++) if(kind[i]) fd[i]=(NsFd){kind[i],handles[i]};
    int pid=bind_warm_at(child,argv,envp,cwd,fd,3,&mounts);
    if(pid) child->prompt_bound=TRUE;
    return pid;
}

static Launch *prompt_dispatch(size_t query,size_t depth,const WCHAR *cwd,
                               const WCHAR *ceiling,WCHAR *env,const ULONG kind[3],
                               const HANDLE handles[3],int *pid)
{
    size_t remaining=ARRAYSIZE(prompt_args)-query;
    if(!query){
        NsMount m;
        HANDLE marker=NULL,repo=NULL;
        BOOL missing=FALSE;
        prompt_seen=prompt_repository(cwd,ceiling,&m,&marker,&repo,&missing);
        if(!prompt_seen){
            if(!missing) return NULL;
            HANDLE dir=lock_path(cwd,TRUE);
            if(!dir) return NULL;
            Launch *probe=prompt_start(query,env,cwd,kind,handles,pid,FALSE);
            if(probe) probe->late_dir=dir;
            else CloseHandle(dir);
            return probe;
        }
        CloseHandle(repo);
        CloseHandle(marker);
    }
    prompt_fill(min(depth,remaining),"request");
    Launch *child=NULL;
    PromptSlot *slot=prompt_slots[0];
    if(slot && SetEvent(slot->take) && WaitForSingleObject(slot->thread,5000)==WAIT_OBJECT_0){
        child=slot->child;
        slot->child=NULL;
        prompt_free(slot);
        prompt_slots[0]=NULL;
    }
    if(child){
        *pid=prompt_bind(child,query,cwd,ceiling,env,kind,handles);
        if(!*pid){
            ns_release(child);
            child=NULL;
        }
    }else{
        child=prompt_start(query,env,cwd,kind,handles,pid,FALSE);
        if(child && !prompt_mount(child,cwd,ceiling)){
            ns_release(child);
            child=NULL;
        }
    }
    if(child) prompt_fill(min(depth,remaining-1),"refill");
    if(GetEnvironmentVariableW(L"NIXSPAN_POOL_TRACE",NULL,0))
        fprintf(stderr,"prompt-pool %zu %zu %s\n",depth,query,
                !child?"denied":child->prompt_bound?"hit":"fresh");
    return child;
}
