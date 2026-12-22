#pragma once
#include "git-protocol.h"

struct PromptResult {
    int pid;
    DWORD code,size;
    char text[4096];
};

typedef struct {
    Launch *worker;
    HANDLE in,out;
    WCHAR cwd[MAX_PATH],root[MAX_PATH],image[MAX_PATH];
    char logical[1024],prefix[1024];
    uint32_t sent;
    unsigned long generation;
    Response reply;
} GitSession;

static GitSession git_session;

static void daemon_close(void)
{
    GitSession *s=&git_session;
    if(s->in) CloseHandle(s->in);
    if(s->out) CloseHandle(s->out);
    ns_release(s->worker);
    SecureZeroMemory(s,sizeof *s);
}

static HANDLE daemon_pin(const WCHAR *path)
{
    UNICODE_STRING name;
    if(RtlDosPathNameToNtPathName_U_WithStatus(path,&name,NULL,NULL)<0) return NULL;
    OBJECT_ATTRIBUTES a={0};
    a.Length=sizeof a;
    a.Attributes=OBJ_CASE_INSENSITIVE|OBJ_DONT_REPARSE;
    a.ObjectName=&name;
    IO_STATUS_BLOCK io;
    HANDLE h=NULL;
    NTSTATUS rc=NtOpenFile(&h,READ_CONTROL|FILE_TRAVERSE|FILE_READ_ATTRIBUTES|SYNCHRONIZE,&a,&io,
                           FILE_SHARE_READ|FILE_SHARE_WRITE,FILE_DIRECTORY_FILE|FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&name);
    if(rc<0) return NULL;
    PSID owner=NULL;
    LaunchUser user={0};
    PSECURITY_DESCRIPTOR sd=NULL;
    BOOL valid=ordinary_user(&user,GetCurrentProcess(),TRUE) &&
        GetSecurityInfo(h,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION,&owner,NULL,NULL,NULL,&sd)==ERROR_SUCCESS &&
        owner && EqualSid(owner,user.user);
    if(sd) LocalFree(sd);
    if(valid) return h;
    CloseHandle(h);
    return NULL;
}

static BOOL daemon_start(GitSession *s,const WCHAR *root)
{
    WCHAR marker[MAX_PATH];
    if(wcscpy_s(s->root,MAX_PATH,root) ||
       swprintf_s(marker,MAX_PATH,L"%ls\\.git",root)<0 ||
       swprintf_s(s->image,MAX_PATH,L"%ls\\bin\\nxgitd.exe",session.entry[0].base)<0) return FALSE;
    HANDLE repo=daemon_pin(root),git=daemon_pin(marker);
    HANDLE read_end=NULL,write_end=NULL;
    if(repo && git && CreatePipe(&read_end,&s->in,NULL,4096) && CreatePipe(&s->out,&write_end,NULL,4096)){
        HANDLE handles[3]={read_end,write_end,NULL};
        ULONG kinds[3]={NS_READER,NS_WRITER,0};
        WCHAR env[]=L"GIT_CONFIG_NOSYSTEM=1\0GIT_CONFIG_GLOBAL=/dev/null\0GIT_NO_LAZY_FETCH=1\0"
                    L"GIT_NO_REPLACE_OBJECTS=1\0GIT_OPTIONAL_LOCKS=0\0GIT_TERMINAL_PROMPT=0\0PATH=/bin\0";
        int pid=0;
        s->worker=prepare_native(L"nxgitd",L"\"nxgitd\"",env,kinds,handles,&pid,FALSE,root,NS_LAUNCH);
    }
    if(read_end) CloseHandle(read_end);
    if(write_end) CloseHandle(write_end);
    if(!s->worker){
        if(repo) CloseHandle(repo);
        if(git) CloseHandle(git);
        return FALSE;
    }
    s->worker->repo=repo;
    s->worker->marker=git;
    if(!warm_owned(s->worker,s->image)) return FALSE;
    NsMounts single={.count=1};
    if(wcscpy_s(single.entry[0].base,NS_BASE,root) || wcscpy_s(single.entry[0].key,NS_POINT,L"/")) return FALSE;
    s->worker->box->mounts=single;
    return ns_resume(s->worker,(int)s->worker->pi.dwProcessId);
}

static unsigned __stdcall daemon_receive(void *arg)
{
    GitSession *s=arg;
    DWORD got;
    return ReadFile(s->out,&s->reply,sizeof s->reply,&got,NULL) && got==sizeof s->reply;
}

