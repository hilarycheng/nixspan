/* Compiled by the Windows C compiler against the exported Native headers. */
#include <stddef.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

long roundtrip_signed(long value){return value;}
unsigned long roundtrip_unsigned(unsigned long value){return value;}

int check_layout(const size_t *fields,size_t count)
{
    static const size_t expected[]={
        sizeof(long),sizeof(unsigned long),sizeof(size_t),sizeof(ssize_t),
        sizeof(time_t),sizeof(off_t),sizeof(pid_t),sizeof(nfds_t),
        sizeof(struct timespec),_Alignof(struct timespec),offsetof(struct timespec,tv_nsec),
        sizeof(struct stat),_Alignof(struct stat),offsetof(struct stat,st_size),offsetof(struct stat,st_blocks),
        offsetof(struct stat,st_ino),offsetof(struct stat,st_mode),offsetof(struct stat,st_dev),
        offsetof(struct stat,st_nlink),offsetof(struct stat,st_blksize),offsetof(struct stat,st_uid),
        offsetof(struct stat,st_gid),offsetof(struct stat,st_rdev),offsetof(struct stat,st_atim),
        offsetof(struct stat,st_mtim),offsetof(struct stat,st_ctim),offsetof(struct stat,st_birthtim),
        sizeof(struct winsize),_Alignof(struct winsize),offsetof(struct winsize,ws_col),
        sizeof(struct pollfd),_Alignof(struct pollfd),offsetof(struct pollfd,events),offsetof(struct pollfd,revents),
        sizeof(struct termios),_Alignof(struct termios),offsetof(struct termios,c_cc),
        TIOCGWINSZ,FIONREAD,POLLIN,POLLHUP,O_RDWR,O_CREAT,O_EXCL,_SC_PAGESIZE
    };
    if(count!=sizeof expected/sizeof *expected) return -1;
    for(size_t i=0;i<count;i++) if(fields[i]!=expected[i]) return (int)i+1;
    return 0;
}
