#pragma once
#include <stdint.h>
#define MNT_NOWAIT 2
#define ST_RDONLY 1
#define ST_NOSUID 2
#define MNT_LOCAL 0x1000
struct statvfs {
    uint64_t f_bsize, f_frsize, f_blocks, f_bfree, f_bavail;
    uint64_t f_files, f_ffree, f_favail;
    unsigned f_fsid, f_namemax, f_flag;
    char f_fstypename[64], f_mntfromname[32], f_mntonname[1040];
};
int statvfs(const char *,struct statvfs *);
int fstatvfs(int,struct statvfs *);
int getmntinfo(struct statvfs **,int);
