#pragma once
#include <sys/random.h>
#include <sys/resource.h>
#define PRIuMAX "llu"
#define PRIdMAX "lld"
#define PRIxMAX "llx"
#define PRIoMAX "llo"
#define DT_LNK 10
#define GIT_MAN_PATH "/usr/share/man"
#define GIT_INFO_PATH "/usr/share/info"
#define GIT_HTML_PATH "/usr/share/doc"
#define _IONBF 4
#define ITIMER_REAL 0
#include <arpa/inet.h>
#include <sys/statvfs.h>
#include <netdb.h>
#include <stdio.h>
struct itimerval;
int setitimer(int,const struct itimerval *,struct itimerval *);
int chmod(const char *,mode_t);
int sscanf(const char *,const char *,...);
void setbuf(FILE *,char *);
int setvbuf(FILE *,char *,int,size_t);
int setsid(void);
char *getpass(const char *);
