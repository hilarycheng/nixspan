#pragma once
#include "../launch.h"

enum { NS_LATE=0x3144534e, NS_VECTOR=32767, NS_ITEMS=1024, NS_FDS=32 };

typedef struct {
    ULONG kind;
    HANDLE handle;
} NsFd;

typedef struct {
    ULONG argc,args,env;
    WCHAR cwd[NS_BASE];
    NsFd extra[NS_FDS-3];
    WCHAR text[2*NS_VECTOR];
} NsBinding;

typedef struct {
    LaunchMailbox launch;
    NsBinding binding;
} NsWarmMailbox;

static inline int ns_utf16(const WCHAR *s,size_t length)
{
    for(size_t i=0;i<length;i++){
        if(IS_HIGH_SURROGATE(s[i])){
            if(++i==length || !IS_LOW_SURROGATE(s[i])) return 0;
        }else if(IS_LOW_SURROGATE(s[i])) return 0;
    }
    return 1;
}

static inline int ns_valid_cwd(const WCHAR *s,const NsMounts *mounts)
{
    if(s[0]<'A' || s[0]>'Z' || s[1]!=':' || s[2]!='\\' || !s[3]) return 0;
    for(size_t i=3;i<NS_BASE;i++){
        WCHAR c=s[i];
        if(!c || c=='\\'){
            if(s[i-1]=='\\' || s[i-1]=='.' || s[i-1]==' ') return 0;
            if(!c){
                int n;
                return ns_utf16(s,i) && ns_find(mounts,s,1,&n)>=0;
            }
        }else if(c<32 || c==':' || c=='/' || c=='*' || c=='?' ||
                 c=='"' || c=='<' || c=='>' || c=='|') return 0;
    }
    return 0;
}

static inline int ns_valid_vectors(const NsBinding *b)
{
    if(!b->argc || b->argc>NS_ITEMS || !b->args || b->args>NS_VECTOR ||
       !b->env || b->env>NS_VECTOR || b->text[b->args-1]) return 0;
    if(!ns_utf16(b->text,b->args+b->env)) return 0;
    ULONG count=0;
    for(ULONG i=0;i<b->args;i++) if(!b->text[i]) count++;
    if(count!=b->argc) return 0;
    const WCHAR *env=b->text+b->args;
    ULONG pos=0;
    count=0;
    while(pos<b->env-1){
        if(++count>NS_ITEMS || env[pos]=='=') return 0;
        ULONG start=pos;
        while(pos<b->env && env[pos] && env[pos]!='=') pos++;
        if(pos>=b->env || env[pos]!='=') return 0;
        ULONG len=pos-start+1;
        for(ULONG prev=0;prev<start;){
            ULONG j=0;
            while(j<len && env[prev+j]==env[start+j]) j++;
            if(j==len) return 0;
            while(prev<start && env[prev]) prev++;
            prev++;
        }
        while(pos<b->env && env[pos]) pos++;
        pos++;
    }
    return pos==b->env-1 && !env[pos];
}

static inline BOOL ns_pack_vector(WCHAR *dst,const WCHAR *const items[],ULONG *units,ULONG *count,BOOL env)
{
    ULONG pos=0,n=0;
    if(!items) return FALSE;
    for(;items[n];n++){
        if(n==NS_ITEMS || pos>=NS_VECTOR) return FALSE;
        size_t len=wcsnlen(items[n],NS_VECTOR-pos);
        if(len>=NS_VECTOR-pos) return FALSE;
        memcpy(dst+pos,items[n],(len+1)*sizeof(WCHAR));
        pos+=(ULONG)len+1;
    }
    if(env){
        if(pos==NS_VECTOR) return FALSE;
        dst[pos++]=0;
    }
    *units=pos;
    if(count) *count=n;
    return TRUE;
}
