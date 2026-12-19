#pragma once
#include <stddef.h>

/* Boolean matches only. No offsets, captures or backreferences. */
typedef struct { struct nx_regex *program; } regex_t;
enum { REG_EXTENDED=1, REG_ICASE=2, REG_NOSUB=4 };
enum { REG_NOMATCH=1, REG_BADPAT, REG_ESPACE, REG_ESUBREG };
int regcomp(regex_t *,const char *,int);
int regexec(const regex_t *,const char *,size_t,void *,int);
void regfree(regex_t *);
size_t regerror(int,const regex_t *,char *,size_t);
