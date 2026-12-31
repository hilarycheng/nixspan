#include <arpa/inet.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int rt_resolve_host(const char *,unsigned char *);

int h_errno;

/* Legacy IPv4 callers borrow the answer until the next lookup in this
   process. Keep no socket, resolver reply or heap allocation between calls. */
struct hostent *gethostbyname(const char *name)
{
    static struct hostent answer;
    static char host[256],*aliases[1],*list[65];
    static struct in_addr addresses[64];
    if(!name || !*name || strlen(name)>=sizeof host){
        h_errno=HOST_NOT_FOUND;
        return NULL;
    }
    memmove(host,name,strlen(name)+1);
    unsigned n=0;
    if(inet_aton(host,addresses)) n=1;
    else{
        struct addrinfo *ai,hints={.ai_family=AF_INET};
        int rc=getaddrinfo(host,NULL,&hints,&ai);
        if(rc){
            h_errno=rc==EAI_AGAIN?TRY_AGAIN:rc==EAI_NONAME?HOST_NOT_FOUND:NO_RECOVERY;
            return NULL;
        }
        for(struct addrinfo *p=ai;p && n<64;p=p->ai_next){
            if(p->ai_family==AF_INET && p->ai_addrlen>=sizeof(struct sockaddr_in))
                addresses[n++]=((struct sockaddr_in *)p->ai_addr)->sin_addr;
        }
        freeaddrinfo(ai);
        if(!n){h_errno=NO_DATA;return NULL;}
    }
    for(unsigned i=0;i<n;i++) list[i]=(char *)&addresses[i];
    list[n]=NULL;
    aliases[0]=NULL;
    answer=(struct hostent){host,aliases,AF_INET,sizeof addresses[0],list};
    h_errno=0;
    return &answer;
}

const char *gai_strerror(int code)
{
    static const char *const errors[]={"Success","Temporary resolver failure","Invalid flags",
        "Unsupported family","Out of memory","Name not found","Unknown service",
        "Unsupported socket type","Buffer too small","Permanent resolver failure","System error"};
    return (unsigned)code<sizeof errors/sizeof *errors?errors[code]:"Unknown resolver error";
}

void freeaddrinfo(struct addrinfo *a)
{
    while(a){
        struct addrinfo *next=a->ai_next;
        free(a->ai_canonname);
        free(a);
        a=next;
    }
}

struct servent *getservbyname(const char *name,const char *protocol)
{
    static struct servent entry;
    static char *aliases[]={NULL};
    static const struct {char *name;unsigned short port;} services[]={
        {"ssh",22},{"http",80},{"https",443},{"git",9418}
    };
    if(!name || (protocol && strcmp(protocol,"tcp"))) return NULL;
    for(unsigned i=0;i<sizeof services/sizeof *services;i++){
        if(!strcmp(name,services[i].name)){
            entry=(struct servent){services[i].name,aliases,htons(services[i].port),"tcp"};
            return &entry;
        }
    }
    return NULL;
}

static int service_port(const char *s)
{
    if(!s) return 0;
    if(!*s) return -1;
    int port=0;
    while(*s){
        if(*s<'0' || *s>'9') return -1;
        port=10*port+(*s++-'0');
        if(port>65535) return -1;
    }
    return port;
}

