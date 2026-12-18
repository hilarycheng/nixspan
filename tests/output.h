#pragma once
#include <stdio.h>
#include <stdarg.h>

static void print_utf8(FILE *stream,const char *format,...)
{
    va_list args;
    va_start(args,format);
#ifdef _WIN32
    HANDLE h=GetStdHandle(stream==stderr?STD_ERROR_HANDLE:STD_OUTPUT_HANDLE);
    DWORD mode;
    if(GetConsoleMode(h,&mode)){
        char text[8192];
        WCHAR wide[8192];
        int n=vsnprintf(text,sizeof(text),format,args);
        va_end(args);
        if(n>0 && n<(int)sizeof(text)){
            int len=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,n,wide,ARRAYSIZE(wide));
            DWORD written;
            if(len>0) WriteConsoleW(h,wide,(DWORD)len,&written,NULL);
        }
        return;
    }
#endif
    vfprintf(stream,format,args);
    va_end(args);
}
