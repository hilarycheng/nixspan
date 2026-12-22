#pragma once
#include "warm.h"

enum { NS_TOOL=0x3254584e, NX_CLAIM=13, NX_HELLO=14, NX_KEY=16 };

typedef struct {
    ULONG server;
    BYTE key[NX_KEY];
    WCHAR pipe[156];
} NxEndpoint;

typedef struct {
    ULONG magic,server,caller,pid;
    HANDLE process,job,section,release;
    BYTE key[NX_KEY];
} NxLease;
_Static_assert(sizeof(NxLease)==64,"lease");

typedef struct {
    LaunchMailbox launch;
    NxEndpoint endpoint;
} NxShellMailbox;

typedef struct {
    NsWarmMailbox warm;
    NxEndpoint endpoint;
    WCHAR tool[65];
    ULONG caller,size;
    BYTE transfer[20480];
    HANDLE permit;
} NxToolMailbox;

static inline int nx_tool_char(WCHAR c)
{
    return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='-' || c=='_';
}

static inline int nx_tool_args(NsBinding *b,const WCHAR *line,const WCHAR *env,const WCHAR *cwd)
{
    ULONG n=0,i=0;
    while(n<NS_BASE && cwd[n]){b->cwd[n]=cwd[n];n++;}
    if(!n || n>=NS_BASE) return 0;
    b->cwd[n]=0;
    n=0;
    while(i<NS_VECTOR && line[i]){
        if(b->argc==NS_ITEMS || line[i++]!='"') return 0;
        b->argc++;
        for(;;){
            ULONG slashes=0;
            while(i<NS_VECTOR && line[i]=='\\'){i++;slashes++;}
            if(i>=NS_VECTOR || !line[i]) return 0;
            WCHAR c=line[i++];
            ULONG keep=c=='"'?slashes/2:slashes;
            if(n>=NS_VECTOR || keep>=NS_VECTOR-n) return 0;
            while(keep){b->text[n++]='\\';keep--;}
            if(c=='"' && !(slashes&1)){b->text[n++]=0;break;}
            b->text[n++]=c;
        }
        if(i>=NS_VECTOR || (line[i] && (line[i++]!=' ' || i>=NS_VECTOR || !line[i]))) return 0;
    }
    b->args=n;
    for(i=0;i<NS_VECTOR;i++){
        b->text[n+i]=env[i];
        if(!env[i] && (!i || !env[i-1])){
            b->env=i+1;
            return ns_valid_vectors(b);
        }
    }
    return 0;
}
