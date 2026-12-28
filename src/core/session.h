#pragma once
#include "mount.h"

static NsMounts session;
static WCHAR home[1024],host_home[MAX_PATH];
static SIZE_T worker_memory_bytes,pool_memory_bytes;

/* Unset or zero means unlimited. Check for overflow before converting to bytes. */
static int parse_memory_mib(const WCHAR *s,SIZE_T *bytes)
{
    const SIZE_T mib=1024*1024;
    SIZE_T value=0;
    if(!*s) return 0;
    for(;*s;s++){
        if(*s<'0' || *s>'9') return 0;
        SIZE_T digit=(SIZE_T)(*s-'0');
        if(value>(SIZE_MAX/mib-digit)/10) return 0;
        value=value*10+digit;
    }
    *bytes=value*mib;
    return 1;
}

static int append_mount(const WCHAR *key,const WCHAR *base)
{
    if(session.count>=NS_MOUNTS || wcslen(key)>=NS_POINT || wcslen(base)>=NS_BASE) return 0;
    for(ULONG i=0;i<session.count;i++)
        if(!_wcsicmp(key,session.entry[i].key)) return 0;
    NsMount *m=&session.entry[session.count++];
    return !wcscpy_s(m->key,NS_POINT,key) && !wcscpy_s(m->base,NS_BASE,base);
}

static int directory(const WCHAR *p)
{
    HANDLE h=lock_path(p,TRUE);
    if(!h) return 0;
    CloseHandle(h);
    return 1;
}

static int components(const WCHAR *s)
{
    if(!*s || wcspbrk(s,L"\\:*?\"<>|")) return 0;
    for(;;){
        size_t n=wcscspn(s,L"/");
        if(!n || n>255 || s[n-1]=='.' || s[n-1]==' ') return 0;
        for(size_t i=0;i<n;i++) if(s[i]<32) return 0;
        if(!s[n]) return 1;
        s+=n+1;
    }
}

static int mount_line(WCHAR *line)
{
    WCHAR *state=NULL,*src=wcstok_s(line,L" \t",&state);
    WCHAR *key=wcstok_s(NULL,L" \t",&state);
    if(!src || !key || key[0]!='/' || wcslen(key)<3 || key[2]=='/' || !components(key+1)) return 0;
    const WCHAR *fields[]={L"ntfs",L"defaults",L"0",L"0"};
    for(int i=0;i<4;i++){
        WCHAR *word=wcstok_s(NULL,L" \t",&state);
        if(!word || wcscmp(word,fields[i])) return 0;
    }
    if(wcstok_s(NULL,L" \t",&state)) return 0;
    const WCHAR *blocked[]={L"/bin",L"/usr",L"/etc",L"/dev",L"/proc",L"/var",L"/tmp"};
    for(size_t i=0;i<ARRAYSIZE(blocked);i++){
        size_t n=wcslen(blocked[i]);
        if(!_wcsnicmp(key,blocked[i],n) && (!key[n] || key[n]=='/')) return 0;
    }
    WCHAR *space;
    while((space=wcsstr(src,L"\\040"))!=NULL){
        *space=' ';
        wmemmove(space+1,space+4,wcslen(space+4)+1);
    }
    if(src[0]>='a' && src[0]<='z') src[0]-=32;
    if(src[0]<'A' || src[0]>'Z' || src[1]!=':' || src[2]!='/' || !components(src+3)) return 0;
    for(WCHAR *p=src;*p;p++) if(*p=='/') *p='\\';
    WCHAR drive[]={src[0],':','\\',0};
    return GetDriveTypeW(drive)==DRIVE_FIXED &&
           directory(src) && append_mount(key,src);
}