static BOOL daemon_snapshot(GitSession *s,uint32_t op)
{
    Request q={NX_STATUS,NX_VERSION,op,++s->sent};
    DWORD n,ok=0;
    if(!WriteFile(s->in,&q,sizeof q,&n,NULL) || n!=sizeof q) return FALSE;
    HANDLE thread=(HANDLE)_beginthreadex(NULL,0,daemon_receive,s,0,NULL);
    if(!thread) return FALSE;
    if(WaitForSingleObject(thread,2000)!=WAIT_OBJECT_0){
        CancelSynchronousIo(thread);
        ns_release(s->worker);
        s->worker=NULL;
        WaitForSingleObject(thread,INFINITE);
    }else if(!GetExitCodeThread(thread,&ok)) ok=0;
    CloseHandle(thread);
    Response *r=&s->reply;
    Status *v=&r->status;
    return ok==1 && !memcmp(&r->header,&q,sizeof q) &&
           v->branch[0] && safe_text(v->branch,sizeof v->branch,0) &&
           safe_text(v->tag,sizeof v->tag,0) && !memcmp(v->root,"/",2) &&
           !memcmp(v->gitdir,".git",5) && !v->prefix[0] &&
           (unsigned)v->staged<2 && (unsigned)v->stashed<2 && v->ahead>=-1 && v->behind>=-1 &&
           safe_text(r->default_branch,sizeof r->default_branch,0) &&
           r->show_dirty>=-1 && r->show_dirty<=1 && (unsigned)r->dirty<2;
}

static BOOL daemon_path(const WCHAR *w,char *out,int cap,BOOL trailing)
{
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w,-1,out,cap,NULL,NULL);
    if(n<=0 || n>=cap || !safe_text(out,cap,1)) return FALSE;
    for(int i=0;i<n;i++) if(out[i]=='\\') out[i]='/';
    if(trailing && n>1){out[n-1]='/';out[n]=0;}
    return TRUE;
}

static BOOL daemon_refresh(GitSession *s,const WCHAR *cwd,const WCHAR *ceiling,uint32_t op)
{
    NsMount m;
    HANDLE marker=NULL,repo=NULL;
    if(!prompt_repository(cwd,ceiling,&m,&marker,&repo,NULL)) return FALSE;
    CloseHandle(marker);
    CloseHandle(repo);
    size_t n=wcslen(m.base);
    if(wcsncmp(cwd,m.base,n) || (cwd[n] && cwd[n]!='\\')) return FALSE;
    const WCHAR *sub=cwd+n+(cwd[n]!=0);
    if(!_wcsnicmp(sub,L".git",4) && (!sub[4] || sub[4]=='\\')) return FALSE;
    if(s->worker && (wcscmp(m.base,s->root) || s->sent>=NX_LIMIT || !warm_owned(s->worker,s->image)))
        daemon_close();
    if(!s->worker && !daemon_start(s,m.base)) return FALSE;
    int matched;
    int index=ns_find(&session,m.base,1,&matched);
    WCHAR logical[2*MAX_PATH];
    if(index<0){
        if(wcscpy_s(logical,ARRAYSIZE(logical),m.key)) return FALSE;
    }else{
        const WCHAR *key=session.entry[index].key;
        if(swprintf_s(logical,ARRAYSIZE(logical),L"%ls%ls",
           !wcscmp(key,L"/") && m.base[matched]?L"":key,m.base+matched)<0) return FALSE;
    }
    return !wcscpy_s(s->cwd,MAX_PATH,cwd) && daemon_path(logical,s->logical,sizeof s->logical,FALSE) &&
           daemon_path(sub,s->prefix,sizeof s->prefix,TRUE) && daemon_snapshot(s,op);
}

#ifdef NX_POOL_CLIENT
#include "fish-shared.h"
#endif

