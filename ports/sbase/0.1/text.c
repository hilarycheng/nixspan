#include <unistd.h>
#include <string.h>
#include "libc/stdio.h"

#define IS(s) (!strcmp(NX_NAME,s))

static int base64(FILE *f,int decode,int wrap)
{
    const char *table="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned bits=0,n=0,pad=0,col=0;
    for(int c;(c=fgetc(f))!=EOF;){
        if(decode){
            if(c=='\r' || c=='\n') continue;
            if(c=='='){if(++pad>2) return 1;continue;}
            const char *p=strchr(table,c);
            if(!p || !c || pad) return 1;
            bits=bits*64+(unsigned)(p-table);
            n+=6;
            if(n>=8){n-=8;putchar((int)(bits>>n)&255);}
        }else{
            bits=bits*256+(unsigned)c;
            n+=8;
            while(n>=6){
                n-=6;
                putchar(table[(bits>>n)&63]);
                if(++col==(unsigned)wrap){putchar('\n');col=0;}
            }
        }
    }
    if(decode) return n!=pad*2;
    if(n){
        putchar(table[(bits<<(6-n))&63]);
        if(n==2) putchar('=');
        putchar('=');
        col++;
    }
    if(col && wrap) putchar('\n');
    return ferror(f) || ferror(stdout);
}

static int dump(FILE *f,int plain,int reverse)
{
    if(reverse){
        int a=-1;
        for(int c;(c=fgetc(f))!=EOF;){
            if(c==' ' || c=='\n' || c=='\r' || c=='\t') continue;
            c=c>='0' && c<='9'?c-'0':(c|32)>='a' && (c|32)<='f'?(c|32)-'a'+10:-1;
            if(c<0) return 1;
            if(a<0) a=c;
            else{putchar(a*16+c);a=-1;}
        }
        return a>=0;
    }
    unsigned char b[30];
    unsigned long long pos=0;
    size_t n;
    while((n=fread(b,1,plain?30:16,f))){
        if(!plain) printf(IS("od")?"%07llo":"%08llx:",pos);
        for(size_t i=0;i<n;i++){
            if(!plain && (IS("od") || !(i%2))) putchar(' ');
            printf("%02x",(unsigned)b[i]);
        }
        if(!plain && IS("xxd")){
            printf("%*s",42-(int)(n*2+(n+1)/2),"");
            for(size_t i=0;i<n;i++) putchar(b[i]>=32 && b[i]<127?b[i]:'.');
        }
        putchar('\n');
        pos+=n;
    }
    if(IS("od")) printf("%07llo\n",pos);
    return ferror(f);
}

typedef struct { char *s;size_t n; } Line;
static int lines(FILE *f,int all,const char *sep)
{
    Line *rows=NULL;
    size_t count=0,max=0,widths[128]={0};
    unsigned long long line=1;
    for(;;){
        size_t cap=0;
        char *s=NULL;
        ssize_t n=getline(&s,&cap,f);
        if(n<0){free(s);break;}
        if(IS("nl")){
            if(all || *s!='\n') printf("%6llu\t",line++);
            else fputs("       ",stdout);
            fwrite(s,1,(size_t)n,stdout);
            free(s);
            continue;
        }
        if(count==max){
            max=max?max*2:64;
            if(max>SIZE_MAX/sizeof(Line)) return 1;
            Line *p=realloc(rows,max*sizeof(Line));
            if(!p) return 1;
            rows=p;
        }
        if(IS("column")){
            while(n && (s[n-1]=='\n' || s[n-1]=='\r')) s[--n]=0;
            size_t col=0;
            for(char *p=s;*p;){
                p+=strspn(p,sep);
                if(!*p) break;
                size_t len=strcspn(p,sep);
                if(col==128 || len>100000) return 1;
                if(widths[col]<len) widths[col]=len;
                col++;p+=len;
            }
        }
        rows[count++]=(Line){s,(size_t)n};
    }
    for(size_t i=0;i<count;i++){
        Line r=rows[IS("tac")?count-i-1:i];
        if(IS("tac")) fwrite(r.s,1,r.n,stdout);
        else{
            size_t col=0;
            for(char *p=r.s;*p;){
                p+=strspn(p,sep);
                if(!*p) break;
                size_t len=strcspn(p,sep);
                char *next=p+len;
                next+=strspn(next,sep);
                fwrite(p,1,len,stdout);
                if(*next) printf("%*s",(int)(widths[col]-len+2),"");
                col++;p=next;
            }
            putchar('\n');
        }
        free(r.s);
    }
    free(rows);
    return ferror(f);
}

int main(int argc,char **argv)
{
    (void)argc;
    char **a=argv+1;
    int decode=0,plain=0,reverse=0,all=0,wrap=76;
    const char *sep=" \t";
    for(;*a && **a=='-' && (*a)[1];a++){
        char *v=*a;
        if(!strcmp(v,"--")){a++;break;}
        if(IS("base64") && (!strcmp(v,"-d") || !strcmp(v,"--decode"))) decode=1;
        else if(IS("base64") && (!strcmp(v,"-w0") || (!strcmp(v,"-w") && a[1] && !strcmp(a[1],"0")))){
            if(!v[2]) a++;
            wrap=0;
        }else if(IS("column") && !strcmp(v,"-t")) continue;
        else if(IS("column") && !strcmp(v,"-s") && a[1]) sep=*++a;
        else if(IS("nl") && !strcmp(v,"-ba")) all=1;
        else if(IS("xxd") && !strcmp(v,"-p")) plain=1;
        else if(IS("xxd") && !strcmp(v,"-r")) reverse=1;
        else if(IS("od") && !strcmp(v,"-tx1")) continue;
        else return 2;
    }
    if(reverse && !plain) return 2;
    if(*a && a[1]) return 2;
    FILE *f=!*a || !strcmp(*a,"-")?stdin:fopen(*a,"r");
    if(!f){perror(*a);return 1;}
    int rc=IS("base64")?base64(f,decode,wrap):
        IS("xxd") || IS("od")?dump(f,plain,reverse):lines(f,all,sep);
    if(ferror(f) || ferror(stdout)) rc=1;
    if(f!=stdin) fclose(f);
    return rc;
}
