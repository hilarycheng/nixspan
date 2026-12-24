#include <errno.h>
static int unsupported(void){errno=ENOTSUP;return -1;}
int setsid(void){return unsupported();}
int socket(int d,int t,int p){return unsupported();}
int shutdown(int fd,int what){return unsupported();}
int setsockopt(int fd,int level,int key,const void *v,int n){return unsupported();}
int connect(int fd,const void *a,size_t len){return unsupported();}
char *getpass(const char *s){unsupported();return NULL;}
int sscanf(const char *s,const char *fmt,...){return unsupported();}
void setbuf(FILE *s,char *buf){if(buf) unsupported();}
int setvbuf(FILE *s,char *buf,int mode,size_t n){return mode==_IONBF?0:unsupported();}
