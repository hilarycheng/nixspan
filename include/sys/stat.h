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
struct stat {
    off_t st_size,st_blocks;
    unsigned long long st_ino;
    unsigned st_mode,st_dev,st_nlink,st_blksize;
    struct timespec st_atim,st_mtim,st_ctim,st_birthtim;
};
#define st_atime st_atim.tv_sec
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec
int mkdir(const char *,unsigned);
int fstat(int,struct stat *);
int lstat(const char *,struct stat *);
int stat(const char *,struct stat *);