static Launch *daemon_dispatch(size_t query,const WCHAR *cwd,const WCHAR *ceiling,WCHAR *env,
                               const ULONG kind[3],const HANDLE handles[3],int *pid)
{
    GitSession *s=&git_session;
    unsigned long generation=0;
    uint32_t op=NX_FULL;
    BOOL trace=GetEnvironmentVariableW(L"NIXSPAN_POOL_TRACE",NULL,0)!=0;
    const WCHAR key[]=L"NIXSPAN_PROMPT_SEQUENCE=";
    for(const WCHAR *p=env;*p;p+=wcslen(p)+1){
        if(!_wcsnicmp(p,key,ARRAYSIZE(key)-1)){
            WCHAR *end;
            generation=wcstoul(p+ARRAYSIZE(key)-1,&end,10);

            if(*end || !generation || generation==ULONG_MAX) return NULL;
        }
        if(!_wcsicmp(p,L"NIXSPAN_PROMPT_DETAIL=brief")) op=NX_SNAPSHOT;
        if(!wcsncmp(p,L"git_",4) && wcsstr(p,L"_glyph=") && wcsstr(p,L"_glyph=")+6==wcschr(p,'=')) continue;
        if(!_wcsnicmp(p,L"GIT_",4) && _wcsnicmp(p,L"GIT_CEILING_DIRECTORIES=",24) &&
           _wcsicmp(p,L"GIT_CONFIG_NOSYSTEM=1") && _wcsicmp(p,L"GIT_TERMINAL_PROMPT=0") &&
           _wcsicmp(p,L"GIT_OPTIONAL_LOCKS=0")){
            if(trace && !query) fprintf(stderr,"unsupported setting %.*ls\n",(int)wcscspn(p,L"="),p);
            return NULL;
        }
    }

    if(!generation) return NULL;
#ifdef NX_POOL_CLIENT
    for(const WCHAR *p=env;*p;p+=wcslen(p)+1){
        if(wcscmp(p,L"NIXSPAN_PROMPT_SHARED=1")) continue;
        if(s->worker) daemon_close();
        return shared_prompt(query,cwd,ceiling,kind,handles,pid,trace);
    }
    return NULL;
#endif
    if(!query){
        if(!daemon_refresh(s,cwd,ceiling,op)){
            if(trace) fprintf(stderr,"daemon-miss %u\n",s->sent);
            daemon_close();
            return NULL;
        }
        s->generation=generation;
    }
    if(!s->worker || generation!=s->generation || wcscmp(s->cwd,cwd) || s->reply.header.op!=op)
        return NULL;
    Response *r=&s->reply;
    Status *v=&r->status;
    const char *line=NULL;
    char gitdir[1024];
    DWORD code=0;
    switch(query){
    case 0:
        if(!*s->prefix) line=".git";
        else{
            if(sprintf_s(gitdir,sizeof gitdir,"%s/.git",s->logical)<0) return NULL;
            line=gitdir;
        }
        break;
    case 1:
        if(op!=NX_FULL) return NULL;
        if(r->show_dirty<0) code=1;
        else line=r->show_dirty?"true":"false";
        break;
    case 2:
        if(op!=NX_FULL || !r->show_dirty) return NULL;
        code=r->dirty;
        break;
    case 3: code=v->staged; break;
    case 4:
        if(v->stashed) return NULL;
        code=1;
        break;
    case 5:
        if(v->ahead>0 || v->behind>0) return NULL;
        if(v->ahead<0) code=128;
        break;
    case 6:
        if(*v->tag) line=v->tag;
        else code=128;
        break;
    case 7: line=v->branch; break;
    case 8:
        if(op!=NX_FULL) return NULL;
        if(*r->default_branch) line=r->default_branch;
        else code=1;
        break;
    case 9: line=s->prefix; break;
    case 10: line=s->logical; break;
    default: return NULL;
    }
    if(line && ((kind[1]!=NS_WRITER && kind[1]!=10) || GetFileType(handles[1])!=FILE_TYPE_PIPE ||
                strlen(line)>=sizeof(((struct PromptResult *)0)->text)-1)) return NULL;
    Launch *child=calloc(1,sizeof *child);
    if(!child) return NULL;
    struct PromptResult *result=calloc(1,sizeof *result);
    child->result=result;
    if(!result || (line && !DuplicateHandle(GetCurrentProcess(),handles[1],GetCurrentProcess(),
                                            &child->streams[1],0,FALSE,DUPLICATE_SAME_ACCESS))){
        ns_release(child);
        return NULL;
    }
    if(line){
        size_t n=strlen(line);
        memcpy(result->text,line,n);
        result->text[n]='\n';
        result->size=(DWORD)n+1;
    }
    result->code=code;
    result->pid=*pid=(int)s->worker->pi.dwProcessId;
    if(trace) fprintf(stderr,"daemon-hit %lu %u %zu %d %lu\n",generation,s->sent,query,*pid,code);
    if(query==10) s->generation=0;
    return child;
}
