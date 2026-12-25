#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include "metrics.h"
#define CHECK(c) do { if(!(c)) return __LINE__; } while(0)
int main(void)
{
    const char *p="ea-check.txt";
    int fd=open(p,O_CREAT|O_EXCL|O_RDWR,0600);
    CHECK(fd>=0 && write(fd,"text",4)==4 && !close(fd));
    struct stat s;
    CHECK(!lstat(p,&s) && !(s.st_mode&0100));
    Resources start=resources();
    for(int i=0;i<128;i++){
        CHECK(!chmod(p,0700));
        CHECK(!lstat(p,&s) && (s.st_mode&0100));
        CHECK(!access(p,X_OK));
        fd=open(p,O_RDONLY);
        CHECK(fd>=0 && !fstat(fd,&s) && (s.st_mode&0100) && !close(fd));
        CHECK(!chmod(p,0600));
        CHECK(!stat(p,&s) && !(s.st_mode&0100));
        CHECK(access(p,X_OK)<0 && errno==EACCES);
        CHECK(chmod("absent-ea",0700)<0 && errno==ENOENT);
        CHECK(resources_match(start));
    }
    CHECK(!unlink(p));
    return 0;
}
