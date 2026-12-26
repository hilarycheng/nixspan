#pragma once
HANDLE rt_tcp_channel(void);
int rt_exchange(HANDLE,void *,ULONG,int);

/* A socket owns one session pipe. No pointers cross the ABI boundary. */
int rt_tcp_open(int family)
{
    HANDLE pipe=rt_tcp_channel();
    if(!pipe) return fail(EAGAIN);
    return attach(pipe,O_RDWR|O_CLOEXEC,family==1?RT_LOCAL:family==2?RT_TCP4:RT_TCP6);
}

static int tcp_request(int fd,int op,int option,void *data,size_t size)
{
    if(!tcp_fd(fd)) return fail(valid(fd)?128:EBADF);
    BYTE req[32]={(BYTE)op,(BYTE)option};
    ULONG n=(ULONG)min(size,4096);
    if(op==1){
        if(object_kind[fd]!=(option==4?RT_TCP4:RT_TCP6)) return fail(102);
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
    if(op==24 && (result!=8 || size!=8)) return fail(EIO);
    if((op==2 || op==7 || op==8 || op==18 || op==24) &&
       result && !rt_exchange(pipe,data,(ULONG)result,0)) return fail(EIO);
    return result;
}

int rt_tcp_control(int fd,int op,int option,void *data,size_t size)
{
    if(!op) return tcp_fd(fd)?0:fail(valid(fd)?128:EBADF);
    if(op>=11){
        if(!valid(fd) || object_kind[fd]!=RT_LOCAL ||
           size>((op==17 || op==18 || op==26)?4096u:124u)) return fail(EINVAL);
    }else if(size>30) return fail(EINVAL);
    return tcp_request(fd,op,option,data,size);
}

static int tcp_transfer(int fd,int op,void *data,size_t size)
{
    for(;;){
        int n=tcp_request(fd,op,0,data,size);
        if(n>=0 || errno!=EAGAIN || (access_flags[fd]&O_NONBLOCK)) return n;
        LARGE_INTEGER delay={.QuadPart=-10000};
        if(NtDelayExecution(FALSE,&delay)) return fail(EIO);
    }
}
