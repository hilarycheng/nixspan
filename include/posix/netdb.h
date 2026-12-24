#pragma once
#include <sys/socket.h>

struct addrinfo {
    int ai_flags,ai_family,ai_socktype,ai_protocol;
    socklen_t ai_addrlen;
    char *ai_canonname;
    struct sockaddr *ai_addr;
    struct addrinfo *ai_next;
};
#define AI_PASSIVE 1
#define AI_CANONNAME 2
#define AI_NUMERICHOST 4
#define AI_NUMERICSERV 8
#define NI_NUMERICHOST 1
#define NI_NUMERICSERV 2
#define NI_NAMEREQD 4
#define NI_MAXHOST 1025
#define NI_MAXSERV 32
#define EAI_AGAIN 1
#define EAI_BADFLAGS 2
#define EAI_FAMILY 3
#define EAI_MEMORY 4
#define EAI_NONAME 5
#define EAI_SERVICE 6
#define EAI_SOCKTYPE 7
#define EAI_OVERFLOW 8
int getaddrinfo(const char *,const char *,const struct addrinfo *,struct addrinfo **);
void freeaddrinfo(struct addrinfo *);
const char *gai_strerror(int);
int getnameinfo(const struct sockaddr *,socklen_t,char *,socklen_t,char *,socklen_t,int);
struct servent {char *s_name, **s_aliases; int s_port; char *s_proto;};
struct servent *getservbyname(const char *,const char *);
