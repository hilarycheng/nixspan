#include <netdb.h>
#include <sys/uio.h>
#include <poll.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if(!(x)){ fprintf(stderr,"resolver failed at %d\n",__LINE__); return 1; } } while(0)

int main(void)
{
    int pair[2];
    CHECK(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    struct pollfd fds[]={{pair[0],POLLOUT,0},{pair[1],POLLIN,0}};
    struct timespec now={0};
    CHECK(ppoll(fds,2,&now,NULL)==1 && fds[0].revents==POLLOUT);
    struct iovec sendvec[]={{"ab",2},{"cd",2}};
    char a[2]={0},b[4]={0};
    struct iovec recvvec[]={{a,1},{b,3}};
    CHECK(writev(pair[0],sendvec,2)==4);
    CHECK(ppoll(fds,2,&now,NULL)==2 && fds[1].revents==POLLIN);
    CHECK(readv(pair[1],recvvec,2)==4 && !strcmp(a,"a") && !strcmp(b,"bcd"));
    CHECK(write(pair[1],"X",1)==1 && readv(pair[0],recvvec,2)==1 && a[0]=='X');
    CHECK(!close(pair[0]) && !close(pair[1]));
    CHECK(!pipe(pair));
    fds[0]=(struct pollfd){pair[1],POLLOUT,0};
    CHECK(ppoll(fds,1,&now,NULL)==1 && fds[0].revents==POLLOUT);
    CHECK(!close(pair[0]) && !close(pair[1]));
    struct servent *ssh=getservbyname("ssh","tcp");
    CHECK(ssh && ntohs(ssh->s_port)==22 && !getservbyname("ssh","udp"));
    struct addrinfo hints={.ai_socktype=SOCK_STREAM},*list;
    char host[64],port[8];
    CHECK(!getaddrinfo("localhost","ssh",&hints,&list));
    int found=0;
    for(struct addrinfo *a=list;a;a=a->ai_next){
        CHECK(!getnameinfo(a->ai_addr,a->ai_addrlen,host,sizeof host,port,sizeof port,
                           NI_NUMERICHOST|NI_NUMERICSERV));
        CHECK(!strcmp(port,"22"));
        if(!strcmp(host,"127.0.0.1") || !strcmp(host,"::1")) found=1;
    }
    freeaddrinfo(list);
    CHECK(found);
    hints.ai_flags=AI_NUMERICHOST;
    CHECK(getaddrinfo("localhost","22",&hints,&list)==EAI_NONAME && !list);
    CHECK(getaddrinfo("::1","65536",&hints,&list)==EAI_SERVICE && !list);
    CHECK(!getaddrinfo("::1","443",&hints,&list));
    CHECK(getnameinfo(list->ai_addr,list->ai_addrlen,host,2,NULL,0,NI_NUMERICHOST)==EAI_OVERFLOW);
    freeaddrinfo(list);
    hints.ai_family=AF_INET;
    CHECK(!getaddrinfo(NULL,"443",&hints,&list));
    CHECK(!getnameinfo(list->ai_addr,list->ai_addrlen,host,sizeof host,port,sizeof port,0));
    CHECK(!strcmp(host,"127.0.0.1") && !strcmp(port,"443"));
    freeaddrinfo(list);
    puts("PASS resolver");
    return 0;
}
