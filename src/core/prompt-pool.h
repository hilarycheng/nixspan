#pragma once
#include "git-queries.h"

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
                              HANDLE *marker,HANDLE *repo)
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
        if(!slash || (size_t)(slash-m.base)<=stop) return FALSE;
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

#if defined(NX_POOL_CLIENT)
#include "fish-shared.h"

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

static Launch *prompt_git(const WCHAR *path,const WCHAR *line,WCHAR *env,const ULONG kind[3],
                          const HANDLE handles[3],int *pid,BOOL *handled)
{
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
    BOOL shared=FALSE;
    while(env[units]){
        const WCHAR *v=env+units;
        size_t n=wcslen(v);
        if(!wcscmp(v,L"NIXSPAN_PROMPT_SHARED=1")) shared=TRUE;
        if(!_wcsnicmp(v,key,ARRAYSIZE(key)-1)){
            if(enabled || wcscmp(v+ARRAYSIZE(key)-1,L"1")) unsupported=TRUE;
            enabled=TRUE;
        }
        if(!_wcsnicmp(v,L"GIT_CEILING_DIRECTORIES=",24)){
            if(ceiling) unsupported=TRUE;
            ceiling=v+24;
        }else if(!_wcsnicmp(v,L"GIT_",4) &&
                 _wcsicmp(v,L"GIT_CONFIG_NOSYSTEM=1") && _wcsicmp(v,L"GIT_TERMINAL_PROMPT=0") &&
                 _wcsicmp(v,L"GIT_OPTIONAL_LOCKS=0") &&
                 (wcsncmp(v,L"git_",4) || !wcsstr(v,L"_glyph=") ||
                  wcsstr(v,L"_glyph=")+6!=wcschr(v,'='))) unsupported=TRUE;
        units+=n+1;
        if(units>=32766) return NULL;
    }
    if(!enabled || !shared) return NULL;
    *handled=TRUE;
    WCHAR cwd[MAX_PATH];
    if(unsupported || query==ARRAYSIZE(prompt_args) || !prompt_cwd(cwd)) return NULL;
    return shared_prompt(query,cwd,ceiling,kind,handles,pid,
                         GetEnvironmentVariableW(L"NIXSPAN_POOL_TRACE",NULL,0)!=0);
}
#endif
