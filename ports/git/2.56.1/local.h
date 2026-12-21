#pragma once
#include <sys/random.h>
#include <sys/resource.h>
#define PRIuMAX "llu"
#define PRIdMAX "lld"
#define PRIxMAX "llx"
#define PRIoMAX "llo"
#define DT_LNK 10
#define POLLOUT 4
#define POLLERR 8
#define GIT_MAN_PATH "/usr/share/man"
#define GIT_INFO_PATH "/usr/share/info"
#define GIT_HTML_PATH "/usr/share/doc"
#define _IONBF 4
#define ITIMER_REAL 0
#define AF_INET 2
#define AF_INET6 23
#define IPPROTO_TCP 6
#define AI_CANONNAME 2
#define SOCK_STREAM 1
#define NI_NUMERICHOST 1
#define SOL_SOCKET 65535
#define SO_KEEPALIVE 8
#define SHUT_WR 1
#include <stdio.h>
#include <sys/types.h>
struct addrinfo {
    int ai_flags,ai_family,ai_socktype,ai_protocol;
    size_t ai_addrlen;
    char *ai_canonname;
    void *ai_addr;
    struct addrinfo *ai_next;
};
struct sockaddr_in { unsigned short sin_family,sin_port; };
struct sockaddr_in6 { unsigned short sin6_family,sin6_port; };
struct statvfs { unsigned long long f_flag,f_bavail,f_frsize,f_bsize; };
struct itimerval;
int setitimer(int,const struct itimerval *,struct itimerval *);
int chmod(const char *,mode_t);
int sscanf(const char *,const char *,...);
void setbuf(FILE *,char *);
int setvbuf(FILE *,char *,int,size_t);
int statvfs(const char *,struct statvfs *);
int setsid(void);
int shutdown(int,int);
int setsockopt(int,int,int,const void *,int);
int getaddrinfo(const char *,const char *,const struct addrinfo *,struct addrinfo **);
void freeaddrinfo(struct addrinfo *);
const char *gai_strerror(int);
int getnameinfo(const void *,size_t,char *,size_t,char *,size_t,int);
int socket(int,int,int);
int connect(int,const void *,size_t);
unsigned short htons(unsigned short);
unsigned short ntohs(unsigned short);
char *getpass(const char *);
