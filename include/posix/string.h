#pragma once
#include_next <string.h>
#include <strings.h>
int strcoll(const char *,const char *);
char *strcasestr(const char *,const char *);
void *mempcpy(void *restrict,const void *restrict,size_t);
char *stpcpy(char *restrict,const char *restrict);
char *strtok(char *restrict,const char *restrict);
char *strtok_r(char *restrict,const char *restrict,char **restrict);
char *strsep(char **restrict,const char *restrict);
char *strsignal(int);
char *nx_strcpy(char *,size_t,const char *);
char *nx_strncpy(char *,size_t,const char *,size_t);
char *nx_strncat(char *,size_t,const char *,size_t);
#define strcpy(d,s) nx_strcpy((d),__builtin_object_size((d),1),(s))
#define strncpy(d,s,n) nx_strncpy((d),__builtin_object_size((d),1),(s),(n))
#define strcat(d,s) nx_strncat((d),__builtin_object_size((d),1),(s),(size_t)-1)
#define strncat(d,s,n) nx_strncat((d),__builtin_object_size((d),1),(s),(n))
