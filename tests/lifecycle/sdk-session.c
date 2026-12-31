/* Disposable Native tool for the packaged-shell tests. Only inspect this
   process's token. No other process handles or token adjustments. */
#include "internal.h"
#include <fcntl.h>
#include "libc/stdio.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

API NtQueryInformationToken(HANDLE,TOKEN_INFORMATION_CLASS,PVOID,ULONG,PULONG);
NTSYSAPI ULONG NTAPI RtlLengthSid(PSID);
int setuid(uid_t);
int seteuid(uid_t);
int setgid(gid_t);
int setegid(gid_t);

#define CHECK(x) do { if(!(x)){fprintf(stderr,"sdk-session line %d errno %d\n",__LINE__,errno);return 1;} } while(0)

static int current_user(const char *expected)
{
    HANDLE self=(HANDLE)(LONG_PTR)-4;
    ULONG bytes;
    TOKEN_ELEVATION e;
    union { TOKEN_USER user; BYTE data[256]; } token;
    union { TOKEN_MANDATORY_LABEL label; BYTE data[256]; } level;
    CHECK(!NtQueryInformationToken(self,TokenElevation,&e,sizeof e,&bytes) && !e.TokenIsElevated);
    CHECK(!NtQueryInformationToken(self,TokenIntegrityLevel,&level,sizeof level,&bytes));
    SID *il=level.label.Label.Sid;
    CHECK(il->SubAuthorityCount==1 && il->SubAuthority[0]==SECURITY_MANDATORY_MEDIUM_RID);
    CHECK(!NtQueryInformationToken(self,TokenUser,&token,sizeof token,&bytes));
    const BYTE *sid=token.user.User.Sid;
    ULONG size=RtlLengthSid(token.user.User.Sid);
    CHECK(size<=SECURITY_MAX_SID_SIZE && strlen(expected)==2*size);
    const char *digits="0123456789abcdef";
    for(ULONG i=0;i<size;i++){
        CHECK(expected[2*i]==digits[sid[i]>>4] && expected[2*i+1]==digits[sid[i]&15]);
    }
    return 0;
}

int main(int argc,char **argv)
{
    if(argc==2 && !strcmp(argv[1],"memory")){
        for(size_t size=64u<<20;size<=(256u<<20);size*=2){
            unsigned char *buffer=malloc(size);
            CHECK(buffer);
            volatile unsigned char *pages=buffer;
            for(size_t i=0;i<size;i+=4096) pages[i]=42;
            for(size_t i=0;i<size;i+=4096) CHECK(pages[i]==42);
            free(buffer);
        }
        puts("PASS memory");
        return 0;
    }
    CHECK(argc==4 && !current_user(argv[1]));
    CHECK(getuid()!=0 && geteuid()==getuid() && getgid()!=0 && getegid()==getgid());
    CHECK(setuid(0)==-1 && errno==EPERM && seteuid(0)==-1 && errno==EPERM);
    CHECK(setgid(0)==-1 && errno==EPERM && setegid(0)==-1 && errno==EPERM);
    struct stat here,drive,mount;
    CHECK(!stat("input",&here) && !stat(argv[2],&drive) && !stat("/projects/input",&mount));
    CHECK(here.st_dev==drive.st_dev && here.st_ino==drive.st_ino);
    CHECK(here.st_dev==mount.st_dev && here.st_ino==mount.st_ino);
    int dir=open(".",O_DIRECTORY|O_CLOEXEC);
    CHECK(!faccessat(dir,"./input",R_OK,AT_EACCESS));
    int fd=openat(dir,"./input",O_RDONLY|O_CLOEXEC);
    CHECK(dir>=0 && fd>=0);
    struct flock wr={.l_type=F_WRLCK,.l_whence=SEEK_SET};
    CHECK(fcntl(fd,F_SETLK,&wr)==-1 && errno==EBADF);
    CHECK(write(fd,"!",1)==-1 && errno==EBADF);
    CHECK(ftruncate(fd,0)==-1 && errno==EBADF);
    CHECK(!close(fd));
    if(!strcmp(argv[3],"held")){
        CHECK(faccessat(dir,"input",W_OK,0)==-1 && (errno==EBUSY || errno==EACCES));
        CHECK(openat(dir,"./input",O_WRONLY|O_TRUNC)==-1 && (errno==EBUSY || errno==EACCES));
        CHECK(renameat(dir,"./input",dir,"./output")==-1 && (errno==EBUSY || errno==EACCES));
        CHECK(unlinkat(dir,"./input",0)==-1 && (errno==EBUSY || errno==EACCES));
    }else if(!strcmp(argv[3],"locked")){
        int rw=openat(dir,"input",O_RDWR);
        CHECK(rw>=0);
        wr.l_len=2;
        CHECK(!fcntl(rw,F_SETLK,&wr));
        wr.l_len=4;
        CHECK(fcntl(rw,F_SETLK,&wr)==-1 && errno==EAGAIN);
        CHECK(!fcntl(rw,F_GETLK,&wr) && wr.l_type==F_WRLCK);
        CHECK(!close(rw));
    }else{
        CHECK(!strcmp(argv[3],"free"));
        CHECK(!faccessat(dir,"input",W_OK,0));
        CHECK(!renameat(dir,"./input",dir,"./output"));
        CHECK(!rename("/projects/output",argv[2]));
    }
    CHECK(!close(dir) && !current_user(argv[1]));
    puts("PASS SDK session");
    return 0;
}
