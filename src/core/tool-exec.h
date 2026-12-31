#pragma once
#include "tool.h"
extern NxEndpoint rt_endpoint;
extern NsMounts rt_mounts;
API NtReadFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtWriteFile(HANDLE,HANDLE,PVOID,PVOID,PIO_STATUS_BLOCK,PVOID,ULONG,PLARGE_INTEGER,PULONG);
API NtCancelIoFileEx(HANDLE,PIO_STATUS_BLOCK,PIO_STATUS_BLOCK);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);
API NtUnmapViewOfSection(HANDLE,PVOID);
API NtDelayExecution(BOOLEAN,PLARGE_INTEGER);
API NtSetEvent(HANDLE,PLONG);
int rt_copy_map(NxToolMailbox *,HANDLE,const UNICODE_STRING *);
int rt_copy_spawn(NxToolMailbox *,HANDLE,const int *);
pid_t rt_record_loan(int,const NxLease *);

int rt_exchange(HANDLE pipe,void *bytes,ULONG count,int write)
{
    IO_STATUS_BLOCK io={0};
    NTSTATUS s=write?NtWriteFile(pipe,NULL,NULL,NULL,&io,bytes,count,NULL,NULL):
                     NtReadFile(pipe,NULL,NULL,NULL,&io,bytes,count,NULL,NULL);
    if(s==0x103){
        LARGE_INTEGER timeout={.QuadPart=-40000000LL};
        if(NtWaitForSingleObject(pipe,FALSE,&timeout)){
            IO_STATUS_BLOCK cancel;
            NtCancelIoFileEx(pipe,&io,&cancel);
            timeout.QuadPart=-10000000LL;
            if(NtWaitForSingleObject(pipe,FALSE,&timeout)) _exit(125);
            return 0;
        }
        s=io.Status;
    }
    return !s && io.Information==count;
}

static HANDLE rt_connect(void)
{
    WCHAR *address=rt_endpoint.pipe;
    const WCHAR prefix[]=L"\\Device\\NamedPipe\\nixspan-pool-v2-";
    ULONG pos=0;
    while(prefix[pos]){
        if(address[pos]!=prefix[pos]) return NULL;
        pos++;
    }
    while(pos<156 && address[pos]){
        if(!nx_tool_char(address[pos])) return NULL;
        pos++;
    }
    if(pos>=156) return NULL;
    UNICODE_STRING name;
    RtlInitUnicodeString(&name,address);
    SECURITY_QUALITY_OF_SERVICE qos={sizeof qos,SecurityIdentification,SECURITY_STATIC_TRACKING,TRUE};
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.ObjectName=&name,
        .Attributes=OBJ_CASE_INSENSITIVE,.SecurityQualityOfService=&qos};
    HANDLE h;
    IO_STATUS_BLOCK io;
    for(int i=0;i<50;i++){
        NTSTATUS s=NtOpenFile(&h,GENERIC_READ|FILE_WRITE_DATA|SYNCHRONIZE,&oa,&io,
                               FILE_SHARE_READ|FILE_SHARE_WRITE,0);
        if(!s) return h;
        /* All listening instances can be claimed at the same time. No
           request has been delivered yet, so a busy open is safe to retry. */
        if((ULONG)s!=0xc00000ac && (ULONG)s!=0xc00000ae && (ULONG)s!=0xc00000ab) break;
        LARGE_INTEGER delay={.QuadPart=-20000};
        NtDelayExecution(FALSE,&delay);
    }
    return NULL;
}

static int rt_dispatch(int slot,UNICODE_STRING dos,UNICODE_STRING dir,UNICODE_STRING line,
                       const WCHAR *env,int spawn,const TtyPort *tty,const int *sources)
{
    BYTE req[536]={'N','X','P','1',NX_CLAIM,1};
    ULONG end=dos.Length/2-4,base=end;
    while(base && dos.Buffer[base-1]!='\\') base--;
    if(!base || base>=end || end-base>64 || base+13>=MAX_PATH) return fail(EACCES);
    for(ULONG i=base;i<end;i++){
        if(!nx_tool_char(dos.Buffer[i])) return fail(EACCES);
        req[16+i-base]=(BYTE)dos.Buffer[i];
    }
    req[6]=(BYTE)(end-base);
    HANDLE pipe=rt_connect();
    if(!pipe) return fail(EAGAIN);
    NxLease r={0};
    if(!rt_exchange(pipe,req,sizeof req,1) || !rt_exchange(pipe,&r,sizeof r,0) ||
       r.magic!=NS_TOOL || !r.pid || r.pid>MAXLONG || r.server!=rt_endpoint.server ||
       r.caller!=(ULONG)getpid() || memcmp(r.key,rt_endpoint.key,NX_KEY)){
        NtClose(pipe);
        return fail(EACCES);
    }
    HANDLE self=(HANDLE)(LONG_PTR)-1;
    int result=-1;
    PVOID view=NULL;
    SIZE_T bytes=sizeof(NxToolMailbox);
    struct {UNICODE_STRING path; WCHAR text[MAX_PATH];} image={0};
    PROCESS_BASIC_INFORMATION info;
    if(NtQueryInformationProcess(r.process,ProcessBasicInformation,&info,sizeof info,NULL) ||
       info.UniqueProcessId!=r.pid || (ULONG_PTR)info.Reserved3!=r.server ||
       NtQueryInformationProcess(r.process,(PROCESSINFOCLASS)43,&image,sizeof image,NULL) ||
       image.path.Buffer!=image.text || image.path.Length!=(base+12)*2 ||
       memcmp(image.text,dos.Buffer,base*2) || memcmp(image.text+base,L"nxworker.exe",24) ||
       NtMapViewOfSection(r.section,self,&view,0,0,NULL,&bytes,2,0,PAGE_READWRITE)<0 ||
       bytes<sizeof(NxToolMailbox)) goto done;
    NxToolMailbox *box=view;
    if(box->caller!=r.caller || box->tool[end-base] ||
       memcmp(box->tool,dos.Buffer+base,(end-base)*2) || !nx_tool_args(&box->warm.binding,line.Buffer,env,dir.Buffer)) goto done;
    box->endpoint=rt_endpoint;
    box->warm.launch.mounts=rt_mounts;
    box->warm.launch.offer=(LaunchOffer){.magic=NS_LAUNCH,.parent=r.caller,.child=r.pid};
    if(sources){
        if(!rt_copy_spawn(box,r.process,sources)) goto done;
    }else if(!spawn){
        UNICODE_STRING data;
        if(rt_begin_transfer(&data,0,"")<0) goto done;
        int copied=rt_copy_map(box,r.process,&data);
        rt_end_transfer();
        if(!copied) goto done;
    }else if(tty){
        UNICODE_STRING data={sizeof *tty,sizeof *tty,(PWSTR)tty};
        if(!rt_copy_map(box,r.process,&data)) goto done;
    }
    BYTE ack=1;
    if(!rt_exchange(pipe,&ack,1,1)) goto done;
    if(NtSetEvent(r.release,NULL)) goto done;
    result=rt_record_loan(slot,&r);
done:
    if(view) NtUnmapViewOfSection(self,view);
    NtClose(pipe);
    NtClose(r.section);
    NtClose(r.release);
    if(result<0){NtClose(r.job);NtClose(r.process);return fail(EACCES);}
    return result;
}
