#include <netinet/in.h>
#include <netinet/tcp.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/un.h>
#include <sys/random.h>
#include <stddef.h>

#include <sys/time.h>
int rt_tcp_open(int,int);
int rt_datagram(int);
int rt_socket_timeout(int,int,int,long long *);
int rt_socket_transfer(int,int,int,void *,size_t,unsigned char *);
int rt_tcp_control(int,int,int,void *,size_t);
int rt_socket_kind(int);
int rt_is_socketpair(int);
static int reject(int e){errno=e;return -1;}

int socket(int family,int type,int protocol)
{
    if(family!=AF_UNIX && family!=AF_INET && family!=AF_INET6) return reject(EAFNOSUPPORT);
    if(type==SOCK_DGRAM && family!=AF_UNIX && (!protocol || protocol==IPPROTO_UDP)){
        int fd=rt_tcp_open(family,1);
        if(fd<0) return -1;
        if(rt_tcp_control(fd,30,family==AF_INET?4:6,NULL,0)<0){
            int saved=errno;
            close(fd);
            return reject(saved);
        }
        return fd;
    }
    if(type!=SOCK_STREAM || (protocol && (family==AF_UNIX || protocol!=IPPROTO_TCP))) return reject(ENOTSUP);
    return rt_tcp_open(family,0);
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

/* The wire uses two 16-bit identifiers and a bounded, pointer-free value.
   Winsock's linger contains shorts, while the Native ABI uses ints. */
static int option(int fd,int level,int opt,void *value,socklen_t *len,int set)
{
    if(!value || !len) return reject(EINVAL);
    if(rt_socket_kind(fd)<0) return -1;
    if(level<0 || level>65535 || opt<0 || opt>65535) return reject(ENOTSUP);
    int socket_level=level==SOL_SOCKET;
    if(socket_level && (opt==SO_RCVTIMEO || opt==SO_SNDTIMEO)){
        struct timeval tv={0};
        if(*len<sizeof tv) return reject(EINVAL);
        long long us=0;
        if(set){
            memcpy(&tv,value,sizeof tv);
            if(tv.tv_sec<0 || tv.tv_sec>INT64_MAX/1000000-1 ||
               tv.tv_usec<0 || tv.tv_usec>=1000000) return reject(EINVAL);
            us=tv.tv_sec*1000000+tv.tv_usec;
        }
        if(rt_socket_timeout(fd,opt==SO_SNDTIMEO,set,&us)) return -1;
        if(!set){
            tv.tv_sec=us/1000000;
            tv.tv_usec=(long)(us%1000000);
            memcpy(value,&tv,sizeof tv);
            *len=sizeof tv;
        }
        return 0;
    }
    unsigned short frame[12]={(unsigned short)level,(unsigned short)opt};
    int linger=socket_level && opt==SO_LINGER;
    int byte=level==IPPROTO_IP && (opt==IP_MULTICAST_LOOP || opt==IP_MULTICAST_TTL) && *len==1;
    size_t size=4;
    if((level==IPPROTO_IP || level==IPPROTO_IPV6) &&
       (opt==IP_ADD_MEMBERSHIP || opt==IP_DROP_MEMBERSHIP)){
        if(!set) return reject(ENOTSUP);
        size=level==IPPROTO_IP?sizeof(struct ip_mreq):sizeof(struct ipv6_mreq);
    }
    if(!byte && *len<(linger?sizeof(struct linger):size)) return reject(EINVAL);
    if(set){
        if(linger){
            struct linger l;
            memcpy(&l,value,sizeof l);
            if(l.l_linger<0 || l.l_linger>65535) return reject(EINVAL);
            frame[2]=l.l_onoff!=0;
            frame[3]=(unsigned short)l.l_linger;
        }else memcpy(frame+2,value,byte?1:size);
        return rt_tcp_control(fd,34,0,frame,4+size);
    }
    if(rt_tcp_control(fd,35,0,frame,4)<0) return -1;
    if(linger){
        struct linger l={frame[0],frame[1]};
        memcpy(value,&l,sizeof l);
        *len=sizeof l;
    }else{
        *len=byte?1:4;
        memcpy(value,frame,*len);
    }
    return 0;
}
int setsockopt(int fd,int level,int opt,const void *value,socklen_t len)
{
    return option(fd,level,opt,(void *)value,&len,1);
}

static int pack_address(const struct sockaddr *addr,socklen_t len,unsigned char data[19])
{
    if(!addr || len<sizeof(sa_family_t)) return reject(EINVAL);
    if(addr->sa_family==AF_INET && len>=sizeof(struct sockaddr_in)){
        const struct sockaddr_in *v=(const void *)addr;
        data[0]=4;
        memcpy(data+1,&v->sin_port,2);
        memcpy(data+3,&v->sin_addr,4);
    }else if(addr->sa_family==AF_INET6 && len>=sizeof(struct sockaddr_in6)){
        const struct sockaddr_in6 *v=(const void *)addr;
        if(v->sin6_scope_id) return reject(ENOTSUP);
        data[0]=6;
        memcpy(data+1,&v->sin6_port,2);
        memcpy(data+3,&v->sin6_addr,16);
    }else return reject(EAFNOSUPPORT);
    return 0;
}

int connect(int fd,const struct sockaddr *addr,socklen_t len)
{
    if(!addr || len<sizeof(sa_family_t)) return reject(EINVAL);
    if(addr->sa_family==AF_UNIX) return local_address(fd,13,addr,len);
    unsigned char data[19]={0};
    if(pack_address(addr,len,data)) return -1;
    return rt_tcp_control(fd,1,data[0],data+1,data[0]==4?6:18);
}

int shutdown(int fd,int how)
{
    if(how<SHUT_RD || how>SHUT_RDWR) return reject(EINVAL);
    return rt_tcp_control(fd,4,how,NULL,0);
}

static int unpack_address(const unsigned char *data,struct sockaddr *addr,socklen_t *len)
{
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

ssize_t sendto(int fd,const void *buf,size_t n,int flags,const struct sockaddr *addr,socklen_t len)
{
    if(flags&~MSG_NOSIGNAL) return reject(ENOTSUP);
    if(rt_socket_kind(fd)) return -1;
    if(!addr) return write(fd,buf,n);
    if(!rt_datagram(fd)) return reject(ENOTSUP);
    unsigned char data[19]={0};
    if(pack_address(addr,len,data)) return -1;
    return rt_socket_transfer(fd,3,0,(void *)buf,n,data);
}
ssize_t recvfrom(int fd,void *buf,size_t n,int flags,struct sockaddr *addr,socklen_t *len)
{
    if(flags&~MSG_PEEK) return reject(ENOTSUP);
    if(rt_socket_kind(fd)) return -1;
    if(addr && !len) return reject(EFAULT);
    if(!rt_datagram(fd)){
        if(addr && getpeername(fd,addr,len)) return -1;
        return flags?rt_socket_transfer(fd,2,1,buf,n,NULL):read(fd,buf,n);
    }
    unsigned char data[19];
    int r=rt_socket_transfer(fd,2,flags!=0,buf,n,data);
    if(r>=0 && addr && unpack_address(data,addr,len)) return -1;
    return r;
}
ssize_t send(int fd,const void *p,size_t n,int flags){return sendto(fd,p,n,flags,NULL,0);}
ssize_t recv(int fd,void *p,size_t n,int flags){return recvfrom(fd,p,n,flags,NULL,NULL);}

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
    return unpack_address(data,addr,len);
}

int getsockname(int fd,struct sockaddr *addr,socklen_t *n){return endpoint(fd,7,addr,n);}
int getpeername(int fd,struct sockaddr *addr,socklen_t *n){return endpoint(fd,8,addr,n);}

int getsockopt(int fd,int level,int opt,void *value,socklen_t *len)
{
    if(level!=SOL_SOCKET || (opt!=SO_ERROR && opt!=SO_TYPE)) return option(fd,level,opt,value,len,0);
    if(!value || !len || *len<sizeof(int)) return reject(EINVAL);
    int result;
    if(opt==SO_TYPE){
        if(rt_socket_kind(fd)<0) return -1;
        result=rt_datagram(fd)?SOCK_DGRAM:SOCK_STREAM;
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
    if(rt_datagram(fd)){
        unsigned char data[19]={0};
        if(pack_address(addr,len,data)) return -1;
        return rt_tcp_control(fd,31,0,data,sizeof data);
    }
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
