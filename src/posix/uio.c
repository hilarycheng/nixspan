#include <sys/uio.h>
#include <unistd.h>
#include <errno.h>
#include <limits.h>
#include <string.h>

/* Make one descriptor operation so pipe writes stay together and a short
   read never waits for a second buffer. Return a partial count for large I/O. */
static ssize_t transfer(int fd,const struct iovec *v,int count,int output)
{
    if(count<0 || count>IOV_MAX){errno=EINVAL;return -1;}
    if(count && !v){errno=EFAULT;return -1;}
    size_t size=0;
    for(int i=0;i<count;i++){
        if(v[i].iov_len && !v[i].iov_base){errno=EFAULT;return -1;}
        if(v[i].iov_len>SSIZE_MAX-size){errno=EINVAL;return -1;}
        size+=v[i].iov_len;
    }
    unsigned char buffer[16384];
    if(size>sizeof buffer) size=sizeof buffer;
    ssize_t got=0;
    if(!output){
        got=read(fd,buffer,size);
        if(got<=0) return got;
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
    return output?write(fd,buffer,size):got;
}
ssize_t readv(int fd,const struct iovec *v,int n){return transfer(fd,v,n,0);}
ssize_t writev(int fd,const struct iovec *v,int n){return transfer(fd,v,n,1);}
