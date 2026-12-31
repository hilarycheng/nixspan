#pragma once
#include_next <stdlib.h>
#ifdef _GNU_SOURCE
#include <alloca.h>
#endif
typedef struct { long long quot,rem; } lldiv_t;
static inline lldiv_t lldiv(long long n,long long d)
{
    return (lldiv_t){n/d,n%d};
}
const char *getprogname(void);
long labs(long);
double atof(const char *);
_Noreturn void _Exit(int);
#include <wchar.h>
#define mktemp nx_mktemp
char *nx_mktemp(char *);
#define RAND_MAX 32767
int rand(void);
void srand(unsigned);
long random(void);
void srandom(unsigned);
char *realpath(const char *,char *);
char *mkdtemp(char *);
int mkstemps(char *,int);
int system(const char *);
