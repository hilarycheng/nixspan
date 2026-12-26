#include <netinet/in.h>
#include <netinet/tcp.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/un.h>
#include <sys/random.h>
#include <stddef.h>

int rt_tcp_open(int);
int rt_tcp_control(int,int,int,void *,size_t);
int rt_socket_kind(int);
int rt_is_socketpair(int);
static int reject(int e){errno=e;return -1;}

int socket(int family,int type,int protocol)
{
    if(family!=AF_UNIX && family!=AF_INET && family!=AF_INET6) return reject(EAFNOSUPPORT);
    if(type!=SOCK_STREAM || (protocol && (family==AF_UNIX || protocol!=IPPROTO_TCP))) return reject(ENOTSUP);
    return rt_tcp_open(family);
}

static unsigned char tickets[32][16];

static int local_address(int fd,int op,const struct sockaddr *addr,socklen_t len)
{
    const struct sockaddr_un *u=(const void *)addr;
    size_t offset=offsetof(struct sockaddr_un,sun_path);
    if(fd<0 || fd>=32 || len<=offset || len>sizeof *u) return reject(EINVAL);
    size_t n=strnlen(u->sun_path,len-offset);
    if(!n || n>=sizeof u->sun_path || u->sun_path[0]!='/') return reject(EINVAL);
    unsigned char frame[124];
    if(op==11){
        if(getrandom(frame,16,0)!=16) return -1;
        memcpy(frame+16,u->sun_path,n);
        int result=rt_tcp_control(fd,11,0,frame,n+16);
        if(!result) memcpy(tickets[fd],frame,16);
        return result;
    }
    memcpy(frame,u->sun_path,n);
    return rt_tcp_control(fd,13,0,frame,n);
}

int connect(int fd,const struct sockaddr *addr,socklen_t len)
{
    if(!addr || len<sizeof(sa_family_t)) return reject(EINVAL);
    if(addr->sa_family==AF_UNIX) return local_address(fd,13,addr,len);
    unsigned char dest[18];
    if(addr->sa_family==AF_INET && len>=sizeof(struct sockaddr_in)){
        const struct sockaddr_in *v=(const void *)addr;
        memcpy(dest,&v->sin_port,2);
        memcpy(dest+2,&v->sin_addr,4);
        return rt_tcp_control(fd,1,4,dest,6);
    }
    if(addr->sa_family==AF_INET6 && len>=sizeof(struct sockaddr_in6)){
        const struct sockaddr_in6 *v=(const void *)addr;
        if(v->sin6_scope_id) return reject(ENOTSUP);
        memcpy(dest,&v->sin6_port,2);
        memcpy(dest+2,&v->sin6_addr,16);
        return rt_tcp_control(fd,1,6,dest,18);
    }
    return reject(EAFNOSUPPORT);
}

int shutdown(int fd,int how)
{
    if(how<SHUT_RD || how>SHUT_RDWR) return reject(EINVAL);
    return rt_tcp_control(fd,4,how,NULL,0);
}

int setsockopt(int fd,int level,int opt,const void *value,socklen_t len)
{
    int keepalive=level==SOL_SOCKET && opt==SO_KEEPALIVE;
    if(!keepalive && (level!=IPPROTO_TCP || opt!=TCP_NODELAY)) return reject(ENOTSUP);
    if(!value || len!=sizeof(int)) return reject(EINVAL);
    int enabled;
    memcpy(&enabled,value,sizeof enabled);
    return rt_tcp_control(fd,keepalive?10:6,enabled!=0,NULL,0);
}

ssize_t send(int fd,const void *data,size_t n,int flags)
{
    /* The TCP broker returns EPIPE and never issues SIGPIPE. */
    if(flags&~MSG_NOSIGNAL) return reject(ENOTSUP);
    if(rt_socket_kind(fd)) return -1;
    return write(fd,data,n);
}

ssize_t recv(int fd,void *data,size_t n,int flags)
{
    if(flags) return reject(ENOTSUP);
    if(rt_socket_kind(fd)) return -1;
    return read(fd,data,n);
}

