#pragma once
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline void report_message(int error,const char *format,va_list args)
{
    fputs("column: ",stderr);
    if(format) vfprintf(stderr,format,args);
    if(error) fprintf(stderr,"%s%s",format?": ":"",strerror(error));
    fputc('\n',stderr);
}

static inline void warn(const char *format,...)
{
    va_list args;
    va_start(args,format);
    report_message(errno,format,args);
    va_end(args);
}

static inline void warnx(const char *format,...)
{
    va_list args;
    va_start(args,format);
    report_message(0,format,args);
    va_end(args);
}

_Noreturn static inline void err(int code,const char *format,...)
{
    va_list args;
    va_start(args,format);
    report_message(errno,format,args);
    va_end(args);
    exit(code);
}

_Noreturn static inline void errx(int code,const char *format,...)
{
    va_list args;
    va_start(args,format);
    report_message(0,format,args);
    va_end(args);
    exit(code);
}