int getaddrinfo(const char *name,const char *service,const struct addrinfo *h,struct addrinfo **out)
{
    const struct addrinfo zero={0};
    if(!h) h=&zero;
    *out=NULL;
    if((!name && !service) || (name && !*name)) return EAI_NONAME;
    if(h->ai_flags&~(AI_PASSIVE|AI_CANONNAME|AI_NUMERICHOST|AI_NUMERICSERV)) return EAI_BADFLAGS;
    if(h->ai_family && h->ai_family!=AF_INET && h->ai_family!=AF_INET6) return EAI_FAMILY;
    int udp=h->ai_socktype==SOCK_DGRAM || h->ai_protocol==IPPROTO_UDP;
    if((h->ai_socktype && h->ai_socktype!=(udp?SOCK_DGRAM:SOCK_STREAM)) ||
       (h->ai_protocol && h->ai_protocol!=(udp?IPPROTO_UDP:IPPROTO_TCP))) return EAI_SOCKTYPE;
    int port=service_port(service);
    if(port<0 && !(h->ai_flags&AI_NUMERICSERV)){
        struct servent *service_entry=getservbyname(service,udp?"udp":"tcp");
        if(service_entry) port=ntohs((uint16_t)service_entry->s_port);
    }
    if(port<0) return EAI_SERVICE;
    unsigned char buf[1+64*17]={1,4};
    if(!name){
        buf[0]=2;
        buf[18]=6;
        if(!(h->ai_flags&AI_PASSIVE)){
            buf[2]=127;
            buf[5]=buf[34]=1;
        }
    }else if(inet_pton(AF_INET6,name,buf+2)==1) buf[1]=6;
    else if(inet_pton(AF_INET,name,buf+2)!=1){
        if((h->ai_flags&AI_NUMERICHOST) || strlen(name)>255) return EAI_NONAME;
        if(rt_resolve_host(name,buf)) return EAI_AGAIN;
    }
    struct addrinfo **tail=out;
    for(unsigned i=0;i<buf[0];i++){
        const unsigned char *record=buf+1+i*17;
        int family=record[0]==4?AF_INET:AF_INET6;
        if(h->ai_family && h->ai_family!=family) continue;
        struct addrinfo *a=calloc(1,sizeof *a+sizeof(struct sockaddr_storage));
        if(!a){freeaddrinfo(*out);*out=NULL;return EAI_MEMORY;}
        *tail=a;
        tail=&a->ai_next;
        a->ai_family=family;
        a->ai_protocol=udp?IPPROTO_UDP:IPPROTO_TCP;
        a->ai_socktype=udp?SOCK_DGRAM:SOCK_STREAM;
        a->ai_addr=(struct sockaddr *)(a+1);
        if(family==AF_INET){
            struct sockaddr_in *v=(void *)a->ai_addr;
            a->ai_addrlen=sizeof *v;
            v->sin_family=AF_INET;
            v->sin_port=htons(port);
            memcpy(&v->sin_addr,record+1,4);
        }else{
            struct sockaddr_in6 *v=(void *)a->ai_addr;
            a->ai_addrlen=sizeof *v;
            v->sin6_family=AF_INET6;
            v->sin6_port=htons(port);
            memcpy(&v->sin6_addr,record+1,16);
        }
    }
    if(!*out) return EAI_NONAME;
    if(name && (h->ai_flags&AI_CANONNAME)){
        (*out)->ai_canonname=strdup(name);
        if(!(*out)->ai_canonname){freeaddrinfo(*out);*out=NULL;return EAI_MEMORY;}
    }
    return 0;
}

int getnameinfo(const struct sockaddr *sa,socklen_t len,char *host,socklen_t hlen,
                char *service,socklen_t slen,int flags)
{
    if(flags&~(NI_NUMERICHOST|NI_NUMERICSERV|NI_NAMEREQD)) return EAI_BADFLAGS;
    if((flags&NI_NAMEREQD) && !(flags&NI_NUMERICHOST)) return EAI_NONAME;
    if(!sa || len<sizeof(sa->sa_family)) return EAI_FAMILY;
    const void *address;
    unsigned port;
    if(sa->sa_family==AF_INET && len>=sizeof(struct sockaddr_in)){
        const struct sockaddr_in *v=(const void *)sa;
        address=&v->sin_addr;
        port=ntohs(v->sin_port);
    }else if(sa->sa_family==AF_INET6 && len>=sizeof(struct sockaddr_in6)){
        const struct sockaddr_in6 *v=(const void *)sa;
        address=&v->sin6_addr;
        port=ntohs(v->sin6_port);
    }else return EAI_FAMILY;
    if(host && !inet_ntop(sa->sa_family,address,host,hlen)) return EAI_OVERFLOW;
    if(service && (unsigned)snprintf(service,slen,"%u",port)>=slen) return EAI_OVERFLOW;
    return 0;
}

/* Address lookups do not authenticate SSHFP. Never synthesize a DNSSEC result. */
int getrrsetbyname(const char *name,unsigned cls,unsigned type,unsigned flags,struct rrsetinfo **out)
{
    if(!out) return ERRSET_INVAL;
    *out=NULL;
    if(!name || !*name || cls!=1 || type!=44 || flags) return ERRSET_INVAL;
    return ERRSET_FAIL;
}
void freerrset(struct rrsetinfo *info){free(info);}