static int read_config(const WCHAR *root,int mounts)
{
    WCHAR path[MAX_PATH];
    if(swprintf_s(path,MAX_PATH,L"%ls\\etc\\%ls",root,mounts?L"fstab":L"nixspan.conf")<0) return 0;
    HANDLE h=lock_path(path,FALSE);
    if(!h) return 0;
    static char bytes[16385];
    static WCHAR data[16385];
    DWORD n=0;
    BY_HANDLE_FILE_INFORMATION info;
    int ok=GetFileInformationByHandle(h,&info) && info.nNumberOfLinks==1 &&
        ReadFile(h,bytes,sizeof bytes,&n,NULL) && n<sizeof bytes && !memchr(bytes,0,n);
    CloseHandle(h);
    if(!ok) return 0;
    bytes[n]=0;
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes,-1,data,ARRAYSIZE(data))) return 0;
    WCHAR *state=NULL;
    int user=0,performance=0,in_performance=0,seen_precreate=0,seen_prewarm=0;
    int seen_worker=0,seen_pool=0;
    for(WCHAR *s=wcstok_s(data,L"\r\n",&state);s;s=wcstok_s(NULL,L"\r\n",&state)){
        s+=wcsspn(s,L" \t");
        if(!*s || *s=='#') continue;
        if(mounts){
            if(!mount_line(s)) return 0;
            continue;
        }
        if(!user && !wcscmp(s,L"[user]")){user=1;in_performance=0;continue;}
        if(!performance && !wcscmp(s,L"[performance]")){performance=in_performance=1;continue;}
        if(in_performance){
            WCHAR *key=s;
            s+=wcscspn(s,L" \t=");
            WCHAR *end=s;
            s+=wcsspn(s,L" \t");
            if(*s++!='=') return 0;
            *end=0;
            s+=wcsspn(s,L" \t");
            size_t len=wcslen(s);
            while(len && (s[len-1]==' ' || s[len-1]=='\t')) s[--len]=0;
            if(!wcscmp(key,L"worker_memory_mib")){
                if(seen_worker || !parse_memory_mib(s,&worker_memory_bytes)) return 0;
                seen_worker=1;
            }else if(!wcscmp(key,L"pool_memory_mib")){
                if(seen_pool || !parse_memory_mib(s,&pool_memory_bytes)) return 0;
                seen_pool=1;
            }else if(!wcscmp(key,L"git_prewarm")){
                /* Accept legacy settings without starting a separate Git pool. */
                if(seen_prewarm || len!=1 || (*s!='0' && *s!='1')) return 0;
                seen_prewarm=1;
            }else if(!wcscmp(key,L"git_precreate")){
                if(seen_precreate || ((len!=1 || *s<'0' || *s>'4') && wcscmp(s,L"native"))) return 0;
                seen_precreate=1;
            }else return 0;
            continue;
        }
        if(!user || home[0] || wcsncmp(s,L"home",4)) return 0;
        s+=4;
        s+=wcsspn(s,L" \t");
        if(*s++!='=') return 0;
        s+=wcsspn(s,L" \t");
        if(*s!='/' || !components(s+1)) return 0;
        WCHAR *token=wcsstr(s,L"%USERNAME%");
        if(token){
            WCHAR username[257];
            DWORD count=ARRAYSIZE(username);
            if(!GetUserNameW(username,&count) || wcschr(username,'/') || !components(username)) return 0;
            *token=0;
            if(swprintf_s(home,ARRAYSIZE(home),L"%ls%ls%ls",s,username,token+10)<0) return 0;
        }else if(wcscpy_s(home,ARRAYSIZE(home),s)) return 0;
        if(wcschr(home,'%')) return 0;
    }
    return 1;
}

const WCHAR *ns_mapping(size_t i,BOOLEAN target)
{
    if(i>=session.count) return NULL;
    return target?session.entry[i].base:session.entry[i].key;
}

const WCHAR *ns_home(void){return home;}

int ns_session(void)
{
    WCHAR root[MAX_PATH],dir[MAX_PATH];
    DWORD n=GetModuleFileNameW(NULL,root,MAX_PATH);
    if(!n || n>=MAX_PATH) return -1;
    WCHAR *leaf=wcsrchr(root,'\\');
    if(!leaf) return -1;
    *leaf=0;
    leaf=wcsrchr(root,'\\');
    if(!leaf || _wcsicmp(leaf,L"\\bin")) return 0;
    *leaf=0;
    if(root[0]>='a' && root[0]<='z') root[0]-=32;
    if(root[0]<'A' || root[0]>'Z' || root[1]!=':' || root[2]!='\\') return -1;
    if(!directory(root) || !append_mount(L"/",root)) return -1;
    const WCHAR *keys[]={L"/bin",L"/usr/bin",L"/tmp"};
    for(size_t i=0;i<ARRAYSIZE(keys);i++){
        if(swprintf_s(dir,MAX_PATH,L"%ls\\%ls",root,i==2?L"tmp":L"bin")<0 ||
           (i!=1 && !directory(dir)) || !append_mount(keys[i],dir)) return -1;
    }
    if(!read_config(root,1) || !read_config(root,0) || !home[0]) return -1;
    int len;
    int index=ns_find(&session,home,0,&len);
    if(home[1] && home[2]=='/' && (home[1]|32)>='a' && (home[1]|32)<='z'){
        if(swprintf_s(dir,MAX_PATH,L"%lc:%ls",home[1]&~32,home+2)<0) return -1;
        WCHAR drive[]={dir[0],':','\\',0};
        if(GetDriveTypeW(drive)!=DRIVE_FIXED) return -1;
    }else if(index<0 || swprintf_s(dir,MAX_PATH,L"%ls\\%ls",session.entry[index].base,
                          home+len+(home[len]=='/'))<0) return -1;
    for(WCHAR *p=dir;*p;p++) if(*p=='/') *p='\\';
    if(!directory(dir) || wcscpy_s(host_home,MAX_PATH,dir)) return -1;
    if(home[2]=='/' && !append_mount(home,dir)) return -1;
    if(!SetEnvironmentVariableW(L"HOME",home)) return -1;
#ifdef NX_POOL_CLIENT
    if(!nx_session_start(root,&nx_endpoint)){
        fputs("nixspan: session daemon unavailable\n",stderr);
        return -1;
    }
#endif
    return 1;
}
