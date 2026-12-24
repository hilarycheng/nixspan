#include <errno.h>
static int unsupported(void){errno=ENOTSUP;return -1;}
int setsid(void){return unsupported();}
char *getpass(const char *s){unsupported();return NULL;}
int sscanf(const char *s,const char *fmt,...){return unsupported();}
void setbuf(FILE *s,char *buf){if(buf) unsupported();}
int setvbuf(FILE *s,char *buf,int mode,size_t n){return mode==_IONBF?0:unsupported();}
