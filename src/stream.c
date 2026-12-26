#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

int rt_is_regular(int);
void *rt_pipe_handle(int);

struct nx_stream {
    int fd,active,readable,writable,eof,error;
    const unsigned char *memory;
    unsigned char *buffer;
    /* A single byte of pushback never writes into the caller's fmemopen buffer. */
    unsigned char pending,byte,last_write,mode,borrowed;
    size_t pos,end,capacity,out;
    unsigned locks;
};
static FILE streams[35]={
    {.fd=0,.active=1,.readable=1},
    {.fd=1,.active=1,.writable=1},
    {.fd=2,.active=1,.writable=1,.mode=_IONBF}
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
        *s=(FILE){.fd=fd,.active=1};
        s->readable=(flags&O_ACCMODE)!=O_WRONLY;
        s->writable=(flags&O_ACCMODE)!=O_RDONLY;
        return s;
    }
    errno=EMFILE;
    return NULL;
}

FILE *fmemopen(void *restrict data,size_t size,const char *restrict mode)
{
    if(!data || size>PTRDIFF_MAX || mode_flags(mode)!=O_RDONLY){
        errno=EINVAL;
        return NULL;
    }
    FILE *s=attach(-1,O_RDONLY);
    if(s){s->memory=data;s->end=size;}
    return s;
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

static int active(FILE *s)
{
    if(!s || !s->active){errno=EBADF;return 0;}
    return 1;
}

FILE *freopen(const char *restrict name,const char *restrict mode,FILE *restrict s)
{
    if(!active(s)) return NULL;
    int fd=s->fd,flags=mode_flags(mode);
    if(!name || flags<0 || s->memory){
        fclose(s);
        errno=EINVAL;
        return NULL;
    }
    if(s->out && fflush(s)){
        int saved=errno;
        fclose(s);
        errno=saved;
        return NULL;
    }
    int replacement=open(name,flags,0666);
    if(replacement<0 || dup2(replacement,fd)<0){
        int saved=errno;
        if(replacement>=0) close(replacement);
        fclose(s);
        errno=saved;
        return NULL;
    }
    if(replacement!=fd) close(replacement);
    if(!s->borrowed) free(s->buffer);
    *s=(FILE){.fd=fd,.active=1,.readable=(flags&O_ACCMODE)!=O_WRONLY,
              .writable=(flags&O_ACCMODE)!=O_RDONLY};
    return s;
}

void flockfile(FILE *s)
{
    if(!active(s)) return;
    if(s->locks==UINT_MAX) abort();
    s->locks++;
}
void funlockfile(FILE *s)
{
    if(!active(s)) return;
    if(!s->locks){errno=EINVAL;return;}
    s->locks--;
}

int fileno(FILE *s)
{
    if(!active(s) || s->memory){errno=EBADF;return -1;}
    return s->fd;
}

int fclose(FILE *s)
{
    if(!active(s)) return EOF;
    int rc=fflush(s);
    s->active=0;
    if(!s->borrowed) free(s->buffer);
    s->buffer=NULL;
    if(!s->memory && close(s->fd)) return EOF;
    return rc;
}

/* On error the prefix already written must never be replayed. Keep only
   the unwritten bytes for an explicit retry, or discard them at close. */
static int drain(FILE *s)
{
    size_t done=0;
    while(done<s->out){
        ssize_t n=write(s->fd,s->buffer+done,s->out-done);
        if(n<=0){
            if(n<0 && errno==EINTR) continue;
            if(!n) errno=EIO;
            s->error=1;
            s->out-=done;
            if(done) memmove(s->buffer,s->buffer+done,s->out);
            return EOF;
        }
        done+=(size_t)n;
    }
    s->out=0;
    return 0;
}

static int flush_outputs(int lines_only)
{
    int failed=0;
    for(size_t i=0;i<sizeof streams/sizeof streams[0];i++){
        FILE *s=&streams[i];
        if(s->active && s->out && (!lines_only || s->mode==_IOLBF) && drain(s))
            failed=errno;
    }
    if(failed){errno=failed;return EOF;}
    return 0;
}

void rt_stdio_finish(void)
{
    /* Called after atexit handlers. _exit and exec never drain stdio. */
    fflush(NULL);
    for(size_t i=0;i<sizeof streams/sizeof streams[0];i++){
        FILE *s=&streams[i];
        if(s->active && !s->borrowed) free(s->buffer);
        s->buffer=NULL;
    }
}

int fflush(FILE *s)
{
    if(!s) return flush_outputs(0);
    if(!active(s)) return EOF;
    if(s->out) return drain(s);
    if(s->memory){
        if(s->pending && s->pos){s->pos--;s->pending=0;}
    }else if((s->pending || s->pos<s->end) && rt_is_regular(s->fd)){
        off_t unread=(off_t)(s->end-s->pos)+s->pending;
        if(lseek(s->fd,-unread,SEEK_CUR)<0){s->error=1;return EOF;}
        s->pending=0;
        s->pos=s->end=0;
    }
    return 0;
}
int fpurge(FILE *s)
{
    if(!active(s)) return EOF;
    s->out=0;
    s->pending=0;
    if(!s->memory) s->pos=s->end=0;
    return 0;
}
int feof(FILE *s){return s->eof;}
int ferror(FILE *s){return s->error;}
void clearerr(FILE *s){s->eof=s->error=0;}

int fseeko(FILE *s,off_t offset,int origin)
{
    if(!active(s)) return -1;
    if(s->out && drain(s)) return -1;
    /* In SEEK_CUR the descriptor has already read past any buffered bytes.
       Check before subtracting, including an ungetc at INT64_MIN. */
    if(origin==SEEK_CUR){
        off_t unread=s->pending;
        if(!s->memory) unread+=(off_t)(s->end-s->pos);
        if(offset<INT64_MIN+unread){errno=EOVERFLOW;return -1;}
        offset-=unread;
    }
    if(s->memory){
        if(origin!=SEEK_CUR && origin!=SEEK_END && origin!=SEEK_SET){errno=EINVAL;return -1;}
        size_t base=origin==SEEK_CUR?s->pos:origin==SEEK_END?s->end:0;
        if(offset< -(off_t)base || offset>(off_t)(s->end-base)){errno=EINVAL;return -1;}
        s->pos=(size_t)((off_t)base+offset);
    }else{
        if(lseek(s->fd,offset,origin)<0) return -1;
        s->pos=s->end=0;
    }
    s->pending=0;
    s->eof=0;
    return 0;
}

int fseek(FILE *s,long offset,int origin){return fseeko(s,offset,origin);}

off_t ftello(FILE *s)
{
    if(!active(s)) return -1;
    if(s->out && (fcntl(s->fd,F_GETFL)&O_APPEND) && drain(s)) return -1;
    off_t pos=s->memory?(off_t)s->pos:lseek(s->fd,0,SEEK_CUR);
    if(pos<0) return -1;
    if(!s->memory) pos-=(off_t)(s->end-s->pos);
    if(s->out){
        if(s->out>(size_t)(INT64_MAX-pos)){errno=EOVERFLOW;return -1;}
        return pos+(off_t)s->out;
    }
    if(pos<s->pending){errno=EINVAL;return -1;}
    return pos-s->pending;
}

long ftell(FILE *s)
{
    off_t pos=ftello(s);
    if(pos>LONG_MAX){errno=EOVERFLOW;return -1;}
    return (long)pos;
}

void rewind(FILE *s){fseek(s,0,SEEK_SET);clearerr(s);}

int setvbuf(FILE *s,char *buf,int mode,size_t size)
{
    if(!active(s)) return -1;
    if(s->memory || (mode!=_IONBF && mode!=_IOLBF && mode!=_IOFBF) ||
       (mode!=_IONBF && ((buf && !size) || size>PTRDIFF_MAX))){
        errno=EINVAL;
        return -1;
    }
    if(fflush(s)) return -1;
    if(s->pending || s->pos<s->end){errno=EINVAL;return -1;}
    if(!s->borrowed) free(s->buffer);
    s->mode=(unsigned char)mode;
    s->buffer=mode==_IONBF?NULL:(unsigned char *)buf;
    s->borrowed=s->buffer!=NULL;
    s->capacity=mode==_IONBF?1:(size?size:BUFSIZ);
    s->pos=s->end=0;
    return 0;
}

void setbuf(FILE *s,char *buffer)
{
    setvbuf(s,buffer,buffer?_IOFBF:_IONBF,BUFSIZ);
}

static void configure(FILE *s)
{
    if(!s->mode){
        int saved=errno;
        s->mode=isatty(s->fd)?_IOLBF:_IOFBF;
        errno=saved;
    }
    if(!s->capacity) s->capacity=s->mode==_IONBF?1:BUFSIZ;
}

static int reserve(FILE *s)
{
    if(!s->buffer) s->buffer=malloc(s->capacity);
    if(s->buffer) return 0;
    s->error=1;
    return -1;
}

static ssize_t input(FILE *s,void *buf,size_t size)
{
    configure(s);
    if(s->mode!=_IOFBF) flush_outputs(1);
    return read(s->fd,buf,size);
}

static int refill(FILE *s)
{
    if(!s->memory){
        if(s->out && drain(s)) return -1;
        configure(s);
        if(reserve(s)) return -1;
        ssize_t n=input(s,s->buffer,s->writable?1:s->capacity);
        if(n<0){s->error=1;return -1;}
        s->pos=0;
        s->end=(size_t)n;
        if(n) return 1;
    }
    s->eof=1;
    return 0;
}

static size_t transfer(FILE *s,void *buf,size_t size,size_t count,int output)
{
    if(!size || !count || !active(s)) return 0;
    if(count>PTRDIFF_MAX/size || !buf || !(output?s->writable:s->readable)){
        s->error=1;
        errno=count>PTRDIFF_MAX/size?EOVERFLOW:!buf?EFAULT:EBADF;
        return 0;
    }
    if(output){
        if((s->pending || s->pos<s->end) && fflush(s)) return 0;
        s->pos=s->end=s->pending=0;
        configure(s);
    }else if(s->out && drain(s)) return 0;
    s->last_write=(unsigned char)output;
    if(!output && s->eof) return 0;
    size_t total=size*count,done=0;
    if(!output && s->pending){
        ((unsigned char *)buf)[done++]=s->byte;
        s->pending=0;
    }
    while(done<total){
        unsigned char *p=(unsigned char *)buf+done;
        size_t left=total-done;
        if(!output){
            if(s->pos<s->end){
                size_t take=s->end-s->pos;
                if(take>left) take=left;
                memcpy(p,(s->memory?s->memory:s->buffer)+s->pos,take);
                s->pos+=take;
                done+=take;
                continue;
            }
            if(s->memory){s->eof=1;break;}
            if(!s->writable && s->mode!=_IONBF && left<(s->capacity?s->capacity:BUFSIZ) && rt_is_regular(s->fd)){
                if(refill(s)<=0) break;
                continue;
            }
        }
        /* A large full-buffered transfer can use the caller's bytes directly. */
        if(output && s->mode!=_IONBF &&
           (s->out || s->mode==_IOLBF || left<s->capacity)){
            if(s->out==s->capacity && drain(s)) break;
            if(reserve(s)) break;
            size_t n=s->capacity-s->out;
            if(n>left) n=left;
            const unsigned char *lf=s->mode==_IOLBF?memchr(p,'\n',n):NULL;
            if(lf) n=(size_t)(lf-p)+1;
            memcpy(s->buffer+s->out,p,n);
            s->out+=n;
            if((lf || s->out==s->capacity) && drain(s)) break;
            done+=n;
            continue;
        }
        ssize_t n=output?write(s->fd,p,left):input(s,p,left);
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
int ungetc(int c,FILE *s)
{
    if(c==EOF || !active(s) || s->pending) return EOF;
    if(!s->readable){errno=EBADF;return EOF;}
    if(s->out && drain(s)) return EOF;
    s->pending=1;
    s->byte=(unsigned char)c;
    s->eof=0;
    return s->byte;
}
int fgetc(FILE *s)
{
    if(!active(s)) return EOF;
    if(!s->pending && s->pos<s->end)
        return (s->memory?s->memory:s->buffer)[s->pos++];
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
    if(!active(s)) return NULL;
    size_t i=0,limit=(size_t)cap-1;
    while(i<limit){
        /* Read ahead on byte pipes like getline. Leave console, update and
           unbuffered streams on their existing single-byte path. */
        if(!s->pending && s->pos==s->end && !s->eof && s->readable &&
           !s->writable && s->mode!=_IONBF && !s->memory && rt_pipe_handle(s->fd)){
            if(refill(s)<0) return NULL;
        }
        if(s->pending || s->pos==s->end){
            int c=fgetc(s);
            if(c==EOF){
                if(!i || s->error) return NULL;
                break;
            }
            p[i++]=(char)c;
            if(c=='\n') break;
            continue;
        }
        const unsigned char *src=(s->memory?s->memory:s->buffer)+s->pos;
        size_t n=s->end-s->pos;
        if(n>limit-i) n=limit-i;
        const unsigned char *lf=memchr(src,'\n',n);
        if(lf) n=(size_t)(lf-src)+1;
        memcpy(p+i,src,n);
        s->pos+=n;
        i+=n;
        if(lf) break;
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

ssize_t getdelim(char **restrict line,size_t *restrict capacity,int delim,FILE *restrict s)
{
    if(!line || !capacity || !s){errno=EINVAL;return -1;}
    if(!active(s)) return -1;
    if(!s->readable){s->error=1;errno=EBADF;return -1;}
    if(s->eof) return -1;
    size_t n=0;
    for(;;){
        if(!s->pending && s->pos==s->end){
            int rc=refill(s);
            if(rc<0 || (!rc && !n)) return -1;
            if(!rc) break;
        }
        const unsigned char *p=s->pending?&s->byte:(s->memory?s->memory:s->buffer)+s->pos;
        size_t amount=s->pending?1:s->end-s->pos;
        const unsigned char *lf=memchr(p,delim,amount);
        if(lf) amount=(size_t)(lf-p)+1;
        if(amount>(size_t)PTRDIFF_MAX-1-n){s->error=1;errno=EOVERFLOW;return -1;}
        size_t need=n+amount+1;
        if(!*line || *capacity<need){
            size_t size=128;
            while(size<need) size=size>(size_t)PTRDIFF_MAX/2?need:size*2;
            char *larger=realloc(*line,size);
            if(!larger){s->error=1;return -1;}
            *line=larger;
            *capacity=size;
        }
        memcpy(*line+n,p,amount);
        if(s->pending) s->pending=0;
        else s->pos+=amount;
        n+=amount;
        if(lf) break;
    }
    (*line)[n]=0;
    return (ssize_t)n;
}

ssize_t getline(char **restrict line,size_t *restrict capacity,FILE *restrict s)
{
    return getdelim(line,capacity,'\n',s);
}

_Bool fwriting(FILE *s)
{
    return s->writable && (!s->readable || s->last_write);
}

size_t freadahead(FILE *s)
{
    return active(s) && s->readable?s->pending+s->end-s->pos:0;
}

const char *freadptr(FILE *s,size_t *size)
{
    if(!freadahead(s)) return NULL;
    if(s->pending){*size=1;return (const char *)&s->byte;}
    *size=s->end-s->pos;
    return (const char *)(s->memory?s->memory:s->buffer)+s->pos;
}

int freadseek(FILE *s,size_t count)
{
    if(!active(s) || !s->readable){errno=EBADF;return -1;}
    if(s->pending && count){s->pending=0;count--;}
    while(count){
        if(s->pos==s->end){
            int result=refill(s);
            if(result<=0) return result;
        }
        size_t take=s->end-s->pos;
        if(take>count) take=count;
        s->pos+=take;
        count-=take;
    }
    return 0;
}
