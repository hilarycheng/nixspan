#pragma once
typedef struct rt_dir DIR;
struct dirent { unsigned long long d_ino; char d_name[1024]; };
DIR *opendir(const char *);
DIR *fdopendir(int);
struct dirent *readdir(DIR *);
int closedir(DIR *);
