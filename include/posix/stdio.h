#pragma once
#include_next <stdio.h>
void setbuf(FILE *,char *);
off_t ftello(FILE *);
#define _IOLBF 2
#define _IONBF 4
#define _IOFBF 1
int setvbuf(FILE *,char *,int,size_t);
int fscanf(FILE *restrict,const char *restrict,...);
int sscanf(const char *restrict,const char *restrict,...);
int vsscanf(const char *restrict,const char *restrict,va_list);
int nx_sprintf(char *,size_t,const char *,...) __attribute__((format(printf,3,4)));
int nx_vsprintf(char *,size_t,const char *,va_list);
#define sprintf(d,...) nx_sprintf((d),__builtin_object_size((d),1),__VA_ARGS__)
#define vsprintf(d,f,a) nx_vsprintf((d),__builtin_object_size((d),1),(f),(a))
#define setlinebuf nx_setlinebuf
void nx_setlinebuf(FILE *);
int asprintf(char **,const char *,...) __attribute__((format(printf,2,3)));
int vasprintf(char **,const char *,va_list);
FILE *popen(const char *,const char *);
int pclose(FILE *);
