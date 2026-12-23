#include "internal.h"
#include <sys/stat.h>
#include <dirent.h>
#include <fcntl.h>
#include "libc/stdio.h"

int mkstemp(char *);

#define IS(name) (!strcmp(NX_NAME,name))
static int human,summary,all,errors;

static void size_text(unsigned long long bytes)
{
    if(!human){printf("%llu",(bytes+1023)/1024);return;}
    int i=0;
    while(bytes>=1024 && i<6){bytes=(bytes+512)/1024;i++;}
    printf("%llu%c",bytes,"BKMGTPE"[i]);
}

static unsigned long long walk(const char *path,const char *leaf,int depth)
{
    struct stat st;
    if(depth>100 || lstat(path,&st)){perror(path);errors=1;return 0;}
    if(IS("tree")) printf("%*s%s%s\n",depth*2,"",depth?"|- ":"",leaf);
    unsigned long long bytes=(unsigned long long)st.st_blocks*512;
    if(S_ISDIR(st.st_mode)){
        DIR *dir=opendir(path);
        if(!dir){perror(path);errors=1;return bytes;}
        for(;;){
            errno=0;
            struct dirent *e=readdir(dir);
            if(!e){if(errno){perror(path);errors=1;}break;}
            char *name=e->d_name;
            if(!strcmp(name,".") || !strcmp(name,"..") || (IS("tree") && !all && *name=='.')) continue;
            size_t n=strlen(path)+strlen(name)+2;
            char *sub=malloc(n);
            if(!sub){errors=1;break;}
            snprintf(sub,n,"%s/%s",path,name);
            bytes+=walk(sub,name,depth+1);
            free(sub);
        }
        closedir(dir);
    }
    if(!IS("tree") && (!depth || (!summary && (all || S_ISDIR(st.st_mode))))){
        size_text(bytes);
        printf("\t%s\n",path);
    }
    return bytes;
}

static const char *kind(const char *path,struct stat *st)
{
    if(S_ISDIR(st->st_mode)) return "directory";
    if(S_ISLNK(st->st_mode)) return "symbolic link";
    if(!st->st_size) return "empty";
    if(!IS("file")) return "regular file";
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

static int inspect(const char *name,const char *format)
{
    struct stat st;
    if(lstat(name,&st)) return -1;
    const char *type=kind(name,&st);
    if(!type) return -1;
    if(IS("file")) return printf("%s: %s\n",name,type)<0?-1:0;
    if(!format) format="  File: %n\n  Size: %s\tBlocks: %b\t%F\nAccess: %a\tLinks: %h\tInode: %i\nModify: %Y";
    for(const char *p=format;*p;p++){
        if(*p!='%'){putchar(*p);continue;}
        switch(*++p){
        case '%': putchar('%');break;
        case 'F': fputs(type,stdout);break;
        case 'n': fputs(name,stdout);break;
        case 'a': printf("%o",st.st_mode&0777);break;
        case 's': printf("%lld",st.st_size);break;
        case 'b': printf("%lld",st.st_blocks);break;
        case 'h': printf("%u",st.st_nlink);break;
        case 'i': printf("%llu",st.st_ino);break;
        case 'Y': printf("%lld",st.st_mtime);break;
        default: errno=EINVAL;return -1;
        }
    }
    putchar('\n');
    return 0;
}

static int single(const char *name,const char *format,int writable,int follow)
{
    if(IS("chmod") || IS("chown")) return rt_file_change(name,IS("chown"),writable);
    if(IS("df")){
        unsigned long long total,free_bytes;
        if(rt_volume(name,&total,&free_bytes)) return -1;
        size_text(total);putchar('\t');size_text(total-free_bytes);putchar('\t');size_text(free_bytes);
        printf("\t%s\n",name);
    }else if(IS("readlink") || IS("realpath")){
        char buf[12289];
        if(follow || IS("realpath")){
            if(!rt_realpath(name,buf,sizeof buf)) return -1;
        }else{
            ssize_t n=readlink(name,buf,sizeof buf-1);
            if(n<0) return -1;
            buf[n]=0;
        }
        puts(buf);
    }else if(IS("tree") || IS("du")) walk(name,name,0);
    else return inspect(name,format);
    return 0;
}

int main(int argc,char **argv)
{
    char **a=argv+1;
    const char *format=NULL;
    int writable=0,follow=0;
    if(IS("ln")){
        int sym=argc>1 && !strcmp(*a,"-s");
        if(argc!=3+sym) return 2;
        a+=sym;
        if(sym?symlink(a[0],a[1]):link(a[0],a[1])){perror(a[1]);return 1;}
        return 0;
    }
    if(IS("mktemp")){
        int dir=argc>1 && !strcmp(*a,"-d");
        if(argc>2+dir) return 2;
        char tmp[]="/tmp/tmp.XXXXXX";
        char *name=a[dir]?a[dir]:tmp;
        int fd=dir?rt_mkdtemp(name):mkstemp(name);
        if(fd<0){perror(name);return 1;}
        if(!dir) close(fd);
        puts(name);
        return 0;
    }
    if(IS("chmod")){
        if(argc<3) return 2;
        if(!strcmp(*a,"600") || !strcmp(*a,"+w") || !strcmp(*a,"u+w")) writable=1;
        else if(strcmp(*a,"400") && strcmp(*a,"-w") && strcmp(*a,"u-w")){
            fputs("chmod: supported modes: 400, 600, u+w, u-w\n",stderr);return 2;
        }
        a++;
    }else if(IS("chown")){
        if(argc<3 || strcmp(*a,"self")){
            fputs("usage: chown self file ...\n",stderr);return 2;
        }
        a++;
    }else if(IS("stat") && *a && !strcmp(*a,"-c")){
        if(argc<4) return 2;
        format=a[1];a+=2;
    }else if(IS("readlink") && *a && !strcmp(*a,"-f")){follow=1;a++;}
    else if(IS("du") || IS("tree") || IS("df")){
        for(;*a && **a=='-';a++){
            if(!strcmp(*a,"--")){a++;break;}
            for(char *p=*a+1;*p;p++){
                if(*p=='a') all=1;
                else if(*p=='h') human=1;
                else if(*p=='s') summary=1;
                else if(*p!='k') return 2;
            }
        }
        if(IS("df")) puts(human?"Size\tUsed\tAvail\tPath":"Size(KiB)\tUsed\tAvail\tPath");
        if(!*a) *--a=".";
    }
    if(!*a) return 2;
    for(;*a;a++) if(single(*a,format,writable,follow)){perror(*a);errors=1;}
    return errors || ferror(stdout);
}
