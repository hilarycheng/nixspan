#include <fcntl.h>
#include <dirent.h>
#ifdef NATIVE
#include <poll.h>
#endif
#ifndef NATIVE
#include <stdio.h>
#endif
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include "metrics.h"
#ifdef NATIVE
#include <sys/random.h>
#include <utime.h>
#include <sys/resource.h>
#include <stdlib.h>
#endif

#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)
static const char file[]="phase3-\xe6\xb8\xac\xe8\xa9\xa6.bin";
static char data[4096];
static Samples samples;

#ifdef NATIVE
static int null_device(void)
{
    const char *path="/dev/null";
    struct stat by_name,by_fd;
    CHECK(!stat(path,&by_name) && S_ISCHR(by_name.st_mode));
    CHECK(!lstat(path,&by_fd) && S_ISCHR(by_fd.st_mode));
    CHECK(!access(path,R_OK|W_OK) && access(path,X_OK)<0 && errno==EACCES);
    CHECK(open(path,O_CREAT|O_WRONLY|O_EXCL,0600)<0 && errno==EEXIST);
    CHECK(open(path,O_DIRECTORY)<0 && errno==ENOTDIR);
    CHECK(chdir(path)<0 && errno==ENOTDIR);
    CHECK(readlink(path,data,sizeof data)<0 && errno==EINVAL);
    CHECK(unlink(path)<0 && errno==EACCES);
    CHECK(open("/dev/null:stream",O_RDONLY)<0 && open("/dev/null/../other",O_RDONLY)<0);
    CHECK(open("/dev/zero",O_RDONLY)<0 && open("NUL",O_RDONLY)<0);
    int r=open(path,O_RDONLY|O_CLOEXEC);
    int w=open(path,O_WRONLY|O_CREAT|O_TRUNC,0666);
    CHECK(r>=0 && w>=0 && r!=w && !isatty(r));
    CHECK(!fstat(r,&by_fd) && by_fd.st_dev==by_name.st_dev && by_fd.st_ino==by_name.st_ino);
    CHECK(fcntl(r,F_GETFD)==FD_CLOEXEC && fcntl(w,F_GETFL)==O_WRONLY);
    CHECK(read(r,data,sizeof data)==0 && write(r,"x",1)<0 && errno==EBADF);
    CHECK(write(w,data,sizeof data)==sizeof data && read(w,data,1)<0 && errno==EBADF);
    CHECK(lseek(w,123,SEEK_SET)==0 && lseek(r,0,SEEK_CUR)==0);
    CHECK(lseek(w,0,17)<0 && errno==EINVAL);
    CHECK(!close(r) && !close(w));
    int rw=open(path,O_RDWR|O_APPEND);
    CHECK(rw>=0 && fcntl(rw,F_GETFL)==(O_RDWR|O_APPEND));
    struct pollfd ready={rw,POLLIN,0};
    CHECK(poll(&ready,1,0)==1 && ready.revents==POLLIN);
    int copy=dup(rw);
    CHECK(copy>=0 && !close(rw) && read(copy,data,1)==0 && write(copy,data,1)==1);
    CHECK(!close(copy) && read(copy,data,1)<0 && errno==EBADF);
    return 0;
}
#endif

