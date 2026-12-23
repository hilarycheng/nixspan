#pragma once
enum { NS_MOUNTS=16, NS_DRIVE_FIRST=NS_MOUNTS+1, NS_ANCHORS=NS_DRIVE_FIRST+26, NS_POINT=260, NS_BASE=260 };
typedef struct {
    WCHAR key[NS_POINT],base[NS_BASE];
} NsMount;
typedef struct {
    ULONG count;
    NsMount entry[NS_MOUNTS];
} NsMounts;

static inline int ns_slash(WCHAR c){return c=='/' || c=='\\';}

static inline int ns_match(const WCHAR *s,const WCHAR *key)
{
    int i=0;
    while(key[i]){
        if(key[i]!=s[i] && !(ns_slash(key[i]) && ns_slash(s[i]))) return 0;
        i++;
    }
    return !s[i] || ns_slash(s[i]) || (i==1 && ns_slash(key[0]))?i:0;
}

static inline int ns_find(const NsMounts *table,const WCHAR *s,int physical,int *length)
{
    int best=-1;
    *length=0;
    for(ULONG j=0;j<table->count;j++){
        const NsMount *m=&table->entry[j];
        int n=ns_match(s,physical?m->base:m->key);
        if(n>*length){best=(int)j;*length=n;}
    }
    return best;
}
