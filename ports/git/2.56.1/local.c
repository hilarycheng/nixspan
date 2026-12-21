#include <errno.h>
static int unsupported(void){errno=ENOTSUP;return -1;}
int chmod(const char *p,mode_t m){return unsupported();}
int statvfs(const char *p,struct statvfs *s){return unsupported();}
int setsid(void){return unsupported();}
int socket(int d,int t,int p){return unsupported();}
int shutdown(int fd,int what){return unsupported();}
int setsockopt(int fd,int level,int key,const void *v,int n){return unsupported();}
int connect(int fd,const void *a,size_t len){return unsupported();}
int getaddrinfo(const char *host,const char *port,const struct addrinfo *h,struct addrinfo **r)
{
    if(r) *r=NULL;
    return unsupported();
}
void freeaddrinfo(struct addrinfo *p){(void)p;}
const char *gai_strerror(int n){return "Networking unavailable";}
int getnameinfo(const void *p,size_t n,char *a,size_t z,char *b,size_t m,int f){return unsupported();}
unsigned short htons(unsigned short v){return __builtin_bswap16(v);}
unsigned short ntohs(unsigned short v){return __builtin_bswap16(v);}
char *getpass(const char *s){unsupported();return NULL;}
int sscanf(const char *s,const char *fmt,...){return unsupported();}
void setbuf(FILE *s,char *buf){if(buf) unsupported();}
int setvbuf(FILE *s,char *buf,int mode,size_t n){return mode==_IONBF?0:unsupported();}
