#pragma once
#include <stddef.h>

typedef ptrdiff_t regoff_t;
typedef struct { regoff_t rm_so,rm_eo; } regmatch_t;
typedef struct { struct nx_regex *program; size_t re_nsub; } regex_t;
enum { REG_EXTENDED=1, REG_ICASE=2, REG_NOSUB=4, REG_NEWLINE=8 };
enum { REG_NOTBOL=1, REG_NOTEOL=2 };
enum { REG_NOMATCH=1, REG_BADPAT, REG_ESPACE, REG_ESUBREG };
int regcomp(regex_t *,const char *,int);
int regexec(const regex_t *,const char *,size_t,regmatch_t *,int);
void regfree(regex_t *);
size_t regerror(int,const regex_t *,char *,size_t);
