static SRWLOCK clients_lock=SRWLOCK_INIT;
static struct { HANDLE process,image,module; DWORD pid; } leases[64];
static BYTE session_key[NX_KEY];

static void sweep(BOOL all)
{
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        if(!leases[i].process || (!all && WaitForSingleObject(leases[i].process,0)!=WAIT_OBJECT_0)) continue;
        CloseHandle(leases[i].process);
        CloseHandle(leases[i].image);
        CloseHandle(leases[i].module);
        leases[i].process=NULL;
    }
}

ULONG pool_outstanding(void)
{
    ULONG count=0;
    AcquireSRWLockExclusive(&clients_lock);
    sweep(FALSE);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++) if(leases[i].process) count++;
    ReleaseSRWLockExclusive(&clients_lock);
    return count;
}

HANDLE shared_active(DWORD pid)
{
    HANDLE h=NULL;
    AcquireSRWLockShared(&clients_lock);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        if(leases[i].process && leases[i].pid==pid && WaitForSingleObject(leases[i].process,0)==WAIT_TIMEOUT){
            DuplicateHandle(GetCurrentProcess(),leases[i].process,GetCurrentProcess(),&h,0,FALSE,DUPLICATE_SAME_ACCESS);
            break;
        }
    }
    ReleaseSRWLockShared(&clients_lock);
    return h;
}

static BOOL pin_tool(const WCHAR *name,HANDLE *image,HANDLE *module)
{
    WCHAR path[MAX_PATH];
    size_t n=wcsnlen(name,65);
    if(!n || n>=65) return FALSE;
    for(size_t i=0;i<n;i++) if(!nx_tool_char(name[i])) return FALSE;
    if(swprintf_s(path,MAX_PATH,L"%ls\\bin\\%ls.exe",session.entry[0].base,name)<0) return FALSE;
    HANDLE exe=lock_path(path,FALSE),lib=NULL;
    BOOL ok=FALSE;
    if(!exe || !verified_pe(exe,IMAGE_SUBSYSTEM_NATIVE,FALSE) ||
       swprintf_s(path,MAX_PATH,L"%ls\\bin\\%ls.nx.dll",session.entry[0].base,name)<0) goto done;
    lib=lock_path(path,FALSE);
    BY_HANDLE_FILE_INFORMATION info;
    IMAGE_DOS_HEADER mz;
    IMAGE_NT_HEADERS64 pe;
    DWORD got;
    if(!lib || !GetFileInformationByHandle(lib,&info) || info.nNumberOfLinks!=1 ||
       !ReadFile(lib,&mz,sizeof mz,&got,NULL) || got!=sizeof mz || mz.e_magic!=IMAGE_DOS_SIGNATURE ||
       mz.e_lfanew<(LONG)sizeof mz || mz.e_lfanew>1024*1024 ||
       SetFilePointer(lib,mz.e_lfanew,NULL,FILE_BEGIN)==INVALID_SET_FILE_POINTER ||
       !ReadFile(lib,&pe,sizeof pe,&got,NULL) || got!=sizeof pe ||
       pe.Signature!=IMAGE_NT_SIGNATURE || pe.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
       !(pe.FileHeader.Characteristics&IMAGE_FILE_DLL) ||
       pe.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
       pe.OptionalHeader.Subsystem!=IMAGE_SUBSYSTEM_NATIVE || pe.OptionalHeader.AddressOfEntryPoint) goto done;
    BYTE tag[40],digest[32];
    LARGE_INTEGER back={.QuadPart=-40},size;
    if(!SetFilePointerEx(exe,back,NULL,FILE_END) || !ReadFile(exe,tag,sizeof tag,&got,NULL) ||
       got!=sizeof tag || memcmp(tag,"NXTOOL01",8) || !GetFileSizeEx(lib,&size) ||
       size.QuadPart<=0 || size.QuadPart>64*1024*1024) goto done;
    HANDLE section=CreateFileMappingW(lib,NULL,PAGE_READONLY,0,0,NULL);
    if(!section) goto done;
    BYTE *view=MapViewOfFile(section,FILE_MAP_READ,0,0,0);
    CloseHandle(section);
    if(!view) goto done;
    ok=BCryptHash(BCRYPT_SHA256_ALG_HANDLE,NULL,0,view,size.LowPart,digest,sizeof digest)==0 &&
       !memcmp(tag+8,digest,sizeof digest);
    UnmapViewOfFile(view);
done:
    if(ok){*image=exe;*module=lib;}
    else{
        if(exe) CloseHandle(exe);
        if(lib) CloseHandle(lib);
    }
    return ok;
}

BOOL pool_alive(const Launch *);
HANDLE shared_client(HANDLE);
BOOL shared_transfer(HANDLE,BYTE *,DWORD,BOOL,DWORD);
BOOL pool_hello(BYTE *key)
{
    memcpy(key,session_key,sizeof session_key);
    return TRUE;
}

BOOL pool_lease(Launch *c,HANDLE pipe,const WCHAR *name)
{
    if(!pool_alive(c) || !shared_connected(pipe)) return FALSE;
    HANDLE peer=shared_client(pipe);
    if(!peer) return FALSE;
    HANDLE self=GetCurrentProcess(),exe=NULL,lib=NULL;
    NxLease ticket={.magic=NS_TOOL,.server=GetCurrentProcessId(),.caller=GetProcessId(peer),.pid=c->pi.dwProcessId};
    memcpy(ticket.key,session_key,sizeof ticket.key);
    BOOL ok=FALSE;
    if(!ticket.caller || !pin_tool(name,&exe,&lib)) goto done;
    AcquireSRWLockExclusive(&clients_lock);
    sweep(FALSE);
    for(unsigned i=0;i<ARRAYSIZE(leases);i++){
        if(leases[i].process) continue;
        if(DuplicateHandle(self,c->pi.hProcess,self,&leases[i].process,
            PROCESS_DUP_HANDLE|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,0)){
            leases[i].pid=ticket.pid;
            leases[i].image=exe;
            leases[i].module=lib;
            exe=lib=NULL;
        }
        break;
    }
    ReleaseSRWLockExclusive(&clients_lock);
    if(exe) goto done;
    NxToolMailbox *box=(NxToolMailbox *)c->box;
    box->caller=ticket.caller;
    if(wcscpy_s(c->permit,65,name) || wcscpy_s(box->tool,65,name)) goto done;
    BYTE ack=0;
    if(!DuplicateHandle(self,c->job,peer,&ticket.job,JOB_OBJECT_QUERY|JOB_OBJECT_TERMINATE,FALSE,0) ||
       !DuplicateHandle(self,c->pi.hProcess,peer,&ticket.process,
           PROCESS_DUP_HANDLE|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,0) ||
       !DuplicateHandle(self,c->section,peer,&ticket.section,SECTION_MAP_READ|SECTION_MAP_WRITE,FALSE,0) ||
       !DuplicateHandle(self,c->release,peer,&ticket.release,EVENT_MODIFY_STATE,FALSE,0) ||
       !shared_transfer(pipe,(BYTE *)&ticket,sizeof ticket,TRUE,1000) ||
       !shared_transfer(pipe,&ack,1,FALSE,1000) || ack!=1) goto done;
    ok=TRUE;
    CloseHandle(c->pi.hProcess);
    c->pi.hProcess=NULL;
done:
    if(!ok) TerminateJobObject(c->job,125);
    if(exe) CloseHandle(exe);
    if(lib) CloseHandle(lib);
    CloseHandle(peer);
    return ok;
}
