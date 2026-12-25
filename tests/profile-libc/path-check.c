#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include "metrics.h"
#define CHECK(c) do { if(!(c)) return __LINE__; } while(0)

int main(void)
{
    struct stat st,exe;
    CHECK(!stat("tool.exe",&exe) && exe.st_size>0);
    CHECK(!stat("tool",&st) && st.st_ino==exe.st_ino);
    CHECK(!mkdir("tree",0700) && !symlink("tree","alias"));
    CHECK(!symlink("alias","chain"));
    CHECK(!stat("entry0",&st));
    Resources start=resources();
    for(int i=0;i<128;i++){
        CHECK(lstat("chain/nested/file",&st)<0 && errno==ENOENT);
        CHECK(stat("absent/dir/file",&st)<0 && errno==ENOENT);
        CHECK(stat("absent",&st)<0 && errno==ENOENT);
        CHECK(!mkdir("tree/nested",0700));
        int fd=open("tree/nested/file",O_CREAT|O_EXCL|O_RDWR,0600);
        CHECK(fd>=0 && !fstat(fd,&st) && !close(fd));
        ino_t id=st.st_ino;
        CHECK(!lstat("chain/nested/file",&st) && st.st_ino==id);
        CHECK(!stat("alias/nested/file",&st) && st.st_ino==id);
        CHECK(!unlink("tree/nested/file") && !rmdir("tree/nested"));
        fd=open("tool",O_CREAT|O_EXCL|O_RDWR,0600);
        CHECK(fd>=0 && !close(fd));
        CHECK(!stat("tool",&st) && st.st_size==0 && st.st_ino!=exe.st_ino);
        CHECK(!unlink("tool"));
        CHECK(!stat("tool",&st) && st.st_ino==exe.st_ino);
        CHECK(resources_match(start));
    }
    return 0;
}
