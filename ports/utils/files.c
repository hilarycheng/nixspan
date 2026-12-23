#include "internal.h"
#include <sys/stat.h>
#include <dirent.h>
#include <fcntl.h>
#include "libc/stdio.h"

static int errors;

static const char *kind(const char *path,struct stat *st)
{
    if(S_ISDIR(st->st_mode)) return "directory";
    if(S_ISLNK(st->st_mode)) return "symbolic link";
    if(!st->st_size) return "empty";
    unsigned char b[4096];
    int fd=open(path,O_RDONLY);
    if(fd<0) return NULL;
    ssize_t n=read(fd,b,sizeof b);
    close(fd);
    if(n<0) return NULL;
    if(n>=8 && !memcmp(b,"\211PNG\r\n\032\n",8)) return "PNG image";
    if(n>=3 && !memcmp(b,"\xff\xd8\xff",3)) return "JPEG image";
    if(n>=4 && !memcmp(b,"%PDF",4)) return "PDF document";
    if(n>=2 && !memcmp(b,"MZ",2)) return "DOS/Windows executable";
    if(n>=4 && !memcmp(b,"PK\003\004",4)) return "Zip archive";
    if(n>=2 && !memcmp(b,"\037\213",2)) return "gzip compressed data";
    int ascii=1;
    for(ssize_t i=0;i<n;i++){
        if(!b[i] || b[i]<8) return "data";
        if(b[i]>127) ascii=0;
    }
    return ascii?"ASCII text":"text";
}

static int inspect(const char *name)
{
    struct stat st;
    if(lstat(name,&st)) return -1;
    const char *type=kind(name,&st);
    if(!type) return -1;
    return printf("%s: %s\n",name,type)<0?-1:0;
}

int main(int argc,char **argv)
{
    (void)argc;
    char **a=argv+1;
    if(!*a) return 2;
    for(;*a;a++){
        if(inspect(*a)){perror(*a);errors=1;}
    }
    return errors || ferror(stdout);
}
