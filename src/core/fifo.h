#pragma once
/* FIFO payload is volatile. Named objects share the Windows logon session
   namespace. An open marker ties each endpoint to its volume and file ID.
   Reader/writer presence follows kernel handle lifetime, even after a crash. */
API NtCreateMutant(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,BOOLEAN);
API NtReleaseMutant(HANDLE,PLONG);
API NtCreateEvent(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,ULONG,BOOLEAN);
API NtOpenEvent(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES);
API NtCreateSection(PHANDLE,ACCESS_MASK,POBJECT_ATTRIBUTES,PLARGE_INTEGER,ULONG,ULONG,HANDLE);
API NtDelayExecution(BOOLEAN,PLARGE_INTEGER);
void rt_sigpipe(void);

enum { FIFO_CAP=4096 };
typedef struct {
    ULONG head,used,opened[2];
    BYTE data[FIFO_CAP];
} FifoQueue;
typedef struct {
    HANDLE lock,section,end[2];
    FifoQueue *queue;
    WCHAR name[128];
    struct stat info;
    int refs,flags;
} Fifo;
static Fifo *fifos[FDS];

static void fifo_release(Fifo *f)
{
    if(--f->refs) return;
    for(int i=0;i<2;i++) if(f->end[i]) NtClose(f->end[i]);
    if(f->queue) NtUnmapViewOfSection(SELF,f->queue);
    if(f->section) NtClose(f->section);
    if(f->lock) NtClose(f->lock);
    free(f);
}

static int fifo_inherit(Fifo *f,BOOLEAN enable)
{
    if(!f) return 0;
    HANDLE handles[]={f->lock,f->section,f->end[0],f->end[1]};
    for(int i=0;i<4;i++){
        if(!handles[i] || !rt_inherit(handles[i],enable)) continue;
        while(i--) if(handles[i] && rt_inherit(handles[i],FALSE)) _exit(118);
        return -1;
    }
    return 0;
}

static int fifo_name(Fifo *f,const BYTE key[16])
{
    ULONG session;
    if(NtQueryInformationProcess(SELF,(PROCESSINFOCLASS)24,&session,sizeof session,NULL)<0)
        return fail(EIO);
    WCHAR *p=f->name;
    if(session){
        const WCHAR prefix[]=L"\\Sessions\\";
        memcpy(p,prefix,sizeof prefix);
        p+=ARRAYSIZE(prefix)-1;
        WCHAR digits[10];
        int n=0;
        do{digits[n++]=(WCHAR)('0'+session%10);session/=10;}while(session);
        while(n) *p++=digits[--n];
    }
    const WCHAR base[]=L"\\BaseNamedObjects\\nx-fifo-";
    memcpy(p,base,sizeof base);
    p+=ARRAYSIZE(base)-1;
    BYTE id[28];
    memcpy(id,key,16);
    memcpy(id+16,&f->info.st_dev,4);
    memcpy(id+20,&f->info.st_ino,8);
    for(size_t i=0;i<sizeof id;i++){
        *p++=L"0123456789abcdef"[id[i]>>4];
        *p++=L"0123456789abcdef"[id[i]&15];
    }
    *p=L'M';
    return 0;
}

static OBJECT_ATTRIBUTES fifo_object(Fifo *f,UNICODE_STRING *name,WCHAR kind)
{
    RtlInitUnicodeString(name,f->name);
    name->Buffer[name->Length/2-1]=kind;
    return (OBJECT_ATTRIBUTES){.Length=sizeof(OBJECT_ATTRIBUTES),.ObjectName=name,.Attributes=OBJ_OPENIF};
}

static int fifo_lock(Fifo *f)
{
    NTSTATUS status=NtWaitForSingleObject(f->lock,FALSE,NULL);
    if(!status) return 0;
    if(status==0x80) NtReleaseMutant(f->lock,NULL);
    return fail(EIO);
}

static void fifo_unlock(Fifo *f)
{
    if(NtReleaseMutant(f->lock,NULL)<0) _exit(118);
}

static int fifo_peer(Fifo *f,int side)
{
    if(f->end[side]) return 1;
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa=fifo_object(f,&name,side?L'W':L'R');
    oa.Attributes=0;
    HANDLE h;
    NTSTATUS status=NtOpenEvent(&h,SYNCHRONIZE,&oa);
    if((ULONG)status==0xc0000034) return 0;
    if(status<0) return fail(EIO);
    NtClose(h);
    return 1;
}

static int fifo_wait(void)
{
    LARGE_INTEGER delay={.QuadPart=-10000};
    if(rt_poll_signals()) return -1;
    return NtDelayExecution(FALSE,&delay)?fail(EIO):0;
}

