#include "internal.h"
#include "core/tool.h"
#include <stdint.h>
#include <string.h>
#include <intrin.h>
#include "core/tool-loader.h"
API NtSetEvent(HANDLE,PLONG);
API NtOpenSection(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES);
API NtMapViewOfSection(HANDLE,HANDLE,PVOID *,ULONG_PTR,SIZE_T,PLARGE_INTEGER,PSIZE_T,ULONG,ULONG,ULONG);
API NtUnmapViewOfSection(HANDLE,PVOID);
extern uintptr_t __security_cookie;

static int dispatch(void)
{
    /* The launcher and Native exec use the NT ShellInfo field, independently
       of argv[0]. Only the two installed interpreters can use this path. */
    typedef struct { BYTE prefix[0xd0]; UNICODE_STRING shell,data; } Params;
    _Static_assert(offsetof(Params,data)==0xe0,"x64 process parameters");
    Params *params=(Params *)NtCurrentTeb()->ProcessEnvironmentBlock->ProcessParameters;
    if(params->shell.Length){
        UNICODE_STRING s=params->shell;
        if(!s.Buffer || s.Length!=8 || s.MaximumLength<s.Length ||
           (memcmp(s.Buffer,L"fish",8) && memcmp(s.Buffer,L"bash",8))) return 125;
        NxImagePath path;
        ULONG n=nx_image_path(&path);
        if(n<21 || n>=MAX_PATH || memcmp(path.text+n-13,L"\\nxworker.exe",26)) return 125;
        ULONG start=n-12;
        memcpy(path.text+start,s.Buffer,8);
        memcpy(path.text+start+4,L".exe",10);
        return nx_invoke_pair(&path,start+4);
    }
    if(params->data.Length!=sizeof(LaunchTicket) || !params->data.Buffer) return 125;
    LaunchTicket ticket=*(const LaunchTicket *)params->data.Buffer;
    if(ticket.magic!=NS_TOOL || ticket.parent!=(ULONG)getppid() || !ticket.name[0] || ticket.name[NS_NAME-1]) return 125;
    UNICODE_STRING name;
    RtlInitUnicodeString(&name,ticket.name);
    OBJECT_ATTRIBUTES oa={.Length=sizeof oa,.ObjectName=&name};
    HANDLE section;
    if(NtOpenSection(&section,SECTION_MAP_READ,&oa)<0) return 125;
    HANDLE self=(HANDLE)(LONG_PTR)-1;
    SIZE_T bytes=sizeof(NxToolMailbox);
    PVOID view=NULL;
    NTSTATUS status=NtMapViewOfSection(section,self,&view,0,0,NULL,&bytes,2,0,PAGE_READONLY);
    if(status || bytes<sizeof(NxToolMailbox)) return 125;
    const volatile NxToolMailbox *box=view;
    HANDLE permit=box->permit;
    PVOID sealed=NULL;
    bytes=65*sizeof(WCHAR);
    if(!permit || NtMapViewOfSection(permit,self,&sealed,0,0,NULL,&bytes,2,0,PAGE_READONLY) ||
       bytes<65*sizeof(WCHAR)) return 125;
    NtClose(permit);
    WarmGate g=box->warm.launch.gate;
    if(g.magic!=NS_SHARED_GATE || g.parent!=ticket.parent || g.child!=(ULONG)getpid() ||
       !g.ready || !g.release || g.ready==g.release || NtSetEvent(g.ready,NULL) ||
       NtWaitForSingleObject(g.release,FALSE,NULL)) return 125;
    NtClose(g.ready);
    NtClose(g.release);
    NxImagePath path;
    ULONG end=nx_image_path(&path);
    while(end && path.text[end-1]!='\\') end--;
    if(end<8 || end+65+8>MAX_PATH) return 125;
    ULONG i=0;
    for(;i<65;i++){
        WCHAR c=((const volatile WCHAR *)sealed)[i];
        if(!c) break;
        if(!nx_tool_char(c)) return 125;
        path.text[end+i]=c;
    }
    if(!i || i>=65 || NtUnmapViewOfSection(self,sealed)<0 || NtUnmapViewOfSection(self,view)<0) return 125;
    for(ULONG j=0;j<8;j++) path.text[end+i+j]=L".nx.dll"[j];
    return nx_invoke(path.text,section);
}

int main(int argc,char **argv)
{
    (void)argc;
    (void)argv;
    return 125;
}

void __stdcall worker_entry(void *unused)
{
    (void)unused;
    if(!__security_cookie || __security_cookie==0x00002B992DDFA232ULL)
        __fastfail(FAST_FAIL_GS_COOKIE_INIT);
    _exit(dispatch());
}
