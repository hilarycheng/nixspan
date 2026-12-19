#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

struct nx_stream {int fd,active,readable,writable,eof,error;};
static FILE streams[35]={
    {0,1,1,0,0,0},{1,1,0,1,0,0},{2,1,0,1,0,0}
};
FILE *const stdin=&streams[0];
FILE *const stdout=&streams[1];
FILE *const stderr=&streams[2];

void perror(const char *prefix)
{
    int code=errno;
    if(prefix && *prefix) fprintf(stderr,"%s: ",prefix);
    fprintf(stderr,"%s\n",strerror(code));
    errno=code;
}

static int mode_flags(const char *mode)
{
    if(!mode || (*mode!='r' && *mode!='w' && *mode!='a')) return -1;
    char first=*mode++;
    int binary=0,plus=0,exclusive=0;
    for(;*mode;mode++){
        if(*mode=='b' && !binary) binary=1;
        else if(*mode=='+' && !plus) plus=1;
        else if(*mode=='x' && first=='w' && !exclusive) exclusive=1;
        else return -1;
    }
    int flags=plus?O_RDWR:first=='r'?O_RDONLY:O_WRONLY;
    if(first=='w') flags|=O_CREAT|O_TRUNC;
    if(first=='a') flags|=O_CREAT|O_APPEND;
    if(exclusive) flags|=O_EXCL;
    return flags;
}

static FILE *attach(int fd,int flags)
{
    for(size_t i=3;i<sizeof streams/sizeof streams[0];i++){
        FILE *s=&streams[i];
        if(s->active) continue;
        s->fd=fd;
        s->active=1;
        s->readable=(flags&O_ACCMODE)!=O_WRONLY;
        s->writable=(flags&O_ACCMODE)!=O_RDONLY;
        s->eof=s->error=0;
        return s;
    }
    errno=EMFILE;
    return NULL;
}

FILE *fdopen(int fd,const char *mode)
{
    int flags=mode_flags(mode);
    if(flags<0 || (flags&O_EXCL)){errno=EINVAL;return NULL;}
    int actual=fcntl(fd,F_GETFL);
    if(actual<0) return NULL;
    if(((actual&O_ACCMODE)!=O_RDWR && (actual&O_ACCMODE)!=(flags&O_ACCMODE)) ||
       ((flags&O_APPEND) && !(actual&O_APPEND))){errno=EINVAL;return NULL;}
    return attach(fd,flags);
}

FILE *fopen(const char *name,const char *mode)
{
    int flags=mode_flags(mode);
    if(flags<0){errno=EINVAL;return NULL;}
    int fd=open(name,flags,0666);
    if(fd<0) return NULL;
    FILE *s=attach(fd,flags);
    if(!s) close(fd);
    return s;
}

int fileno(FILE *s)
{
    if(!s || !s->active){errno=EBADF;return -1;}
    return s->fd;
}

int fclose(FILE *s)
{
    int fd=fileno(s);
    if(fd<0) return EOF;
    s->active=0;
    return close(fd)?EOF:0;
}

int fflush(FILE *s){return s && fileno(s)<0?EOF:0;}
int feof(FILE *s){return s->eof;}
int ferror(FILE *s){return s->error;}
void clearerr(FILE *s){s->eof=s->error=0;}

int fseek(FILE *s,long offset,int origin)
{
    if(fileno(s)<0 || lseek(s->fd,offset,origin)<0) return -1;
    s->eof=0;
    return 0;
}

long ftell(FILE *s)
{
    if(fileno(s)<0) return -1;
    off_t pos=lseek(s->fd,0,SEEK_CUR);
    if(pos>LONG_MAX){errno=EOVERFLOW;return -1;}
    return (long)pos;
}

void rewind(FILE *s){fseek(s,0,SEEK_SET);clearerr(s);}

static size_t transfer(FILE *s,void *buf,size_t size,size_t count,int output)
{
    if(!size || !count || fileno(s)<0) return 0;
    if(count>PTRDIFF_MAX/size || !buf || !(output?s->writable:s->readable)){
        s->error=1;
        errno=count>PTRDIFF_MAX/size?EOVERFLOW:!buf?EFAULT:EBADF;
        return 0;
    }
    if(!output && s->eof) return 0;
    size_t total=size*count,done=0;
    while(done<total){
        unsigned char *p=(unsigned char *)buf+done;
        ssize_t n=output?write(s->fd,p,total-done):read(s->fd,p,total-done);
        if(n<=0){
            if(!n && !output) s->eof=1;
            else {s->error=1;if(!n) errno=EIO;}
            break;
        }
        done+=(size_t)n;
    }
    return done/size;
}

size_t fread(void *p,size_t size,size_t n,FILE *s){return transfer(s,p,size,n,0);}
size_t fwrite(const void *p,size_t size,size_t n,FILE *s){return transfer(s,(void *)p,size,n,1);}
int fgetc(FILE *s)
{
    unsigned char c;
    return fread(&c,1,1,s)==1?c:EOF;
}
int fputc(int c,FILE *s)
{
    unsigned char b=(unsigned char)c;
    return fwrite(&b,1,1,s)==1?b:EOF;
}
int getchar(void){return fgetc(stdin);}
int getc(FILE *s){return fgetc(s);}
int putc(int c,FILE *s){return fputc(c,s);}
int putchar(int c){return fputc(c,stdout);}

char *fgets(char *p,int cap,FILE *s)
{
    if(!p || cap<=0){errno=EINVAL;return NULL;}
    int i=0;
    while(i<cap-1){
        int c=fgetc(s);
        if(c==EOF){
            if(!i || s->error) return NULL;
            break;
        }
        p[i++]=(char)c;
        if(c=='\n') break;
    }
    p[i]=0;
    return p;
}

int fputs(const char *p,FILE *s)
{
    size_t len=strlen(p);
    return fwrite(p,1,len,s)==len?0:EOF;
}
int puts(const char *p){return fputs(p,stdout)==EOF?EOF:putchar('\n');}

ssize_t getline(char **restrict line,size_t *restrict capacity,FILE *restrict stream)
{
    if(!line || !capacity || !stream){errno=EINVAL;return -1;}
    size_t n=0;
    for(;;){
        if(n>(size_t)PTRDIFF_MAX-2){stream->error=1;errno=EOVERFLOW;return -1;}
        if(!*line || *capacity<n+2){
            size_t size=128;
            if(n) size=n+1>(size_t)PTRDIFF_MAX/2?(size_t)PTRDIFF_MAX:2*(n+1);
            char *p=realloc(*line,size);
            if(!p){stream->error=1;return -1;}
            *line=p;
            *capacity=size;
        }
        int c=fgetc(stream);
        if(c==EOF){
            if(!n || ferror(stream)) return -1;
            break;
        }
        (*line)[n++]=(char)c;
        if(c=='\n') break;
    }
    (*line)[n]=0;
    return (ssize_t)n;
}
