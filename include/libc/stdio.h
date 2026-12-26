#pragma once
#include <sys/types.h>
#include <stddef.h>
#include <stdarg.h>
#define EOF (-1)
#define BUFSIZ 8192
#define FILENAME_MAX 4096
#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif
typedef struct nx_stream FILE;
extern FILE *const stdin;
extern FILE *const stdout;
extern FILE *const stderr;
FILE *fopen(const char *restrict,const char *restrict);
FILE *freopen(const char *restrict,const char *restrict,FILE *restrict);
int remove(const char *);
FILE *fdopen(int,const char *);
FILE *fmemopen(void *restrict,size_t,const char *restrict);
void flockfile(FILE *);
void funlockfile(FILE *);
int fileno(FILE *);
int fclose(FILE *);
int fflush(FILE *);
#define _IOLBF 2
#define _IONBF 4
#define _IOFBF 1
int setvbuf(FILE *,char *,int,size_t);
void setbuf(FILE *,char *);
int fpurge(FILE *);
int feof(FILE *);
int ferror(FILE *);
void clearerr(FILE *);
void perror(const char *);
int fseek(FILE *,long,int);
long ftell(FILE *);
void rewind(FILE *);
size_t fread(void *restrict,size_t,size_t,FILE *restrict);
size_t fwrite(const void *restrict,size_t,size_t,FILE *restrict);
int fgetc(FILE *);
int ungetc(int,FILE *);
int fputc(int,FILE *);
int getc(FILE *);
int putc(int,FILE *);
int getchar(void);
int putchar(int);
char *fgets(char *restrict,int,FILE *restrict);
int fputs(const char *restrict,FILE *restrict);
int puts(const char *);
int printf(const char *restrict,...);
int fprintf(FILE *restrict,const char *restrict,...);
int snprintf(char *restrict,size_t,const char *restrict,...);
int vprintf(const char *restrict,va_list);
int vfprintf(FILE *restrict,const char *restrict,va_list);
int vsnprintf(char *restrict,size_t,const char *restrict,va_list);
int rename(const char *,const char *);
ssize_t getdelim(char **restrict,size_t *restrict,int,FILE *restrict);
ssize_t getline(char **restrict,size_t *restrict,FILE *restrict);
