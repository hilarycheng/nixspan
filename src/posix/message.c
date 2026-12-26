#include <errno.h>
#include <sys/socket.h>

int rt_socket_kind(int);

/* Connected streams only. Keep ancillary requests explicit. Never
   interpret an application buffer as a Windows handle or a peer PID. */
ssize_t sendmsg(int fd,const struct msghdr *msg,int flags)
{
    if(!msg){errno=EFAULT;return -1;}
    if(msg->msg_iovlen>IOV_MAX){errno=EINVAL;return -1;}
    if((flags&~MSG_NOSIGNAL) || msg->msg_controllen || msg->msg_namelen){
        errno=ENOTSUP;
        return -1;
    }
    if(rt_socket_kind(fd)) return -1;
    return writev(fd,msg->msg_iov,(int)msg->msg_iovlen);
}

ssize_t recvmsg(int fd,struct msghdr *msg,int flags)
{
    if(!msg){errno=EFAULT;return -1;}
    if(msg->msg_iovlen>IOV_MAX){errno=EINVAL;return -1;}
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
