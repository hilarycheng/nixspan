#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "metrics.h"

#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)
enum { ENTRIES=192 };
static char names[ENTRIES][256];
static Samples samples;

static int scan(DIR *d)
{
    unsigned char seen[ENTRIES]={0};
    int count=0;
    struct dirent *e;
    errno=0;
    while((e=readdir(d))){
        const char *p=e->d_name;
        if(!strcmp(p,".") || !strcmp(p,"..")) continue;
        CHECK(e->d_type==DT_REG && strlen(p)>=3);
        int i=(p[0]-'0')*100+(p[1]-'0')*10+p[2]-'0';
        CHECK(i>=0 && i<ENTRIES && !seen[i] && !strcmp(p,names[i]));
        seen[i]=1;
        count++;
    }
    CHECK(!errno && count==ENTRIES && !readdir(d) && !errno);
    return 0;
}

static int cycles(void)
{
    Resources before=resources();
    for(int i=0;i<128;i++){
        CHECK(!opendir("absent") && errno==ENOENT);
        int fd=open(names[0],O_RDONLY);
#ifdef NATIVE
        struct stat actual,entry;
        CHECK(fd>=0 && !fstat(fd,&actual));
        CHECK(!lstat(names[0],&entry) && entry.st_ino==actual.st_ino &&
              entry.st_dev==actual.st_dev && entry.st_size==3 && entry.st_mode==actual.st_mode);
        CHECK(!fstatat(AT_FDCWD,names[0],&entry,AT_SYMLINK_NOFOLLOW) &&
              entry.st_nlink==actual.st_nlink && entry.st_blocks==actual.st_blocks);
        CHECK(lstat("absent",&entry)<0 && errno==ENOENT);
        CHECK(!stat(".",&entry) && S_ISDIR(entry.st_mode));
#endif
        CHECK(fd>=0 && !fdopendir(fd) && errno==ENOTDIR && !close(fd));
        fd=open(".",O_RDONLY|O_DIRECTORY);
        CHECK(fd>=0);
        DIR *d=fdopendir(fd);
        CHECK(d && readdir(d) && !closedir(d));
        CHECK(fcntl(fd,F_GETFD)<0 && errno==EBADF);
        int pipefd[2];
        CHECK(!pipe(pipefd) && write(pipefd[1],"a\nb\n",4)==4 && !close(pipefd[1]));
        FILE *s=fdopen(pipefd[0],"r");
        char line[4];
        CHECK(s && fgets(line,sizeof line,s) && !strcmp(line,"a\n") && !fclose(s));
        CHECK(resources_match(before));
    }
    return 0;
}

int main(void)
{
    char dir[32];
    CHECK(snprintf(dir,sizeof dir,"entries-%d",(int)getpid())>0);
    CHECK(!mkdir(dir,0700) && !chdir(dir));
    for(int i=0;i<ENTRIES;i++){
        CHECK(snprintf(names[i],sizeof names[i],"%03d-\u6e2c\u8a66-%0*d",i,i%7?4:200,i)>0);
        int fd=open(names[i],O_CREAT|O_EXCL|O_WRONLY,0600);
        CHECK(fd>=0 && write(fd,"abc",3)==3 && !close(fd));
    }
    int rc=cycles();
    if(rc) return rc;
    Resources before=resources();
    DIR *a=opendir("."),*b=opendir(".");
    CHECK(a && b && readdir(a) && readdir(b));
    rewinddir(a);
    CHECK(!scan(a));
    rewinddir(b);
    CHECK(!scan(b) && !closedir(b) && !closedir(a));
    FILE *f=fopen(names[0],"rb");
    CHECK(f && getc(f)=='a' && ftell(f)==1 && lseek(fileno(f),0,SEEK_CUR)==3);
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            if(which){
                for(int j=0;j<256;j++) CHECK(ftell(f)==1);
            }else{
                DIR *d=opendir(".");
                CHECK(d);
                rc=scan(d);
                if(rc) return rc;
                CHECK(!closedir(d));
            }
            uint64_t end=now_ns();
            CHECK(start && end>start);
            if(i>=0) samples.ns[which][i]=end-start;
        }
    }
    CHECK(getc(f)=='b' && !fclose(f) && resources_match(before));
    for(int i=0;i<ENTRIES;i++) CHECK(!unlink(names[i]));
    CHECK(!chdir("..") && !rmdir(dir));
    return publish(&samples);
}
