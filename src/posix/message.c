#include <errno.h>
#include <sys/socket.h>

int rt_socket_kind(int);
int rt_datagram(int);
ssize_t rt_packetv(int,const struct msghdr *,struct msghdr *,int);

/* Keep ancillary requests explicit. Never
   interpret an application buffer as a Windows handle or a peer PID. */
ssize_t sendmsg(int fd,const struct msghdr *msg,int flags)
{
    if(!msg){errno=EFAULT;return -1;}
    if(msg->msg_iovlen>IOV_MAX){errno=EINVAL;return -1;}
    if((flags&~MSG_NOSIGNAL) || msg->msg_controllen || (msg->msg_namelen && !rt_datagram(fd))){
        errno=ENOTSUP;
        return -1;
    }
    if(rt_socket_kind(fd)) return -1;
    if(rt_datagram(fd)) return rt_packetv(fd,msg,NULL,flags);
    return writev(fd,msg->msg_iov,(int)msg->msg_iovlen);
}

ssize_t recvmsg(int fd,struct msghdr *msg,int flags)
{
    if(!msg){errno=EFAULT;return -1;}
    if(msg->msg_iovlen>IOV_MAX){errno=EINVAL;return -1;}
    if(rt_datagram(fd)) return rt_packetv(fd,NULL,msg,flags);
    if(flags){errno=ENOTSUP;return -1;}
    if(rt_socket_kind(fd)) return -1;
    ssize_t n=readv(fd,msg->msg_iov,(int)msg->msg_iovlen);
    if(n>=0){
        msg->msg_controllen=0;
        msg->msg_namelen=0;
        msg->msg_flags=0;
    }
    return n;
}
