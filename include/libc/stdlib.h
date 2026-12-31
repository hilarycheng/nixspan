#pragma once
#include <stddef.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
void *malloc(size_t);
int posix_memalign(void **,size_t,size_t);
void *calloc(size_t,size_t);
void *realloc(void *,size_t);
void *reallocarray(void *,size_t,size_t);
void free(void *);
void *bsearch(const void *,const void *,size_t,size_t,int (*)(const void *,const void *));
void qsort_r(void *,size_t,size_t,int (*)(const void *,const void *,void *),void *);
void qsort(void *,size_t,size_t,int (*)(const void *,const void *));
char *getenv(const char *);
int setenv(const char *,const char *,int);
#define putenv nx_putenv
int nx_putenv(char *);
int unsetenv(const char *);
char ***__p__environ(void);
long strtol(const char *restrict,char **restrict,int);
unsigned long strtoul(const char *restrict,char **restrict,int);
long long strtoll(const char *restrict,char **restrict,int);
unsigned long long strtoull(const char *restrict,char **restrict,int);
int abs(int);
int atexit(void (*)(void));
int mkstemp(char *);
int atoi(const char *);
long atol(const char *);
long long atoll(const char *);
_Noreturn void exit(int);
_Noreturn void abort(void);
long long llabs(long long);
double strtod(const char *restrict,char **restrict);
