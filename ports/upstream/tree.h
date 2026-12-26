#include <stddef.h>
#include <stdlib.h> /* Declare POSIX realpath before the bounded adapter below. */
#define strcoll strcmp /* C and C.UTF-8 use byte ordering. */
typedef unsigned long u_long;
typedef unsigned int u_int;
#define S_IFBLK 0060000
#define S_IFSOCK 0140000
#define S_IRWXU 0700
#define S_IRWXG 0070
#define S_IRWXO 0007
char *strtok(char *,const char *);
char *rt_realpath(const char *,char *,size_t);
#define realpath(path,buf) rt_realpath(path,buf,sizeof(buf))
