#include "internal.h"

API RtlUnicodeToUTF8N(char *,ULONG,PULONG,PCWSTR,ULONG);
API RtlUTF8ToUnicodeN(PWSTR,ULONG,PULONG,const char *,ULONG);

enum { MAX_ARGS=1024, LINE_CAP=32767 };
static char *args[MAX_ARGS+1];
static char storage[LINE_CAP*3+1];
static WCHAR word[LINE_CAP+1];

int rt_arguments(char ***result)
{
    UNICODE_STRING line=NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters->CommandLine;
    const WCHAR *s=line.Buffer;
    ULONG end=line.Length/2,i=0,offset=0;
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
        ULONG bytes=0;
        if(offset>=sizeof storage || (n && RtlUnicodeToUTF8N(storage+offset,
           (ULONG)sizeof storage-offset-1,&bytes,word,n*2)!=0)) return fail(EILSEQ);
        args[count++]=storage+offset;
        offset+=bytes;
        storage[offset++]=0;
    }
    args[count]=NULL;
    *result=args;
    return count;
}
