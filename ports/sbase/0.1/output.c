#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include "libc/stdio.h"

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
    if(!strcmp(NX_NAME,"seq")) return seq(argc-1,argv+1);
    return argc<2?2:format(argv[1],argv+2);
}
