#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include "libc/stdio.h"

static int copy(int fd,const char *data,size_t size)
{
    while(size){
        ssize_t n=write(fd,data,size);
        if(n<=0) return -1;
        data+=n;
        size-=(size_t)n;
    }
    return 0;
}

static int tee(char **a)
{
    int fds[30]={1},count=1,rc=0;
    int append=*a && !strcmp(*a,"-a");
    if(append) a++;
    if(*a && !strcmp(*a,"--")) a++;
    for(;*a;a++){
        if(count==30) return 1;
        int fd=open(*a,O_WRONLY|O_CREAT|(append?O_APPEND:O_TRUNC),0666);
        if(fd<0){perror(*a);rc=1;}
        else fds[count++]=fd;
    }
    char data[8192];
    ssize_t n;
    while((n=read(0,data,sizeof data))>0)
        for(int i=0;i<count;i++) if(copy(fds[i],data,(size_t)n)) rc=1;
    for(int i=1;i<count;i++) if(close(fds[i])) rc=1;
    return n<0 || rc;
}

static int seq(int argc,char **a)
{
    char *sep="\n";
    if(argc>=2 && !strcmp(*a,"-s")){sep=a[1];argc-=2;a+=2;}
    if(argc<1 || argc>3) return 2;
    long long v[3]={1,1,1};
    for(int i=0;i<argc;i++){
        char *end;
        v[i==argc-1?2:i]=strtoll(a[i],&end,10);
        if(!*a[i] || *end) return 2;
    }
    if(!v[1]) return 2;
    int first=1;
    for(long long j=v[0];v[1]>0?j<=v[2]:j>=v[2];){
        if(printf("%s%lld",first?"":sep,j)<0) return 1;
        first=0;
        if(__builtin_add_overflow(j,v[1],&j)) break;
    }
    return !first && putchar('\n')<0;
}

static int escape(const char **p)
{
    char c=*(*p)++;
    if(c=='n') return '\n';
    if(c=='r') return '\r';
    if(c=='t') return '\t';
    if(c=='e') return 27;
    if(c=='b') return '\b';
    if(c=='0'){
        int n=0;
        for(int i=0;i<3 && **p>='0' && **p<='7';i++) n=n*8+*(*p)++-'0';
        return n;
    }
    if(c!='\\') putchar('\\');
    return (unsigned char)c;
}

static int format(const char *fmt,char **a)
{
    char **before;
    do{
        before=a;
        const char *p=fmt;
        while(*p){
            int c=(unsigned char)*p++;
            if(c!='%'){putchar(c=='\\' && *p?escape(&p):c);continue;}
            if(*p=='%'){putchar('%');p++;continue;}
            char spec[32]="%";
            int k=1;
            while(*p && strchr("-+ 0#.123456789",*p)){
                if(k>=20) return 2;
                spec[k++]=*p++;
            }
            if(!*p || !strchr("scbdiuoxX",*p)) return 2;
            c=*p++;
            const char *v=*a?*a++:"";
            if(c=='b'){
                while(*v){
                    int ch=(unsigned char)*v++;
                    putchar(ch=='\\' && *v?escape(&v):ch);
                }
            }else if(c=='s' || c=='c'){
                spec[k]=(char)c;
                if(c=='s') printf(spec,v);
                else printf(spec,(unsigned char)*v);
            }else{
                spec[k++]='l';spec[k++]='l';spec[k]=(char)c;
                char *end;
                long long num=strtoll(v,&end,0);
                if(*end) return 1;
                if(c=='d' || c=='i') printf(spec,num);
                else printf(spec,(unsigned long long)num);
            }
        }
    }while(*a && a!=before);
    return ferror(stdout);
}

int main(int argc,char **argv)
{
    if(!strcmp(NX_NAME,"tee")) return tee(argv+1);
    if(!strcmp(NX_NAME,"seq")) return seq(argc-1,argv+1);
    if(!strcmp(NX_NAME,"printf")) return argc<2?2:format(argv[1],argv+2);
    static char line[65536];
    size_t n=0;
    if(argc==1) line[n++]='y';
    for(int i=1;i<argc;i++){
        size_t len=strlen(argv[i]);
        if(n+len+2>sizeof line) return 1;
        if(i>1) line[n++]=' ';
        memcpy(line+n,argv[i],len);
        n+=len;
    }
    line[n++]='\n';
    while(n<=2048){memcpy(line+n,line,n);n*=2;}
    while(!copy(1,line,n)){}
    return 1;
}
