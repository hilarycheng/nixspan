#pragma once
#include <stddef.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
void *malloc(size_t);
void *calloc(size_t,size_t);
void *realloc(void *,size_t);
void free(void *);
char *getenv(const char *);
int setenv(const char *,const char *,int);
int unsetenv(const char *);
char ***__p__environ(void);
long strtol(const char *restrict,char **restrict,int);
unsigned long strtoul(const char *restrict,char **restrict,int);
long long strtoll(const char *restrict,char **restrict,int);
unsigned long long strtoull(const char *restrict,char **restrict,int);
int atoi(const char *);
long atol(const char *);
long long atoll(const char *);
_Noreturn void exit(int);
