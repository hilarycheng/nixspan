/* Microsoft CRT startup and streams for single-threaded Nixspan console ports.
   Data files use the same checked, directory-relative opens as Native libc. */
#include <windows.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int nx_port_main(int,char **);
extern HANDLE nx_port_open(const char *,char);
char **nx_port_environ;

int main(int argc,char **argv,char **envp)
{
    /* The embedded manifest selects UTF-8 for argv and environ. Do not
       change the caller's console code pages or machine-wide locale. */
    if(GetACP()!=CP_UTF8 || !setlocale(LC_CTYPE,".UTF8")) return 126;
    /* Only the console line editor adds CR to Enter. Preserve all bytes on
       pipes and redirected files, including CRLF records and Ctrl+Z. */
    DWORD mode;
    int tty=GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),&mode);
    for(int i=0;i<3;i++)
        if(_setmode(i,!i && tty?_O_TEXT:_O_BINARY)==-1) return 126;
    nx_port_environ=envp;
    return nx_port_main(argc,argv);
}

char *nx_port_setlocale(int category,const char *name)
{
    if(name && !*name){
        if(category==LC_CTYPE) name=".UTF8";
        else if(category==LC_NUMERIC) name="C";
    }
    return setlocale(category,name);
}

FILE *nx_port_fopen(const char *name,const char *mode)
{
    if(!name || !mode || !mode[0] || mode[1] || !strchr("rwa",mode[0])){
        errno=EINVAL;
        return NULL;
    }
    char text[]={mode[0],'b',0};
    if(!strcmp(name,"/dev/null")){
        FILE *f=NULL;
        return fopen_s(&f,"NUL",text)==0?f:NULL;
    }
    HANDLE h=nx_port_open(name,mode[0]);
    if(h==INVALID_HANDLE_VALUE) return NULL;
    int flags=_O_BINARY|_O_NOINHERIT|(mode[0]=='r'?_O_RDONLY:_O_WRONLY);
    if(mode[0]=='a') flags|=_O_APPEND;
    int fd=_open_osfhandle((intptr_t)h,flags);
    if(fd<0){
        int saved=errno;
        CloseHandle(h);
        errno=saved;
        return NULL;
    }
    FILE *file=_fdopen(fd,text);
    if(!file){
        int saved=errno;
        _close(fd);
        errno=saved;
    }
    return file;
}

/* Awk reopens a closed standard stream on /dev/null. */
FILE *nx_port_freopen(const char *name,const char *mode,FILE *stream)
{
    if(!name || !mode || !stream || strcmp(name,"/dev/null") || strcmp(mode,"r+")){
        errno=ENOTSUP;
        return NULL;
    }
    FILE *f=NULL;
    return freopen_s(&f,"NUL","r+b",stream)==0?f:NULL;
}

int nx_set_cloexec(int fd)
{
    intptr_t file=_get_osfhandle(fd);
    if(file==-1 || !SetHandleInformation((HANDLE)file,HANDLE_FLAG_INHERIT,0)){
        errno=EBADF;
        return -1;
    }
    return 0;
}

/* The numeric random() interface needs 31 bits, not UCRT rand()'s 15. */
long nx_port_random(void)
{
    unsigned high=(unsigned)rand(),middle=(unsigned)rand(),low=(unsigned)rand();
    return (long)((high<<16)|(middle<<1)|(low&1));
}
void nx_port_srandom(unsigned long seed){srand((unsigned)seed);}

/* Never dispatch an embedded program to a Windows command interpreter. */
int nx_port_system(const char *text){(void)text;errno=ENOTSUP;return -1;}
FILE *nx_port_popen(const char *text,const char *mode)
{
    (void)text;(void)mode;errno=ENOTSUP;return NULL;
}
int nx_port_pclose(FILE *f){(void)f;errno=ENOTSUP;return -1;}