int main(int argc,char **argv)
{
    (void)argc;
    (void)argv;
    static char cwd[4096];
    struct stat st;
    CHECK(getcwd(cwd,sizeof cwd)==cwd);
    CHECK(!getcwd(data,1) && errno==ERANGE);
#ifdef NATIVE
    int device=null_device();
    if(device) return device;
    CHECK(nixspan_cwd_is_root()==1);
    struct stat root;
    CHECK(!lstat(".",&root) && S_ISDIR(root.st_mode));
    CHECK(!chdir(cwd) && !lstat(cwd,&st) && st.st_ino==root.st_ino && st.st_dev==root.st_dev);
    CHECK(lstat("..",&st)<0 && errno==EACCES);
    /* An ordinary Native launch never inherits command lookup or listing. */
    CHECK(stat("/bin",&st)<0 && errno==EACCES);
    CHECK(lstat("/bin/",&st)<0 && errno==EACCES);
    CHECK(!opendir("/bin") && errno==EACCES);
    CHECK(access("/bin/grep",X_OK)<0 && errno==EACCES);
    CHECK(lstat("missing",&st)<0 && errno==ENOENT);
    CHECK(lstat("work/denied",&st)<0 && errno==EACCES);
    CHECK(!eaccess("work",R_OK|W_OK|X_OK));
    CHECK(access("missing",F_OK)<0 && errno==ENOENT);
    CHECK(access("work/denied",R_OK)<0 && errno==EACCES);
    CHECK(access("..",F_OK)<0 && errno==EACCES);
    CHECK(!lstat("work",&st) && S_ISDIR(st.st_mode));
#endif
    CHECK(!stat("work",&st) && S_ISDIR(st.st_mode));
    CHECK(!chdir("./work//."));
    CHECK(!stat("../work//.",&st) && S_ISDIR(st.st_mode));
    CHECK(stat("absent/../.",&st)<0);
    CHECK(!chdir("..") && !chdir("work") && !chdir(cwd) && !chdir("work"));
#ifdef NATIVE
    CHECK(nixspan_cwd_is_root()==0);
    CHECK(!lstat("..",&st) && st.st_ino==root.st_ino && st.st_dev==root.st_dev);
    CHECK(lstat("denied",&st)<0 && errno==EACCES);
    CHECK(lstat("absent",&st)<0 && errno==ENOENT);
    CHECK(!lstat("junction",&st) && S_ISLNK(st.st_mode));
    size_t prefix=strlen(cwd);
    CHECK(prefix+7<sizeof data && st.st_size==(off_t)prefix+7);
    CHECK(readlink("junction",data,sizeof data)==(ssize_t)prefix+7);
    CHECK(!memcmp(data,cwd,prefix) && !memcmp(data+prefix,"/target",7));
    data[2]='!';
    CHECK(readlink("junction",data,2)==2 && data[2]=='!' && !memcmp(data,cwd,2));
    CHECK(stat("junction",&st)<0 && errno==EACCES);
    CHECK(lstat("junction/",&st)<0 && errno==EACCES);
    CHECK(chdir("junction")<0 && errno==EACCES);
    if(lstat("win-link.skip",&st)<0){
        CHECK(errno==ENOENT);
        CHECK(!lstat("win-link",&st) && S_ISLNK(st.st_mode) && st.st_size==10);
        CHECK(readlink("win-link",data,sizeof data)==10 && !memcmp(data,"system.ini",10));
        CHECK(stat("win-link",&st)<0 && errno==EACCES);
    }
    CHECK(!lstat("system.ini",&st) && S_ISREG(st.st_mode) && st.st_size==4);
    CHECK(!stat("system.ini",&st) && S_ISREG(st.st_mode) && st.st_size==4);
    CHECK(readlink("system.ini",data,sizeof data)<0 && errno==EINVAL);
    int system_fd=open("system.ini",O_RDONLY);
    CHECK(system_fd>=0 && read(system_fd,data,4)==4 && !memcmp(data,"safe",4) && !close(system_fd));
    CHECK(lstat("junction/guard.bin",&st)<0 && errno==EACCES);
    CHECK(stat("junction/guard.bin",&st)<0 && errno==EACCES);
    CHECK(!access("alias.bin",R_OK));
    CHECK(eaccess("alias.bin",W_OK)<0 && errno==EACCES);
    CHECK(access("junction/guard.bin",F_OK)<0 && errno==EACCES);
    CHECK(open("alias.bin",O_WRONLY|O_TRUNC)<0 && errno==EACCES);
    CHECK(!stat("../target/guard.bin",&st) && st.st_size==4);
    CHECK(open("../../escape",O_RDONLY)<0 && errno==EACCES);
    CHECK(open("C:relative",O_RDONLY)<0 && errno==EINVAL);
    CHECK(open("test:stream",O_RDONLY)<0 && errno==EINVAL);
    CHECK(open("\\\\?\\C:\\test",O_RDONLY)<0);
    CHECK(open("\\\\server\\share",O_RDONLY)<0);
    CHECK(open("CON.txt",O_RDONLY)<0 && errno==EINVAL);
    CHECK(open("com1",O_RDONLY)<0 && errno==EINVAL);
    CHECK(open("a?b",O_RDONLY)<0 && errno==EINVAL);
    CHECK(stat("junction/../alias.bin",&st)<0);
    CHECK(open("bad. ",O_RDONLY)<0);
    CHECK(open("\xff",O_RDONLY)<0 && errno==EILSEQ);
    CHECK(cwd[0]=='/' && cwd[2]=='/');
    cwd[0]=(char)(cwd[1]-32);
    cwd[1]=':';
    CHECK(!chdir(cwd) && !chdir("work"));
#endif
#ifdef NATIVE
    unsigned char entropy[32]={0};
    CHECK(getrandom(entropy,sizeof entropy,0)==sizeof entropy);
    CHECK(getrandom(entropy,1,64)<0 && errno==EINVAL);
    struct rlimit limit;
    CHECK(!getrlimit(RLIMIT_NOFILE,&limit) && limit.rlim_cur==(rlim_t)sysconf(_SC_OPEN_MAX));
    char temp[]="temporary-XXXXXX";
    int scratch=mkstemp(temp);
    CHECK(scratch>=0 && !fstat(scratch,&st) && (st.st_mode&0777)==0600);
    CHECK(write(scratch,"abc",3)==3 && !fsync(scratch) && !ftruncate(scratch,1));
    CHECK(!fstat(scratch,&st) && st.st_size==1 && !close(scratch));
    struct utimbuf stamp={123,456};
    CHECK(!utime(temp,&stamp) && !stat(temp,&st) && st.st_mtime==456);
    CHECK(!link(temp,"second") && !stat("second",&st) && st.st_nlink==2);
    CHECK(open("second",O_WRONLY)<0 && errno==EACCES);
    CHECK(!unlink("second") && !unlink(temp));
#endif
    CHECK(stat(file,&st)<0 && errno==ENOENT);
    int fd=open(file,O_CREAT|O_EXCL|O_RDWR,0600);
    CHECK(fd>=0);
    CHECK(open(file,O_CREAT|O_EXCL|O_RDWR,0600)<0 && errno==EEXIST);
    CHECK(write(fd,"abc",3)==3);
    struct stat handle,entry;
    CHECK(!fstat(fd,&handle) && !lstat(file,&entry));
    CHECK(handle.st_ino==entry.st_ino && handle.st_dev==entry.st_dev);
    CHECK(entry.st_nlink==1 && handle.st_size==3 && S_ISREG(handle.st_mode));
#ifdef NATIVE
    CHECK(!stat(file,&st) && st.st_mode==entry.st_mode && entry.st_mode==handle.st_mode);
    CHECK((entry.st_mode&0700)==0600 && !(entry.st_mode&0111));
    CHECK(!stat(".",&st) && (st.st_mode&0100));
#endif
    CHECK(handle.st_mtime>0 && handle.st_ctime>0 && handle.st_atime>0);
    CHECK(handle.st_mtim.tv_nsec>=0 && handle.st_mtim.tv_nsec<1000000000);
#ifdef NATIVE
    struct timespec times[2]={{123,100},{456,987654300}};
    CHECK(!futimens(fd,times) && !fstat(fd,&entry));
    CHECK(entry.st_atime==123 && entry.st_atim.tv_nsec==100);
    CHECK(entry.st_mtime==456 && entry.st_mtim.tv_nsec==987654300);
    times[0].tv_nsec=UTIME_OMIT;
    times[1].tv_nsec=UTIME_NOW;
    CHECK(!utimensat(AT_FDCWD,file,times,0) && !fstat(fd,&entry));
    CHECK(entry.st_atime==123 && entry.st_mtime>456);
    times[1].tv_nsec=1000000000;
    CHECK(futimens(fd,times)<0 && errno==EINVAL);
    times[1].tv_sec=0x7fffffffffffffffLL;
    times[1].tv_nsec=0;
    CHECK(futimens(fd,times)<0 && errno==EOVERFLOW);
    CHECK(utimensat(AT_FDCWD,"alias.bin",NULL,0)<0 && errno==EACCES);
    CHECK(utimensat(AT_FDCWD,"junction/guard.bin",NULL,0)<0 && errno==EACCES);
#endif
    DIR *dir=opendir(".");
    CHECK(dir);
    int found=0;
    struct dirent *item;
    errno=0;
    while((item=readdir(dir))!=NULL){
        size_t j=0;
#ifdef NATIVE
        if(!strcmp(item->d_name,".")) CHECK(item->d_type==DT_DIR);
        if(!strcmp(item->d_name,"junction")) CHECK(item->d_type==DT_UNKNOWN);
#endif
        while(file[j] && item->d_name[j]==file[j]) ++j;
        if(!file[j] && !item->d_name[j]){
            CHECK(item->d_ino==handle.st_ino);
#ifdef NATIVE
            CHECK(item->d_type==DT_REG);
#endif
            ++found;
        }
    }
    CHECK(!errno && found==1 && !closedir(dir));
    CHECK(!opendir(file) && errno==ENOTDIR);
    CHECK(fstat(-1,&entry)<0 && errno==EBADF);
    CHECK(lseek(fd,-1,SEEK_SET)<0 && errno==EINVAL);
    CHECK(lseek(fd,0,SEEK_SET)==0);
    pid_t child=fork();
    CHECK(child>=0);
    if(!child){
        if(read(fd,data,1)!=1 || data[0]!='a' || close(fd) || chdir("..")) _exit(1);
        _exit(0);
    }
    int status;
    CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    CHECK(lseek(fd,0,SEEK_CUR)==1);
    CHECK(read(fd,data,3)==2 && data[0]=='b' && data[1]=='c');
    CHECK(read(fd,data,1)==0 && !close(fd));
    CHECK(close(fd)<0 && errno==EBADF);
    fd=open(file,O_WRONLY|O_APPEND);
    CHECK(fd>=0 && lseek(fd,0,SEEK_SET)==0 && write(fd,"d",1)==1 && !close(fd));
    CHECK(!stat(file,&st) && S_ISREG(st.st_mode) && st.st_size==4);
    fd=open(file,O_RDWR|O_TRUNC);
    CHECK(fd>=0 && lseek(fd,0,SEEK_END)==0);
    data[0]='x';
    CHECK(write(fd,data,sizeof data)==sizeof data && !close(fd));
    fd=open(file,O_RDONLY);
    CHECK(fd>=0 && write(fd,data,1)<0 && errno==EBADF && !close(fd));
    CHECK(!mkdir("scratch",0700));
    CHECK(mkdir("scratch",0700)<0 && errno==EEXIST);
    fd=open("scratch/a",O_CREAT|O_EXCL|O_RDWR,0600);
    CHECK(fd>=0 && write(fd,"one",3)==3 && !close(fd));
    CHECK(rmdir("scratch")<0);
#ifdef NATIVE
    CHECK(rename("scratch/a","junction/other")<0);
    CHECK(rmdir(".")<0);
    int parent=openat(AT_FDCWD,"scratch",O_DIRECTORY|O_CLOEXEC);
    CHECK(parent>=0 && fcntl(parent,F_GETFD)==FD_CLOEXEC);
    CHECK(!chdir(".."));
    CHECK(!fstatat(parent,"a",&entry,AT_SYMLINK_NOFOLLOW) && entry.st_size==3);
    CHECK(unlinkat(parent,"../a",0)<0 && errno==EINVAL);
    CHECK(unlinkat(parent,"a:stream",0)<0 && errno==EINVAL);
    CHECK(unlinkat(parent,"a",AT_REMOVEDIR)<0 && errno==ENOTDIR);
    CHECK(openat(parent,"..",O_DIRECTORY)<0 && errno==EINVAL);
    CHECK(!chdir("work"));
    CHECK(!symlink("a","scratch/ref"));
    CHECK(!fstatat(parent,"ref",&entry,AT_SYMLINK_NOFOLLOW) && S_ISLNK(entry.st_mode));
    CHECK(!unlinkat(parent,"ref",0));
    DIR *owned=fdopendir(parent);
    CHECK(owned && !closedir(owned));
    CHECK(close(parent)<0 && errno==EBADF);
    parent=open(".",O_DIRECTORY);
    CHECK(parent>=0 && openat(parent,"junction",O_DIRECTORY)<0);
    CHECK(!fstatat(parent,"junction",&entry,AT_SYMLINK_NOFOLLOW) && S_ISLNK(entry.st_mode));
    CHECK(!close(parent));
#endif
    CHECK(!rename("scratch/a","scratch/b"));
    CHECK(stat("scratch/a",&entry)<0 && errno==ENOENT);
    CHECK(!stat("scratch/b",&entry) && entry.st_size==3);
    CHECK(!rename("scratch/b","moved") && !unlink("moved"));
    fd=open("scratch/item",O_CREAT|O_EXCL|O_WRONLY,0600);
    CHECK(fd>=0 && write(fd,"abc",3)==3 && !close(fd));
    CHECK(!stat("scratch/item",&entry) && entry.st_size==3);
    CHECK(!unlink("scratch/item") && stat("scratch/item",&entry)<0 && errno==ENOENT);
    CHECK(!mkdir("scratch/item",0700));
    CHECK(!stat("scratch/item",&entry) && S_ISDIR(entry.st_mode));
    CHECK(!chdir("scratch") && !stat("item",&entry) && S_ISDIR(entry.st_mode));
    CHECK(!chdir("..") && stat("item",&entry)<0 && errno==ENOENT);
    CHECK(!rmdir("scratch/item"));
    CHECK(!rmdir("scratch"));
    CHECK(stat("scratch",&entry)<0 && errno==ENOENT);
    CHECK(!symlink(file,"link"));
    CHECK(!lstat("link",&entry) && S_ISLNK(entry.st_mode));
    CHECK(entry.st_size==sizeof file-1 && entry.st_ino!=handle.st_ino);
    CHECK(!stat("link",&entry) && S_ISREG(entry.st_mode) && entry.st_ino==handle.st_ino);
    char text[128];
    CHECK(readlink("link",text,sizeof text)==sizeof file-1);
    for(size_t i=0;i<sizeof file-1;i++) CHECK(text[i]==file[i]);
    CHECK(readlink("link",text,2)==2);
    fd=open("link",O_RDONLY);
    CHECK(fd>=0 && read(fd,data,1)==1 && data[0]=='x' && !close(fd));
    CHECK(!unlink("link"));
    CHECK(!symlink("absent","link"));
    CHECK(!lstat("link",&entry) && S_ISLNK(entry.st_mode) && entry.st_size==6);
    CHECK(stat("link",&entry)<0 && errno==ENOENT);
    CHECK(!unlink("link"));
    CHECK(!symlink("cycle-b","cycle-a") && !symlink("cycle-a","cycle-b"));
    CHECK(stat("cycle-a",&entry)<0 && errno==ELOOP);
    CHECK(!unlink("cycle-a") && !unlink("cycle-b"));
    CHECK(!symlink(".","here"));
    CHECK(!stat("here/.",&entry) && S_ISDIR(entry.st_mode));
#ifdef NATIVE
    CHECK(!lstat("here",&entry) && S_ISLNK(entry.st_mode));
    CHECK(!lstat("here/",&entry) && S_ISDIR(entry.st_mode));
    CHECK(!lstat("here/phase3-\xe6\xb8\xac\xe8\xa9\xa6.bin",&entry) && entry.st_ino==handle.st_ino);
    CHECK(!symlink("absent","inner-link"));
    CHECK(!lstat("here/inner-link",&entry) && S_ISLNK(entry.st_mode) && entry.st_size==6);
    CHECK(readlink("here/inner-link",text,sizeof text)==6 && !memcmp(text,"absent",6));
    CHECK(stat("here/inner-link",&entry)<0 && errno==ENOENT);
    CHECK(lstat("here/denied",&entry)<0 && errno==EACCES);
    CHECK(!unlink("inner-link"));
#endif
    CHECK(!stat("here/phase3-\xe6\xb8\xac\xe8\xa9\xa6.bin",&entry) && entry.st_ino==handle.st_ino);
    CHECK(!unlink("here"));
    CHECK(!symlink(file,"switch"));
    CHECK(!stat("switch",&entry) && S_ISREG(entry.st_mode));
    CHECK(!unlink("switch") && !symlink(".","switch"));
    CHECK(!stat("switch",&entry) && S_ISDIR(entry.st_mode));
    CHECK(!unlink("switch"));
#ifdef NATIVE
    CHECK(symlink("../../escape","escape")<0 && errno==EACCES);
    CHECK(symlink("alias.bin:stream","stream")<0);
    CHECK(!symlink("junction/guard.bin","indirect"));
    CHECK(open("indirect",O_RDONLY)<0 && errno==EACCES);
    CHECK(!unlink("indirect"));
#endif
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            if(which){
                fd=open(file,O_RDONLY);
                CHECK(fd>=0 && read(fd,data,sizeof data)==sizeof data && !close(fd));
            }else CHECK(!stat(file,&st));
            uint64_t end=now_ns();
            CHECK(start && end>start);
            if(i>=0) samples.ns[which][i]=end-start;
        }
    }
    CHECK(data[0]=='x' && st.st_size==sizeof data);
    return publish(&samples);
}
