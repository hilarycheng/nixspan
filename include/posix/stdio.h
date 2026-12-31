#pragma once
#include_next <stdio.h>
#define L_ctermid 9
#define P_tmpdir "/tmp"
char *ctermid(char *);
int fseeko(FILE *,off_t,int);
off_t ftello(FILE *);
int fscanf(FILE *restrict,const char *restrict,...);
int sscanf(const char *restrict,const char *restrict,...);
int vsscanf(const char *restrict,const char *restrict,va_list);
int nx_sprintf(char *,size_t,const char *,...) __attribute__((format(printf,3,4)));
int nx_vsprintf(char *,size_t,const char *,va_list);
/* Some gnulib modules undefine sprintf before calling the C function.
   Clang can pass the caller's bounds even without the macro. */
#if defined(__clang__) && __has_attribute(pass_object_size)
static inline __attribute__((format(printf,2,3)))
int sprintf(char *const dst __attribute__((pass_object_size(1))),const char *fmt,...)
{
    va_list args;
    va_start(args,fmt);
    int n=nx_vsprintf(dst,__builtin_object_size(dst,1),fmt,args);
    va_end(args);
    return n;
}
#endif
#define sprintf(d,...) nx_sprintf((d),__builtin_object_size((d),1),__VA_ARGS__)
#define vsprintf(d,f,a) nx_vsprintf((d),__builtin_object_size((d),1),(f),(a))
#define setlinebuf nx_setlinebuf
void nx_setlinebuf(FILE *);
int asprintf(char **,const char *,...) __attribute__((format(printf,2,3)));
int vasprintf(char **,const char *,va_list);
int dprintf(int,const char *,...) __attribute__((format(printf,2,3)));
FILE *popen(const char *,const char *);
FILE *tmpfile(void);
int pclose(FILE *);
