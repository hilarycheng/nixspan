#pragma once
#include <stddef.h>

#define GLOB_NOCHECK  1
#define GLOB_NOESCAPE 2
#define GLOB_APPEND   4
#define GLOB_DOOFFS   8
#define GLOB_ERR      16
#define GLOB_MARK     32
#define GLOB_NOSORT   64
#define GLOB_NOSPACE  1
#define GLOB_ABORTED  2
#define GLOB_NOMATCH  3

typedef struct {
    size_t gl_pathc;
    char **gl_pathv;
    size_t gl_offs;
} glob_t;
int glob(const char *,int,int (*)(const char *,int),glob_t *);
void globfree(glob_t *);
