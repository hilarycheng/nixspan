#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <errno.h>
#include <poll.h>
#include <sys/select.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr) do{if(!(expr)){fprintf(stderr,"TCP line %d errno %d\n",__LINE__,errno);return 1;}}while(0)

int main(int argc,char **argv)
{
    CHECK(argc==3);
    CHECK(send(1,"no",2,0)==-1 && errno==ENOTSOCK);
    struct addrinfo *a;
    CHECK(!getaddrinfo(argv[1],argv[2],NULL,&a));
    int fd=socket(a->ai_family,SOCK_STREAM,0);
    CHECK(fd>=0);
    CHECK(!connect(fd,a->ai_addr,a->ai_addrlen));
    struct sockaddr_storage addr;
    socklen_t len=sizeof addr;
    CHECK(!getpeername(fd,(struct sockaddr *)&addr,&len));
    CHECK(len==a->ai_addrlen && !memcmp(&addr,a->ai_addr,len));
    len=sizeof addr;
    CHECK(!getsockname(fd,(struct sockaddr *)&addr,&len) && addr.ss_family==a->ai_family);
    int pending=-1;
    len=sizeof pending;
    CHECK(!getsockopt(fd,SOL_SOCKET,SO_ERROR,&pending,&len) && !pending);
    freeaddrinfo(a);
    int one=1;
    CHECK(!setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&one,sizeof one));
    CHECK(!setsockopt(fd,SOL_SOCKET,SO_KEEPALIVE,&one,sizeof one));
    struct pollfd p={fd,POLLOUT,0};
    CHECK(poll(&p,1,1000)==1 && (p.revents&POLLOUT));
    fd_set f;
    FD_ZERO(&f);
    FD_SET(fd,&f);
    struct timeval t={0,0};
    CHECK(select(fd+1,NULL,&f,NULL,&t)==1 && FD_ISSET(fd,&f));
    CHECK(select(fd+1,&f,NULL,NULL,&t)==0 && !FD_ISSET(fd,&f));
    CHECK(select(FD_SETSIZE+1,NULL,NULL,NULL,&t)==-1 && errno==EINVAL);
    FD_SET(fd,&f);
    CHECK(send(fd,"ping",4,0)==4);
    CHECK(!shutdown(fd,SHUT_WR));
    p.events=POLLIN;
    CHECK(poll(&p,1,3000)==1 && (p.revents&POLLIN));
    CHECK(select(fd+1,&f,NULL,NULL,&t)==1 && FD_ISSET(fd,&f));
    char data[5]={0};
    size_t n=0;
    while(n<4){
        ssize_t got=recv(fd,data+n,4-n,0);
        CHECK(got>0);
        n+=got;
    }
    CHECK(!strcmp(data,"pong") && !read(fd,data,1));
    CHECK(!close(fd));
    puts("PASS TCP");
    return 0;
}
