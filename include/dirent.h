#pragma once
typedef struct rt_dir DIR;
#define DT_UNKNOWN 0
#define DT_DIR 4
#define DT_REG 8
#define DT_LNK 10
struct dirent { unsigned long long d_ino; char d_name[1024]; unsigned char d_type; };
DIR *opendir(const char *);
DIR *fdopendir(int);
int dirfd(DIR *);
struct dirent *readdir(DIR *);
void rewinddir(DIR *);
int closedir(DIR *);
