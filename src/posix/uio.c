#include <sys/uio.h>
#include <sys/socket.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h>
#include <string.h>

int rt_datagram(int);

/* Make one descriptor operation so pipe writes stay together and a short
   read never waits for a second buffer. Return a partial count for large I/O. */
static ssize_t transfer(int fd,const struct iovec *v,int count,int output,
                        const struct msghdr *dest,struct msghdr *source,int flags)
{
    if(count<0 || count>IOV_MAX){errno=EINVAL;return -1;}
    if(count && !v){errno=EFAULT;return -1;}
    size_t size=0;
    for(int i=0;i<count;i++){
        if(v[i].iov_len && !v[i].iov_base){errno=EFAULT;return -1;}
        if(v[i].iov_len>SSIZE_MAX-size){errno=EINVAL;return -1;}
        size+=v[i].iov_len;
    }
    unsigned char local[16384],*buffer=local;
    int packet=rt_datagram(fd);
    if(packet){
        if(output && size>65507){errno=EMSGSIZE;return -1;}
        if(size>65507) size=65507;
        /* Read one extra byte for recvmsg so MSG_TRUNC is observable. */
        size_t capacity=size+(!output && source && size<65507);
        if(capacity>sizeof local){
            buffer=malloc(capacity);
            if(!buffer) return -1;
        }
    }else if(size>sizeof local) size=sizeof local;
    ssize_t got=0;
    if(!output){
        if(source){
            got=recvfrom(fd,buffer,size+(size<65507),flags,source->msg_name,&source->msg_namelen);
            if(got>=0){
                source->msg_controllen=0;
                if(!source->msg_name) source->msg_namelen=0;
                source->msg_flags=(size_t)got>size?MSG_TRUNC:0;
                if(source->msg_flags) got=(ssize_t)size;
            }
        }else got=read(fd,buffer,size);
        if(got<=0) goto done;
        size=(size_t)got;
    }
    size_t pos=0;
    for(int i=0;i<count && pos<size;i++){
        size_t chunk=v[i].iov_len;
        if(!chunk) continue;
        if(chunk>size-pos) chunk=size-pos;
        if(output) memcpy(buffer+pos,v[i].iov_base,chunk);
        else memcpy(v[i].iov_base,buffer+pos,chunk);
        pos+=chunk;
    }
    if(output) got=dest?sendto(fd,buffer,size,flags,dest->msg_name,dest->msg_namelen):write(fd,buffer,size);
done:
    if(buffer!=local) free(buffer);
    return got;
}

ssize_t rt_packetv(int fd,const struct msghdr *dest,struct msghdr *source,int flags)
{
    const struct msghdr *msg=dest?dest:source;
    return transfer(fd,msg->msg_iov,(int)msg->msg_iovlen,dest!=NULL,dest,source,flags);
}
ssize_t readv(int fd,const struct iovec *v,int n){return transfer(fd,v,n,0,NULL,NULL,0);}
ssize_t writev(int fd,const struct iovec *v,int n){return transfer(fd,v,n,1,NULL,NULL,0);}