static int endpoint(int fd,int op,struct sockaddr *addr,socklen_t *len)
{
    if(!addr || !len) return reject(EFAULT);
    /* Unnamed UNIX socket pairs have no address bytes after sun_family.
       Neither endpoint belongs to the TCP broker. */
    if(rt_is_socketpair(fd)){
        sa_family_t family=AF_UNIX;
        memcpy(addr,&family,*len<sizeof family?*len:sizeof family);
        *len=sizeof family;
        return 0;
    }
    unsigned char data[19];
    if(rt_tcp_control(fd,op,0,data,sizeof data)<0) return -1;
    union {struct sockaddr_in v4;struct sockaddr_in6 v6;} value={0};
    socklen_t size;
    if(data[0]==4){
        value.v4.sin_family=AF_INET;
        memcpy(&value.v4.sin_port,data+1,2);
        memcpy(&value.v4.sin_addr,data+3,4);
        size=sizeof value.v4;
    }else if(data[0]==6){
        value.v6.sin6_family=AF_INET6;
        memcpy(&value.v6.sin6_port,data+1,2);
        memcpy(&value.v6.sin6_addr,data+3,16);
        size=sizeof value.v6;
    }else return reject(EIO);
    memcpy(addr,&value,*len<size?*len:size);
    *len=size;
    return 0;
}

int getsockname(int fd,struct sockaddr *addr,socklen_t *n){return endpoint(fd,7,addr,n);}
int getpeername(int fd,struct sockaddr *addr,socklen_t *n){return endpoint(fd,8,addr,n);}

int getsockopt(int fd,int level,int opt,void *value,socklen_t *len)
{
    if(level!=SOL_SOCKET || (opt!=SO_ERROR && opt!=SO_TYPE)) return reject(ENOTSUP);
    if(!value || !len || *len<sizeof(int)) return reject(EINVAL);
    int result;
    if(opt==SO_TYPE){
        if(rt_socket_kind(fd)<0) return -1;
        result=SOCK_STREAM;
    }else result=rt_is_socketpair(fd)?0:rt_tcp_control(fd,9,0,NULL,0);
    if(result<0) return -1;
    memcpy(value,&result,sizeof result);
    *len=sizeof result;
    return 0;
}

/* Only local streams may listen. No external address is exposed. */
int bind(int fd,const struct sockaddr *addr,socklen_t len)
{
    if(!addr || len<sizeof(sa_family_t)) return reject(EINVAL);
    if(addr->sa_family!=AF_UNIX) return reject(ENOTSUP);
    return local_address(fd,11,addr,len);
}
int listen(int fd,int backlog)
{
    return rt_tcp_control(fd,12,backlog<1?1:backlog>SOMAXCONN?SOMAXCONN:backlog,NULL,0);
}
int accept(int fd,struct sockaddr *addr,socklen_t *len)
{
    if(fd<0 || fd>=32 || (addr && !len)) return reject(EINVAL);
    if(rt_tcp_control(fd,15,0,NULL,0)) return -1;
    int child=socket(AF_UNIX,SOCK_STREAM,0);
    if(child<0) return -1;
    if(rt_tcp_control(child,14,0,tickets[fd],16)){
        int saved=errno;
        close(child);
        return reject(saved);
    }
    if(addr){
        sa_family_t family=AF_UNIX;
        memcpy(addr,&family,*len<sizeof family?*len:sizeof family);
        *len=sizeof family;
    }
    return child;
}

/* Local endpoints are restricted to workers in the same authenticated
   Windows logon session. No identity is inferred from a pathname. */
int getpeereid(int fd,uid_t *uid,gid_t *gid)
{
    if(!uid || !gid) return reject(EINVAL);
    if(rt_tcp_control(fd,16,0,NULL,0)) return -1;
    *uid=geteuid();
    *gid=getegid();
    return 0;
}

int rt_duplex(int [2]);
int socketpair(int family,int type,int protocol,int fds[2])
{
    if(family!=AF_UNIX) return reject(EAFNOSUPPORT);
    if(type!=SOCK_STREAM || protocol) return reject(ENOTSUP);
    return rt_duplex(fds);
}