static int fifo_join(Fifo *f,int importing)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa=fifo_object(f,&name,L'M');
    if(NtCreateMutant(&f->lock,SYNCHRONIZE|1,&oa,FALSE)<0) return fail(EACCES);
    oa=fifo_object(f,&name,L'Q');
    LARGE_INTEGER limit={.QuadPart=sizeof(FifoQueue)};
    if(NtCreateSection(&f->section,SECTION_MAP_READ|SECTION_MAP_WRITE,&oa,&limit,
                       PAGE_READWRITE,SEC_COMMIT,NULL)<0) return fail(EACCES);
    SIZE_T size=sizeof(FifoQueue);
    if(NtMapViewOfSection(f->section,SELF,(PVOID *)&f->queue,0,0,NULL,&size,1,0,PAGE_READWRITE)<0 ||
       size<sizeof(FifoQueue)) return fail(EIO);
    if(fifo_lock(f)) return -1;
    int access=f->flags&O_ACCMODE;
    int peer=access==O_WRONLY?0:1;
    ULONG before=f->queue->opened[peer];
    int present=fifo_peer(f,peer);
    if(present<0 || (!importing && !present && access==O_WRONLY && (f->flags&O_NONBLOCK))){
        fifo_unlock(f);
        return present<0?-1:fail(ENXIO);
    }
    for(int i=0;i<2;i++){
        if(access!=O_RDWR && i!=access) continue;
        oa=fifo_object(f,&name,i?L'W':L'R');
        if(NtCreateEvent(&f->end[i],SYNCHRONIZE,&oa,0,FALSE)<0){
            fifo_unlock(f);
            return fail(EACCES);
        }
        f->queue->opened[i]++;
    }
    fifo_unlock(f);
    if(importing || present || access==O_RDWR || (f->flags&O_NONBLOCK)) return 0;
    /* An opener can finish and close before the waiting peer runs. */
    for(;;){
        if(fifo_wait() || fifo_lock(f)) return -1;
        int paired=f->queue->opened[peer]!=before;
        fifo_unlock(f);
        if(paired) return 0;
    }
}

static ssize_t fifo_io(Fifo *f,void *buffer,size_t count,int write_op)
{
    if(!f->end[write_op]) return fail(EBADF);
    if(!count) return 0;
    if(!buffer) return fail(EFAULT);
    for(;;){
        if(fifo_lock(f)) return -1;
        FifoQueue *q=f->queue;
        ULONG head=q->head,used=q->used;
        int present=fifo_peer(f,!write_op);
        if(present<0 || head>=FIFO_CAP || used>FIFO_CAP){fifo_unlock(f);return fail(EIO);}
        if(!present && (write_op || !used)){
            fifo_unlock(f);
            if(!write_op) return 0;
            rt_sigpipe();
            return fail(EPIPE);
        }
        ULONG n=(ULONG)min(count,write_op?FIFO_CAP-used:used);
        if(n && (!write_op || count>NX_PIPE_ATOMIC || n==count)){
            ULONG pos=write_op?(head+used)%FIFO_CAP:head;
            ULONG first=min(n,FIFO_CAP-pos);
            if(write_op){
                memcpy(q->data+pos,buffer,first);
                memcpy(q->data,(BYTE *)buffer+first,n-first);
                q->used=used+n;
            }else{
                memcpy(buffer,q->data+pos,first);
                memcpy((BYTE *)buffer+first,q->data,n-first);
                q->head=(head+n)%FIFO_CAP;
                q->used=used-n;
            }
            fifo_unlock(f);
            return n;
        }
        fifo_unlock(f);
        if(f->flags&O_NONBLOCK) return fail(EAGAIN);
        if(fifo_wait()) return -1;
    }
}

static int fifo_poll(Fifo *f,int output)
{
    if(!f->end[output]) return 0;
    if(fifo_lock(f)) return -1;
    int peer=fifo_peer(f,!output);
    ULONG used=f->queue->used;
    int hung=!peer && f->queue->opened[1];
    fifo_unlock(f);
    if(peer<0 || used>FIFO_CAP) return fail(EIO);
    if(output) return !peer?POLLERR:used<FIFO_CAP?POLLOUT:0;
    return (used?POLLIN:0)|(hung?POLLHUP:0);
}

int rt_fifo_stat(int fd,struct stat *st)
{
    if(fd<0 || fd>=FDS || !fifos[fd]) return 0;
    FILE_STANDARD_INFORMATION data;
    IO_STATUS_BLOCK io;
    if(NtQueryInformationFile(files[fd],&io,&data,sizeof data,FileStandardInformation)<0)
        return fail(EIO);
    *st=fifos[fd]->info;
    st->st_nlink=data.deleting?0:data.links;
    return 1;
}
