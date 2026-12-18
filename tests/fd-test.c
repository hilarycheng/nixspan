#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/wait.h>
#include "metrics.h"
#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)

static Samples samples;

int main(int argc,char **argv)
{
    (void)argc;
    (void)argv;
    int fd=open("data",O_RDWR|O_CREAT|O_EXCL,0600);
    CHECK(fd>=0 && write(fd,"abc",3)==3 && lseek(fd,0,SEEK_SET)==0);
    int copy=dup(fd);
    char c;
    CHECK(copy>=0 && read(copy,&c,1)==1 && c=='a');
    CHECK(dup2(-1,copy)<0 && errno==EBADF);
    CHECK(dup2(copy,copy)==copy && read(fd,&c,1)==1 && c=='b');
    CHECK(!close(copy));
    int ends[2];
    CHECK(!pipe(ends) && dup2(fd,ends[1])==ends[1]);
    CHECK(read(ends[0],&c,1)==0 && read(ends[1],&c,1)==1 && c=='c');
    CHECK(!close(ends[0]) && !close(ends[1]));
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            for(int j=0;j<32;j++){
                int out=which?dup2(fd,12):dup(fd);
                CHECK(out>=0 && !close(out));
            }
            uint64_t end=now_ns();
            CHECK(start && end>start);
            if(i>=0) samples.ns[which][i]=end-start;
        }
    }
    CHECK(!close(fd));
    return publish(&samples);
}
