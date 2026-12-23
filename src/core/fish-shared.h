#pragma once

struct PromptResult {
    int pid;
    DWORD code,size;
    char text[4096];
};

HANDLE shared_fish_connect(const WCHAR *);
BOOL shared_transfer(HANDLE,BYTE *,DWORD,BOOL,DWORD);

static Launch *shared_prompt(size_t query,const WCHAR *cwd,const WCHAR *ceiling,
                             const ULONG kind[3],const HANDLE handles[3],int *pid,BOOL trace)
{
    NsMount root;
    HANDLE marker=NULL,repo=NULL;
    if(query>=ARRAYSIZE(prompt_args) ||
       !prompt_repository(cwd,ceiling,&root,&marker,&repo)) return NULL;
    size_t bytes=wcsnlen(cwd,MAX_PATH)*sizeof(WCHAR);
    BYTE request[536]={'N','X','P','1',(BYTE)query,1};
    BYTE reply[4112]={0},ack=1;
    HANDLE port=NULL;
    Launch *child=NULL;
    ULONG server=0;
    BOOL sent=FALSE;
    if(bytes<8 || bytes>518) goto done;
    request[6]=(BYTE)bytes;
    request[7]=(BYTE)(bytes>>8);
    memcpy(request+16,cwd,bytes);
    port=shared_fish_connect(session.entry[0].base);
    if(!port || !GetNamedPipeServerProcessId(port,&server) || !server || server!=nx_endpoint.server ||
       server>INT_MAX || server==GetCurrentProcessId()) goto done;
    child=calloc(1,sizeof *child);
    if(!child || !(child->result=calloc(1,sizeof *child->result))) goto done;
    struct PromptResult *r=child->result;
    r->code=125;
    r->pid=*pid=(int)server;
    sent=TRUE;
    if(!shared_transfer(port,request,sizeof request,TRUE,500) ||
       !shared_transfer(port,reply,sizeof reply,FALSE,6000) ||
       memcmp(reply,"NXP1",4) || reply[5]!=1) goto done;
    size_t size=(size_t)reply[6]+((size_t)reply[7]<<8);
    if(size>sizeof r->text || size>sizeof reply-16) goto done;
    for(size_t i=8;i<16;i++) if(reply[i]) goto done;
    for(size_t i=16+size;i<sizeof reply;i++) if(reply[i]) goto done;
    if(!shared_transfer(port,&ack,1,TRUE,500)) goto done;
    if(size){
        for(size_t i=16;i<16+size;i++){
            BYTE c=reply[i];
            if((c<32 && c!='\n' && c!='\t') || c==127) goto done;
        }
        if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(const char *)reply+16,(int)size,NULL,0) ||
           (kind[1]!=NS_WRITER && kind[1]!=10) || GetFileType(handles[1])!=FILE_TYPE_PIPE ||
           !DuplicateHandle(GetCurrentProcess(),handles[1],GetCurrentProcess(),&child->streams[1],
                            0,FALSE,DUPLICATE_SAME_ACCESS)) goto done;
        memcpy(r->text,reply+16,size);
        r->size=(DWORD)size;
    }
    r->code=reply[4];
done:
    if(port) CloseHandle(port);
    CloseHandle(marker);
    CloseHandle(repo);
    if(!sent){
        ns_release(child);
        return NULL;
    }
    if(trace) fprintf(stderr,"shared-reply %zu %lu %lu\n",query,server,child->result->code);
    return child;
}
