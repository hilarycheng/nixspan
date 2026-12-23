#pragma once

/* The mounted SDK resolves an explicit image before calling CreateProcess.
   Never delegate executable selection to Windows PATH or the current directory. */
int ns_console_image(HANDLE file)
{
    return session.count && verified_pe(file,IMAGE_SUBSYSTEM_WINDOWS_CUI,FALSE);
}

static BOOL console_name(const WCHAR *path)
{
    WCHAR full[MAX_PATH];
    if(!session.count || !path || !path[0] || path[1]!=':' || path[2]!='\\' ||
       wcspbrk(path+2,L":/") || !ns_exe_suffix(path,(ULONG)wcslen(path))) return FALSE;
    DWORD n=GetFullPathNameW(path,MAX_PATH,full,NULL);
    return n && n<MAX_PATH && !_wcsicmp(path,full);
}

static BOOL copy_text(WCHAR **out,WCHAR *end,const WCHAR *s,size_t n)
{
    if(n>(size_t)(end-*out)) return FALSE;
    wmemcpy(*out,s,n);
    *out+=n;
    return TRUE;
}

/* Map a Unix drive or installation path, retaining the quoted operand. */
static BOOL console_prefix(const WCHAR **src,WCHAR **out,WCHAR *end)
{
    const WCHAR *s=*src;
    if(*s!='/') return TRUE;
    WCHAR drive=s[1]|32;
    if(drive>='a' && drive<='z' && s[2]=='/'){
        WCHAR prefix[]={drive-32,':'};
        *src+=2;
        return copy_text(out,end,prefix,2);
    }
    const WCHAR *keys[]={L"/tmp",L"/home",L"/bin",L"/usr",L"/etc",L"/var"};
    for(unsigned i=0;i<ARRAYSIZE(keys);i++){
        size_t n=wcslen(keys[i]);
        if(!wcsncmp(s,keys[i],n) && (!s[n] || wcschr(L"/\":",s[n]))){
            const WCHAR *root=session.entry[0].base;
            return copy_text(out,end,root,wcslen(root));
        }
    }
    return TRUE;
}

static WCHAR *console_environment(const WCHAR *env)
{
    WCHAR *block=calloc(CLIENT_UNITS,sizeof(WCHAR));
    if(!block) return NULL;
    WCHAR *out=block,*end=block+CLIENT_UNITS-2;
    BOOL system=FALSE;
    while(*env){
        const WCHAR *eq=wcschr(env,'=');
        if(!eq || eq==env) goto fail;
        BOOL path=!_wcsnicmp(env,L"PATH=",5);
        BOOL convert=path || !_wcsnicmp(env,L"HOME=",5) || !_wcsnicmp(env,L"TMPDIR=",7) ||
            !_wcsnicmp(env,L"PWD=",4) || (eq-env>=5 && !_wcsnicmp(eq-5,L"_HOME",5));
        if(!_wcsnicmp(env,L"SystemRoot=",11)) system=TRUE;
        if(!copy_text(&out,end,env,eq-env+1)) goto fail;
        env=eq+1;
        do{
            if(convert && !console_prefix(&env,&out,end)) goto fail;
            while(*env && !(path && *env==':')){
                if(out==end) goto fail;
                *out++=convert && *env=='/'?'\\':*env;
                env++;
            }
            if(out==end) goto fail;
            *out++=*env?';':0;
        }while(*env++);
    }
    if(!system){
        WCHAR root[MAX_PATH];
        DWORD n=GetWindowsDirectoryW(root,MAX_PATH);
        if(!n || n>=MAX_PATH || !copy_text(&out,end,L"SystemRoot=",11) ||
           !copy_text(&out,end,root,n+1)) goto fail;
    }
    return block;
fail:
    free(block);
    return NULL;
}

/* Both SDK argument packers quote every word, including empty strings.
   Preserve escapes, URLs and literal option text. Java properties can carry
   paths after '='. The executable is supplied separately. */
static WCHAR *console_arguments(const WCHAR *line,BOOL java)
{
    WCHAR *buf=calloc(CLIENT_UNITS,sizeof(WCHAR));
    if(!buf) return NULL;
    WCHAR *out=buf,*end=buf+CLIENT_UNITS-1;
    BOOL quoted=FALSE,property=FALSE;
    unsigned slashes=0;
    while(*line){
        WCHAR ch=*line++;
        if(out==end) goto fail;
        *out++=ch;
        if(ch=='"' && !(slashes&1)){
            quoted=!quoted;
            property=quoted && java && !wcsncmp(line,L"-D",2);
            if(quoted && !console_prefix(&line,&out,end)) goto fail;
        }else if(ch=='=' && property){
            if(!console_prefix(&line,&out,end)) goto fail;
            property=FALSE;
        }
        slashes=ch=='\\'?slashes+1:0;
    }
    if(!quoted) return buf;
fail:
    free(buf);
    return NULL;
}
