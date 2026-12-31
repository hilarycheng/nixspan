#pragma once
HANDLE rt_tcp_channel(void);
int rt_exchange(HANDLE,void *,ULONG,int);

/* A socket owns one session pipe. No pointers cross the ABI boundary. */
NTSYSAPI VOID NTAPI RtlAcquireSRWLockExclusive(PSRWLOCK);
NTSYSAPI VOID NTAPI RtlReleaseSRWLockExclusive(PSRWLOCK);
int rt_tcp_open(int family,int udp)
{
    HANDLE pipe=rt_tcp_channel();
    if(!pipe) return fail(EAGAIN);
    int kind=udp?(family==2?RT_UDP4:RT_UDP6):family==1?RT_LOCAL:family==2?RT_TCP4:RT_TCP6;
    int fd=attach(pipe,O_RDWR|O_CLOEXEC,kind);
    if(fd<0) return -1;
    for(int i=0;i<FDS;i++) if(!channel_pool[i].refs){
        channels[fd]=channel_pool+i;
        *channels[fd]=(Channel){.refs=1};
        return fd;
    }
    close(fd);
    return fail(EMFILE);
}

static int request_locked(int fd,int op,int option,void *data,size_t size)
{
    if(!tcp_fd(fd)) return fail(valid(fd)?128:EBADF);
    BYTE req[32]={(BYTE)op,(BYTE)option};
    ULONG n=(ULONG)min(size,4096);
    if(op>=30){
        if(size>28) return fail(EINVAL);
        req[2]=(BYTE)n;
        if(size) memcpy(req+4,data,size);
    }else if(op==1){
        if(object_kind[fd]!=(option==4?RT_TCP4:RT_TCP6) &&
           object_kind[fd]!=(option==4?RT_UDP4:RT_UDP6)) return fail(102);
        memcpy(req+2,data,size);
    }else{
        req[2]=(BYTE)n;
        req[3]=(BYTE)(n>>8);
    }
    HANDLE pipe=files[fd];
    int result;
    int payload=op==3 || op==11 || op==13 || op==14 || op==17 || op==19 || op==20 ||
        op==23 || op==25 || op==26 || op==28;
    if(!rt_exchange(pipe,req,sizeof req,1) ||
       (payload && !rt_exchange(pipe,data,n,1)) ||
       !rt_exchange(pipe,&result,sizeof result,0)) return fail(EIO);
    if(result<0) return fail(result>=-255?-result:EIO);
    if((op==2 || op==3 || op==17 || op==18) && (ULONG)result>n) return fail(EIO);
    if((op==7 || op==8) && (result!=19 || size!=19)) return fail(EIO);
    if(op==35 && (result!=4 || size<4 || !rt_exchange(pipe,data,4,0))) return fail(EIO);
    if(op==24 && (result!=8 || size!=8)) return fail(EIO);
    if((op==2 || op==7 || op==8 || op==18 || op==24) &&
       result && !rt_exchange(pipe,data,(ULONG)result,0)) return fail(EIO);
    return result;
}

static int tcp_request(int fd,int op,int option,void *data,size_t size)
{
    if(!tcp_fd(fd)) return fail(valid(fd)?128:EBADF);
    Channel *ch=channels[fd];
    RtlAcquireSRWLockExclusive(&ch->lock);
    int result=request_locked(fd,op,option,data,size);
    RtlReleaseSRWLockExclusive(&ch->lock);
    return result;
}

int rt_tcp_control(int fd,int op,int option,void *data,size_t size)
{
    if(!op) return tcp_fd(fd)?0:fail(valid(fd)?128:EBADF);
    if(op>=30){
        if(op>35 || !tcp_fd(fd) || object_kind[fd]==RT_LOCAL) return fail(ENOTSUP);
    }else if(op>=11){
        if(!valid(fd) || object_kind[fd]!=RT_LOCAL ||
           size>((op==17 || op==18 || op==26)?4096u:124u)) return fail(EINVAL);
    }else if(size>30) return fail(EINVAL);
    return tcp_request(fd,op,option,data,size);
}

/* UDP uses the same authenticated pipe. Keep each datagram atomic across
   4 KiB pipe messages, including empty packets and truncated receives. */
static int packet(int fd,int op,int flags,void *data,size_t size,BYTE *address)
{
    BYTE req[32]={(BYTE)op,(BYTE)flags,(BYTE)size,(BYTE)(size>>8)};
    HANDLE pipe=files[fd];
    if(op==32 && address) memcpy(req+4,address,19);
    if(!rt_exchange(pipe,req,sizeof req,1)) return fail(EIO);
    int result=0;
    if(op==33){
        BYTE peer[19];
        if(!rt_exchange(pipe,&result,4,0)) return fail(EIO);
        if(result<0) return fail(result>=-255?-result:EIO);
        if((size_t)result>size || !rt_exchange(pipe,peer,19,0)) return fail(EIO);
        if(address) memcpy(address,peer,19);
        size=(size_t)result;
    }
    for(size_t pos=0;pos<size;){
        ULONG n=(ULONG)min(size-pos,4096);
        if(!rt_exchange(pipe,(BYTE *)data+pos,n,op==32)) return fail(EIO);
        pos+=n;
    }
    if(op==32){
        if(!rt_exchange(pipe,&result,4,0)) return fail(EIO);
        if(result<0) return fail(result>=-255?-result:EIO);
        if((size_t)result!=size) return fail(EIO);
    }
    return result;
}

int rt_socket_timeout(int fd,int send,int set,LONGLONG *us)
{
    if(!tcp_fd(fd) || object_kind[fd]==RT_LOCAL) return fail(ENOTSUP);
    LONGLONG *value=&channels[fd]->timeout[send];
    if(set) InterlockedExchange64(value,*us);
    else *us=InterlockedCompareExchange64(value,0,0);
    return 0;
}

int rt_socket_transfer(int fd,int op,int peek,void *data,size_t size,BYTE *address)
{
    if(!tcp_fd(fd)) return fail(ENOTSUP);
    if(size && !data) return fail(EFAULT);
    int udp=rt_datagram(fd);
    if(udp){
        if(op==3 && size>65507) return fail(EMSGSIZE);
        size=min(size,65507);
    }else if(peek && object_kind[fd]==RT_LOCAL) return fail(ENOTSUP);
    Channel *ch=channels[fd];
    LONGLONG limit=InterlockedCompareExchange64(&ch->timeout[op==3],0,0);
    LARGE_INTEGER start,hz;
    if(limit && (NtQueryPerformanceCounter(&start,&hz) || hz.QuadPart<=0)) return fail(EIO);
    for(;;){
        RtlAcquireSRWLockExclusive(&ch->lock);
        int n=udp?packet(fd,op==3?32:33,peek,data,size,address):
                  request_locked(fd,op,peek,data,size);
        RtlReleaseSRWLockExclusive(&ch->lock);
        if(n>=0 || errno!=EAGAIN || (access_flags[fd]&O_NONBLOCK)) return n;
        if(limit){
            LARGE_INTEGER now;
            if(NtQueryPerformanceCounter(&now,NULL)) return fail(EIO);
            LONGLONG ticks=now.QuadPart-start.QuadPart;
            if(ticks/hz.QuadPart*1000000+ticks%hz.QuadPart*1000000/hz.QuadPart>=limit) return -1;
        }
        LARGE_INTEGER delay={.QuadPart=-10000};
        if(NtDelayExecution(FALSE,&delay)) return fail(EIO);
    }
}
