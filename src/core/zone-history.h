#pragma once
#include "nt-process.h"
NTSYSAPI NTSTATUS NTAPI NtOpenKey(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES);
NTSYSAPI NTSTATUS NTAPI NtQueryValueKey(HANDLE,PUNICODE_STRING,int,PVOID,ULONG,PULONG);

static int ns_zone_value(HANDLE key,WCHAR *name,ULONG type,void *out,ULONG len)
{
    struct { ULONG title,type,len; BYTE bytes[44]; } v;
    UNICODE_STRING n;
    ULONG count;
    RtlInitUnicodeString(&n,name);
    if(NtQueryValueKey(key,&n,2,&v,sizeof v,&count)!=0 || count!=12+len ||
       v.type!=type || v.len!=len || len>sizeof v.bytes) return 0;
    for(ULONG i=0;i<len;i++) ((BYTE *)out)[i]=v.bytes[i];
    return 1;
}

int ns_zone_history(const WCHAR *id,int year,void *data)
{
    WCHAR path[256]=L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones\\";
    const WCHAR tail[]=L"\\Dynamic DST";
    size_t n=0,i=0;
    while(path[n]) n++;
    while(i<128 && id[i]){
        if(id[i]=='\\' || id[i]=='/') return 0;
        path[n++]=id[i++];
    }
    if(!i || i==128 || year<1601 || year>9999) return 0;
    for(i=0;i<sizeof tail/sizeof *tail;i++) path[n++]=tail[i];
    UNICODE_STRING name;
    RtlInitUnicodeString(&name,path);
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa,&name,OBJ_CASE_INSENSITIVE,NULL,NULL);
    HANDLE h;
    if(NtOpenKey(&h,KEY_QUERY_VALUE,&oa)!=0) return 0;
    DWORD first=0,last=0;
    int ok=ns_zone_value(h,L"FirstEntry",REG_DWORD,&first,4) &&
           ns_zone_value(h,L"LastEntry",REG_DWORD,&last,4) &&
           first>=1601 && last>=first && last<=9999;
    if(ok){
        if((DWORD)year<first) year=(int)first;
        if((DWORD)year>last) year=(int)last;
        WCHAR label[5]={0};
        for(int k=3;k>=0;k--){label[k]=(WCHAR)('0'+year%10);year/=10;}
        ok=ns_zone_value(h,label,REG_BINARY,data,44);
    }
    NtClose(h);
    return ok;
}
