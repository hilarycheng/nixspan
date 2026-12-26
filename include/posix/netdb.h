#pragma once
#include <sys/socket.h>

struct hostent {
    char *h_name,**h_aliases;
    int h_addrtype,h_length;
    char **h_addr_list;
};
#define h_addr h_addr_list[0]
#define HOST_NOT_FOUND 1
#define TRY_AGAIN 2
#define NO_RECOVERY 3
#define NO_DATA 4
extern int h_errno;
struct hostent *gethostbyname(const char *);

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
#define EAI_FAIL 9
#define EAI_SYSTEM 10
int getaddrinfo(const char *,const char *,const struct addrinfo *,struct addrinfo **);
void freeaddrinfo(struct addrinfo *);
const char *gai_strerror(int);
int getnameinfo(const struct sockaddr *,socklen_t,char *,socklen_t,char *,socklen_t,int);
struct servent {char *s_name, **s_aliases; int s_port; char *s_proto;};
struct servent *getservbyname(const char *,const char *);

#define ERRSET_SUCCESS 0
#define ERRSET_NOMEMORY 1
#define ERRSET_FAIL 2
#define ERRSET_INVAL 3
#define ERRSET_NONAME 4
#define ERRSET_NODATA 5
#define RRSET_VALIDATED 1
struct rdatainfo {unsigned rdi_length; unsigned char *rdi_data;};
struct rrsetinfo { unsigned rri_flags,rri_rdclass,rri_rdtype,rri_ttl,rri_nrdatas,rri_nsigs; char *rri_name;struct rdatainfo *rri_rdatas,*rri_sigs; };
int getrrsetbyname(const char*,unsigned,unsigned,unsigned,struct rrsetinfo**);
void freerrset(struct rrsetinfo*);
