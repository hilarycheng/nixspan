#include <unistd.h>
#include <string.h>
#include "libc/stdio.h"

typedef struct { char *s;size_t n; } Line;
static int lines(FILE *f,const char *sep)
{
    Line *rows=NULL;
    size_t count=0,max=0,widths[128]={0};
    for(;;){
        size_t cap=0;
        char *s=NULL;
        ssize_t n=getline(&s,&cap,f);
        if(n<0){free(s);break;}
        if(count==max){
            max=max?max*2:64;
            if(max>SIZE_MAX/sizeof(Line)) return 1;
            Line *p=realloc(rows,max*sizeof(Line));
            if(!p) return 1;
            rows=p;
        }
        {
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
        Line r=rows[i];
        {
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
    const char *sep=" \t";
    for(;*a && **a=='-' && (*a)[1];a++){
        char *v=*a;
        if(!strcmp(v,"--")){a++;break;}
        if(!strcmp(v,"-t")) continue;
        else if(!strcmp(v,"-s") && a[1]) sep=*++a;
        else return 2;
    }
    if(*a && a[1]) return 2;
    FILE *f=!*a || !strcmp(*a,"-")?stdin:fopen(*a,"r");
    if(!f){perror(*a);return 1;}
    int rc=lines(f,sep);
    if(ferror(f) || ferror(stdout)) rc=1;
    if(f!=stdin) fclose(f);
    return rc;
}
