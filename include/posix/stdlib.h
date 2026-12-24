#pragma once
#include_next <stdlib.h>
long labs(long);
#include <wchar.h>
#define mktemp nx_mktemp
char *nx_mktemp(char *);
#define RAND_MAX 32767
int rand(void);
void srand(unsigned);
char *realpath(const char *,char *);
char *mkdtemp(char *);
int system(const char *);
