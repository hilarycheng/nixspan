#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "metrics.h"

#define CHECK(c) do { if(!(c)) return __LINE__; } while(0)
enum { FILES=16, RUNS=109, KINDS=10 };
static char files[FILES][24],aliases[FILES][24],missing[FILES][24];
static unsigned long long times[RUNS][KINDS];

static int permissions(void)
{
    struct stat warm;
    CHECK(!stat("present",&warm) && !stat("present",&warm));
    CHECK(!mkdir("tree",0700));
    CHECK(!symlink("tree","alias") && !symlink("alias","chain"));
    CHECK(!access("tree",F_OK) && !access("tree",R_OK));
    CHECK(access("tree",8)<0 && errno==EINVAL);
    Resources start=resources();
    for(int i=0;i<128;i++){
        CHECK(!access("locked",F_OK));
        CHECK(access("locked",R_OK)<0 && errno==EBUSY);
        CHECK(access("locked",W_OK)<0 && errno==EBUSY);
        CHECK(access("nosync",F_OK)<0 && errno==EACCES);
        CHECK(!access("deny",F_OK));
        CHECK(access("deny",R_OK)<0 && errno==EACCES);
        CHECK(access("deny",W_OK)<0 && errno==EACCES);
        CHECK(access("deny",R_OK|W_OK)<0 && errno==EACCES);
        CHECK(access("chain/dir/x",R_OK)<0 && errno==ENOENT);
        CHECK(!mkdir("tree/dir",0700));
        CHECK(access("chain/dir/x",F_OK)<0 && errno==ENOENT);
        int fd=open("tree/dir/x",O_CREAT|O_EXCL|O_RDWR,0600);
        CHECK(fd>=0 && !close(fd));
        CHECK(!access("chain/dir/x",F_OK) && !access("chain/dir/x",R_OK));
        CHECK(!access("tree/dir/x",W_OK) && !access("tree/dir/x",R_OK|W_OK));
        CHECK(!chmod("tree/dir/x",0700) && !access("chain/dir/x",X_OK));
        CHECK(!chmod("tree/dir/x",0600));
        CHECK(access("tree/dir/x",X_OK)<0 && errno==EACCES);
        CHECK(!unlink("tree/dir/x") && !rmdir("tree/dir"));
        CHECK(access("tree/dir/x",R_OK)<0 && errno==ENOENT);
        CHECK(resources_match(start));
    }
    return 0;
}

/* Parent changes a private fixture between access and fopen. */
static int changes(void)
{
    const char *path="changing";
    struct stat st;
    CHECK(!stat(path,&st) && !stat(path,&st));
    FILE *warm=fopen(path,"r");
    CHECK(warm && !fclose(warm));
    Resources start=resources();
    for(int i=0;i<32;i++){
        char action;
        CHECK(!access(path,R_OK) && !access(path,R_OK));
        CHECK(write(1,"?",1)==1 && read(0,&action,1)==1);
        int expected=action=='D'?EACCES:action=='S'?EBUSY:action=='U'?ENOENT:0;
        FILE *f=fopen(path,"r");
        if(expected){
            CHECK(!f && errno==expected);
            CHECK(access(path,R_OK)<0 && errno==expected);
        }else{
            CHECK(f && fgetc(f)=='B' && fgetc(f)==EOF && !fclose(f));
            CHECK(!access(path,R_OK));
        }
        CHECK(resources_match(start));
        CHECK(write(1,"!",1)==1 && read(0,&action,1)==1 && action=='A');
    }
    return 0;
}

int main(int argc,char **argv)
{
    if(argc==2 && argv[1][0]=='c') return changes();
    if(argc==1) return permissions();
    for(int i=0;i<FILES;i++){
        snprintf(files[i],sizeof files[i],"tool%d.exe",i);
        snprintf(aliases[i],sizeof aliases[i],"tool%d",i);
        snprintf(missing[i],sizeof missing[i],"absent%d",i);
    }
    struct stat warm;
    CHECK(!stat("present",&warm));
    FILE *warmfile=fopen("present","r");
    CHECK(warmfile && !fclose(warmfile));
    CHECK(!access(files[0],R_OK) && !access(aliases[0],X_OK));
    Resources start=resources();
    for(int j=0;j<RUNS;j++){
        for(int k=0;k<KINDS;k++){
            int kind=(k+j)%KINDS;
            uint64_t before=now_ns();
            for(int i=0;i<FILES;i++){
                struct stat st;
                switch(kind){
                case 0: CHECK(!access(files[i],R_OK)); break;
                case 1: CHECK(!access(files[i],F_OK)); break;
                case 2: CHECK(!access(files[i],X_OK)); break;
                case 3: CHECK(!access(aliases[i],X_OK)); break;
                case 4: CHECK(!stat(aliases[i],&st) && (st.st_mode&0100)); break;
                case 5: CHECK(access(missing[i],R_OK)<0 && errno==ENOENT); break;
                case 7: CHECK(!access("present",R_OK)); break;
                case 8: CHECK(!access("present",F_OK)); break;
                case 9: {
                    CHECK(!access("present",R_OK));
                    FILE *f=fopen("present","r");
                    CHECK(f && !fclose(f));
                    break;
                }
                case 6: CHECK(access(missing[i],F_OK)<0 && errno==ENOENT); break;
                }
            }
            times[j][kind]=now_ns()-before;
        }
        CHECK(resources_match(start));
    }
    for(int j=10;j<RUNS;j++)
        for(int k=0;k<KINDS;k++)
            printf("%llu%c",times[j][k],k==KINDS-1?'\n':',');
    return 0;
}
