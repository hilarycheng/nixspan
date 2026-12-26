#pragma once
#include <sys/types.h>
#define FD_CLOEXEC 1
#define F_DUPFD 0
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_DUPFD_CLOEXEC 1030
#define O_CLOEXEC 0x80000
#define O_DIRECTORY 0x10000
#define O_NOFOLLOW 0x20000
#define AT_FDCWD (-100)
#define AT_SYMLINK_NOFOLLOW 0x100
#define AT_EACCESS 512
#define AT_REMOVEDIR 0x200
#define AT_SYMLINK_FOLLOW 0x400
#define O_ACCMODE 3
int fcntl(int,int,...);
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 64
#define O_EXCL 128
#define O_TRUNC 512
#define O_APPEND 1024
#define O_NONBLOCK 2048
#define F_SETFL 4
#define F_GETLK 5
#define F_SETLK 6
#define F_SETLKW 7
#define F_RDLCK 0
#define F_WRLCK 1
#define F_UNLCK 2
struct flock { short l_type,l_whence; off_t l_start,l_len; pid_t l_pid; };
int open(const char *,int,...);
int openat(int,const char *,int,...);
int creat(const char *,unsigned);
