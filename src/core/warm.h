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

/* Ordinary tools can start at a drive root or outside the session mounts.
   Restricted warm jobs must additionally match an authorised mount. */
static inline int ns_drive_cwd(const WCHAR *s)
{
    if(s[0]<'A' || s[0]>'Z' || s[1]!=':' || s[2]!='\\') return 0;
    if(!s[3]) return 1;
    size_t start=3;
    for(size_t i=3;i<NS_BASE;i++){
        WCHAR c=s[i];
        if(!c || c=='\\'){
            if(i==start || i-start>255 || s[i-1]=='.' || s[i-1]==' ') return 0;
            if(!c) return ns_utf16(s,i);
            start=i+1;
        }else if(c<32 || c==':' || c=='/' || c=='*' || c=='?' ||
                 c=='"' || c=='<' || c=='>' || c=='|') return 0;
    }
    return 0;
}

static inline int ns_valid_cwd(const WCHAR *s,const NsMounts *mounts)
{
    int n;
    return ns_drive_cwd(s) && s[3] && ns_find(mounts,s,1,&n)>=0;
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
    /* Store each key's offset plus one. At most half the slots can fill.
       Compare through '=' on collisions, without rescanning earlier values. */
    enum { SLOTS=2*NS_ITEMS };
    USHORT keys[SLOTS]={0};
    ULONG pos=0;
    count=0;
    while(pos<b->env-1){
        if(++count>NS_ITEMS || env[pos]=='=') return 0;
        ULONG start=pos,hash=2166136261u;
        while(pos<b->env && env[pos] && env[pos]!='=')
            hash=(hash^env[pos++])*16777619u;
        if(pos>=b->env || env[pos]!='=') return 0;
        ULONG len=pos-start+1;
        ULONG slot=hash%SLOTS;
        while(keys[slot]){
            ULONG prev=keys[slot]-1;
            if(!memcmp(env+prev,env+start,len*sizeof(WCHAR))) return 0;
            slot=(slot+1)%SLOTS;
        }
        keys[slot]=(USHORT)(start+1);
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
