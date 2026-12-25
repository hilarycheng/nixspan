#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdio.h>
#include "metrics.h"
#define CHECK(c) do { if(!(c)) return __LINE__; } while(0)

int main(void)
{
    const char *path="legacy";
    struct stat s;
    int fd=open(path,O_RDONLY);
    CHECK(fd>=0 && lseek(fd,2,SEEK_SET)==2);
#if defined(FLOW_F) || defined(FLOW_G) || defined(FLOW_H) || defined(FLOW_I) || defined(FLOW_J) || defined(FLOW_K) || defined(FLOW_L) || defined(FLOW_M)
    CHECK(!fstat(fd,&s) && !(s.st_mode&0100));
#else
    CHECK(!fstat(fd,&s) && (s.st_mode&0100));
#endif
    Resources start=resources();
    for(int i=0;i<96;i++){
        char expected;
        CHECK(write(1,"?",1)==1 && read(0,&expected,1)==1);
        int bit=expected=='1'?0100:0;
        CHECK(!fstat(fd,&s) && (s.st_mode&0100)==bit);
        CHECK(lseek(fd,0,SEEK_CUR)==2);
        CHECK(!stat(path,&s) && (s.st_mode&0100)==bit);
        CHECK(!lstat(path,&s) && (s.st_mode&0100)==bit);
        CHECK((access(path,X_OK)==0)==(bit!=0));
        CHECK(resources_match(start));
    }
    CHECK(!close(fd));
    return 0;
}
