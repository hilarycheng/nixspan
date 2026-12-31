#pragma once
#include <sys/types.h>
#include <time.h>
#define S_IFMT 0170000
#define S_IFLNK 0120000
#define S_ISLNK(m) (((m)&S_IFMT)==S_IFLNK)
#define S_IFREG 0100000
#define S_IFDIR 0040000
#define S_ISREG(m) (((m)&S_IFMT)==S_IFREG)
#define S_ISDIR(m) (((m)&S_IFMT)==S_IFDIR)
#define S_IFIFO 0010000
#define S_IFBLK 0060000
#define S_ISFIFO(m) (((m)&S_IFMT)==0010000)
#define S_IFCHR 0020000
#define S_ISCHR(m) (((m)&S_IFMT)==S_IFCHR)
#define S_ISBLK(m) (((m)&S_IFMT)==S_IFBLK)
#define S_IFSOCK 0140000
#define S_ISSOCK(m) (((m)&S_IFMT)==S_IFSOCK)
#define S_ISUID 04000
#define S_ISGID 02000
#define S_ISVTX 01000
#define S_IRUSR 0400
#define S_IWUSR 0200
#define S_IXUSR 0100
#define S_IRGRP 0040
#define S_IWGRP 0020
#define S_IXGRP 0010
#define S_IROTH 0004
#define S_IWOTH 0002
#define S_IXOTH 0001
struct stat {
    off_t st_size,st_blocks;
    unsigned long long st_ino;
    unsigned st_mode,st_dev,st_nlink,st_blksize;
    uid_t st_uid;
    gid_t st_gid;
    dev_t st_rdev;
    struct timespec st_atim,st_mtim,st_ctim,st_birthtim;
};
#define st_atime st_atim.tv_sec
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec
int chmod(const char *,mode_t);
int mkfifo(const char *,mode_t);
int mkdirat(int,const char *,unsigned);
int mkdir(const char *,unsigned);
int fstat(int,struct stat *);
int fstatat(int,const char *,struct stat *,int);
int lstat(const char *,struct stat *);
int stat(const char *,struct stat *);
#define UTIME_NOW 1073741823L
#define UTIME_OMIT 1073741822L
int futimens(int,const struct timespec [2]);
int utimensat(int,const char *,const struct timespec [2],int);
mode_t umask(mode_t);
