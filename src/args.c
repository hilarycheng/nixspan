#include "internal.h"

API RtlUnicodeToUTF8N(char *,ULONG,PULONG,PCWSTR,ULONG);
API RtlUTF8ToUnicodeN(PWSTR,ULONG,PULONG,const char *,ULONG);

enum { MAX_ARGS=1024, LINE_CAP=32767 };
static char *args[MAX_ARGS+1];
static char storage[LINE_CAP*3+1];
static WCHAR word[LINE_CAP+1];

const char *nx_program_name(void)
{
    const char *base=args[0]?args[0]:"";
    for(const char *p=base;*p;p++)
        if(*p=='/' || *p=='\\') base=p+1;
    return base;
}

static int store_argument(int index,const WCHAR *value,ULONG n,ULONG *pos)
{
    ULONG bytes=0;
    if(*pos>=sizeof storage) return fail(E2BIG);
    ULONG room=(ULONG)sizeof storage-*pos-1;
    if(n && RtlUnicodeToUTF8N(storage+*pos,room,&bytes,value,n*2)!=0)
        return fail(EILSEQ);
    if(bytes>room) return fail(E2BIG);
    args[index]=storage+*pos;
    *pos+=bytes;
    storage[(*pos)++]=0;
    return 0;
}

int rt_arguments(char ***result,const WCHAR *bound,ULONG argc)
{
    if(bound){
        ULONG offset=0;
        if(argc>MAX_ARGS) return fail(E2BIG);
        for(ULONG i=0;i<argc;i++){
            ULONG n=0;
            while(bound[n]) n++;
            if(store_argument((int)i,bound,n,&offset)) return -1;
            bound+=n+1;
        }
        args[argc]=NULL;
        *result=args;
        return (int)argc;
    }
    UNICODE_STRING line=NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters->CommandLine;
    const WCHAR *s=line.Buffer;
    if(line.Length>line.MaximumLength || line.Length%sizeof(WCHAR) ||
       (line.Length && !s)) return fail(EINVAL);
    ULONG end=line.Length/2,i=0,offset=0;
    /* Parsing consumes at least one UTF-16 unit per output unit. */
    if(end>LINE_CAP) return fail(E2BIG);
    int count=0;
    while(i<end){
        while(i<end && (s[i]==' ' || s[i]=='\t')) i++;
        if(i==end) break;
        if(count==MAX_ARGS) return fail(E2BIG);
        ULONG n=0;
        int quoted=0;
        while(i<end && (quoted || (s[i]!=' ' && s[i]!='\t'))){
            ULONG slashes=0;
            while(i<end && s[i]=='\\'){slashes++;i++;}
            if(i<end && s[i]=='"'){
                for(ULONG j=0;j<slashes/2;j++) word[n++]='\\';
                i++;
                if(slashes%2) word[n++]='"';
                else if(quoted && i<end && s[i]=='"'){word[n++]='"';i++;}
                else quoted=!quoted;
            }else{
                for(ULONG j=0;j<slashes;j++) word[n++]='\\';
                if(i<end && (quoted || (s[i]!=' ' && s[i]!='\t'))) word[n++]=s[i++];
            }
        }
        if(store_argument(count++,word,n,&offset)) return -1;
    }
    args[count]=NULL;
    *result=args;
    return count;
}

static WCHAR command[LINE_CAP+1],environment[LINE_CAP+1];

static int emit(ULONG *pos,WCHAR c)
{
    if(*pos>=LINE_CAP-1) return fail(E2BIG);
    command[(*pos)++]=c;
    return 0;
}

static int wide(const char *s,WCHAR *dst,ULONG capacity,ULONG *size)
{
    ULONG len=0,bytes=0;
    while(s[len]) if(++len>=LINE_CAP) return fail(E2BIG);
    if(len){
        NTSTATUS result=RtlUTF8ToUnicodeN(dst,capacity*2,&bytes,s,len);
        if(result!=0) return fail(result<0?E2BIG:EILSEQ);
        if(bytes>capacity*2 || bytes%sizeof(WCHAR)) return fail(EILSEQ);
    }
    *size=bytes/2;
    return 0;
}

int rt_pack(char *const argv[],char *const envp[],UNICODE_STRING *line,WCHAR **env)
{
    if(!argv || !argv[0] || !envp) return fail(EINVAL);
    ULONG pos=0;
    for(int i=0;argv[i];i++){
        ULONG n;
        if(i==MAX_ARGS) return fail(E2BIG);
        if(wide(argv[i],word,LINE_CAP,&n)) return -1;
        if((i && emit(&pos,' ')) || emit(&pos,'"')) return -1;
        ULONG slashes=0;
        for(ULONG j=0;j<=n;j++){
            if(j<n && word[j]=='\\'){slashes++;continue;}
            if(j==n || word[j]=='"') slashes*=2;
            if(j<n && word[j]=='"') slashes++;
            if(slashes>LINE_CAP-1-pos) return fail(E2BIG);
            for(ULONG k=0;k<slashes;k++) command[pos++]='\\';
            slashes=0;
            if(j<n && emit(&pos,word[j])) return -1;
        }
        if(emit(&pos,'"')) return -1;
    }
    command[pos]=0;
    RtlInitUnicodeString(line,command);
    pos=0;
    for(int i=0;envp[i];i++){
        if(i==MAX_ARGS || pos>=LINE_CAP-2) return fail(E2BIG);
        ULONG n;
        if(wide(envp[i],environment+pos,LINE_CAP-pos-2,&n)) return -1;
        ULONG key=0;
        while(key<n && environment[pos+key]!='=') key++;
        if(!key || key==n) return fail(EINVAL);
        pos+=n;
        environment[pos++]=0;
    }
    if(!pos) environment[pos++]=0;
    environment[pos]=0;
    *env=environment;
    return 0;
}

long sysconf(int key)
{
    if(key==_SC_CLK_TCK) return 100;
    if(key==_SC_OPEN_MAX) return RT_FDS;
    if(key==_SC_NPROCESSORS_CONF || key==_SC_NPROCESSORS_ONLN){
        SYSTEM_BASIC_INFORMATION info;
        if(NtQuerySystemInformation(SystemBasicInformation,&info,sizeof info,NULL)<0 ||
           !info.NumberOfProcessors) return fail(EIO);
        return (unsigned char)info.NumberOfProcessors;
    }
    if(key==_SC_HOST_NAME_MAX) return HOST_NAME_MAX;
    if(key==_SC_GETPW_R_SIZE_MAX) return 4096;
    if(key==_SC_PAGESIZE) return 4096;
    if(key==_SC_LOGIN_NAME_MAX) return _SC_LOGIN_NAME_MAX;
    if(key!=_SC_ARG_MAX) return fail(EINVAL);
    /* Quoting and the separate environment limit are checked by rt_pack. */
    return LINE_CAP-1;
}
