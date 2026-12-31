#define CLIENT_USAGE "usage: nc host port\n"
#define OPTIONAL_PORT 0
#include "client-tcp.h"

static DWORD WINAPI upload(void *context)
{
    SOCKET sock=(SOCKET)context;
    char buf[8192];
    DWORD size;
    while(!stopping){
        if(!ReadFile(GetStdHandle(STD_INPUT_HANDLE),buf,sizeof buf,&size,NULL)){
            if(GetLastError()==ERROR_BROKEN_PIPE || GetLastError()==ERROR_OPERATION_ABORTED) break;
            shutdown(sock,SD_BOTH);
            return 1;
        }
        if(!size) break;
        for(DWORD pos=0;pos<size;){
            int n=send(sock,buf+pos,(int)(size-pos),0);
            if(n<=0){shutdown(sock,SD_BOTH);return 1;}
            pos+=(DWORD)n;
        }
    }
    shutdown(sock,SD_SEND);
    return 0;
}

static int transfer(SOCKET sock, const WCHAR *host)
{
    (void)host;
    HANDLE thread=CreateThread(NULL,0,upload,(void *)sock,0,NULL);
    if(!thread) return 1;
    char data[8192];
    int n;
    while((n=recv(sock,data,sizeof data,0))>0){
        if(!output(data,(DWORD)n)){n=-1;break;}
    }
    return stop_upload(sock,thread) || n<0;
}
