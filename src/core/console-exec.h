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

/* The editor has a Win32 runtime. Give both shells the same portable
   configuration and only the installed helpers and system commands. */
static WCHAR *editor_environment(const WCHAR *ports)
{
    WCHAR system[MAX_PATH],windows[MAX_PATH];
    UINT n=GetSystemDirectoryW(system,MAX_PATH),m=GetWindowsDirectoryW(windows,MAX_PATH);
    if(!n || n>=MAX_PATH || !m || m>=MAX_PATH || !host_home[0] || wcschr(ports,';')) return NULL;
    WCHAR *block=calloc(CLIENT_UNITS,sizeof(WCHAR));
    if(!block) return NULL;
    const WCHAR *root=session.entry[0].base;
    int size=swprintf_s(block,CLIENT_UNITS-1,
        L"COMSPEC=%ls\\cmd.exe%lcHOME=%ls%lcLANG=C.UTF-8%lcPATH=%ls;%ls%lc"
        L"SystemRoot=%ls%lcTEMP=%ls\\tmp%lcTERM=xterm-256color%lcTMP=%ls\\tmp%lc"
        L"USERPROFILE=%ls%lcXDG_CACHE_HOME=%ls\\.cache%lcXDG_CONFIG_HOME=%ls\\.config%lc"
        L"XDG_DATA_HOME=%ls\\.local\\share%lcXDG_STATE_HOME=%ls\\.local\\state",
        system,0,host_home,0,0,system,ports,0,windows,0,root,0,0,root,0,
        host_home,0,host_home,0,host_home,0,host_home,0,host_home);
    if(size>0) return block;
    free(block);
    return NULL;
}

/* Only installed tools use the terminal formatter's packaged data.
   The command line and the user's environment cannot select helpers. */
static const WCHAR *roff_tool(const WCHAR *path,const WCHAR *leaf)
{
    static const WCHAR *const names[]={L"groff",L"troff",L"grotty",L"tbl",L"preconv",L"eqn",L"pic",L"soelim"};
    WCHAR installed[MAX_PATH];
    if(!session.count) return NULL;
    for(unsigned i=0;i<ARRAYSIZE(names);i++)
        if(!_wcsnicmp(leaf+1,names[i],wcslen(names[i])) &&
           console_path(installed,session.entry[0].base,names[i]) && !_wcsicmp(installed,path))
            return names[i];
    return NULL;
}

static WCHAR *roff_environment(const WCHAR *ports)
{
    WCHAR windows[MAX_PATH];
    UINT n=GetWindowsDirectoryW(windows,MAX_PATH);
    if(!n || n>=MAX_PATH || wcschr(ports,';')) return NULL;
    WCHAR *block=calloc(CLIENT_UNITS,sizeof(WCHAR));
    if(!block) return NULL;
    const WCHAR *root=session.entry[0].base;
    int size=swprintf_s(block,CLIENT_UNITS-1,
        L"GROFF_BIN_PATH=%ls%lcGROFF_FONT_PATH=%ls\\usr\\share\\groff\\font%lc"
        L"GROFF_TMAC_PATH=%ls\\usr\\share\\groff\\tmac%lcGROFF_TYPESETTER=utf8%lc"
        L"LANG=C.UTF-8%lcPATH=%ls%lcSystemRoot=%ls%lcTEMP=%ls\\tmp%lcTMP=%ls\\tmp",
        ports,0,root,0,root,0,0,0,ports,0,windows,0,root,0,root);
    if(size>0) return block;
    free(block);
    return NULL;
}

/* A quoted editor operand can name an existing session mount. Choose
   the longest component match, including an exact directory argument.
   The mount parser has already rejected quotes in the Windows base. */
static BOOL editor_prefix(const WCHAR **src,WCHAR **out,WCHAR *end)
{
    const WCHAR *s=*src;
    if(*s!='/') return TRUE;
    const NsMount *best=NULL;
    size_t matched=0;
    for(ULONG i=1;i<session.count;i++){
        const NsMount *m=&session.entry[i];
        size_t n=wcslen(m->key);
        if(n>matched && !wcsncmp(m->key,s,n) && (ns_slash(s[n]) || s[n]=='"')){
            best=m;
            matched=n;
        }
    }
    if(!best) return console_prefix(src,out,end);
    /* Avoid Win32 aliases and ambiguous components that can change the
       selected mount after the prefix was matched. Allow a final slash. */
    const WCHAR *tail=s+matched;
    while(*tail=='/'){
        ++tail;
        size_t n=wcscspn(tail,L"/\"\\:");
        if((!n && tail[n]!='"') || (n && (tail[n-1]=='.' || tail[n-1]==' ')) ||
           tail[n]=='\\' || tail[n]==':') return FALSE;
        tail+=n;
    }
    if(*tail!='"') return FALSE;
    *src=s+matched;
    return copy_text(out,end,best->base,wcslen(best->base));
}

static BOOL editor_literal(const WCHAR *arg)
{
    static const WCHAR *const names[]={L"-c",L"--cmd",L"-T",L"-t",L"--servername",
        L"--remote-expr",L"--remote-send",L"--server",L"--listen"};
    for(unsigned i=0;i<ARRAYSIZE(names);i++){
        size_t n=wcslen(names[i]);
        if(!wcsncmp(arg,names[i],n) && arg[n]=='"') return TRUE;
    }
    return FALSE;
}

/* Both SDK argument packers quote every word, including empty strings.
   Preserve escapes, URLs and literal option text. Java properties can carry
   paths after '='. The executable is supplied separately. */
static WCHAR *console_arguments(const WCHAR *line,BOOL java,BOOL editor)
{
    WCHAR *buf=calloc(CLIENT_UNITS,sizeof(WCHAR));
    if(!buf) return NULL;
    WCHAR *out=buf,*end=buf+CLIENT_UNITS-1;
    BOOL quoted=FALSE,property=FALSE,options=TRUE,literal=FALSE;
    unsigned slashes=0;
    while(*line){
        WCHAR ch=*line++;
        if(out==end) goto fail;
        *out++=ch;
        if(ch=='"' && !(slashes&1)){
            quoted=!quoted;
            property=quoted && java && !wcsncmp(line,L"-D",2);
            if(quoted && editor){
                if(literal) literal=FALSE;
                else if(options && !wcsncmp(line,L"--\"",3)) options=FALSE;
                else if(options && *line=='-') literal=editor_literal(line);
                else if(!editor_prefix(&line,&out,end)) goto fail;
            }else if(quoted && !console_prefix(&line,&out,end)) goto fail;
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
