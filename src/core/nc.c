/* TCP client only. No listener, command execution, or shell parsing. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static DWORD WINAPI upload(void *context)
{
    SOCKET sock=(SOCKET)context;
    char buf[8192];
    DWORD size;
    while(ReadFile(GetStdHandle(STD_INPUT_HANDLE),buf,sizeof buf,&size,NULL) && size){
        for(DWORD pos=0;pos<size;){
            int n=send(sock,buf+pos,(int)(size-pos),0);
            if(n<=0){shutdown(sock,SD_BOTH);return 1;}
            pos+=(DWORD)n;
        }
    }
    shutdown(sock,SD_SEND);
    return 0;
}

int wmain(int argc,WCHAR **argv)
{
    if(argc!=3 || *argv[1]=='-'){fputs("usage: nc host port\n",stderr);return 2;}
    WCHAR *end;
    unsigned long port=wcstoul(argv[2],&end,10);
    if(*end || !port || port>65535) return 2;
    WSADATA startup;
    if(WSAStartup(MAKEWORD(2,2),&startup)) return 1;
    ADDRINFOW hints={.ai_flags=AI_NUMERICSERV,.ai_socktype=SOCK_STREAM,.ai_protocol=IPPROTO_TCP},*list;
    if(GetAddrInfoW(argv[1],argv[2],&hints,&list)){fputs("nc: address unavailable\n",stderr);return 1;}
    SOCKET sock=INVALID_SOCKET;
    for(ADDRINFOW *p=list;p;p=p->ai_next){
        sock=socket(p->ai_family,p->ai_socktype,p->ai_protocol);
        if(sock==INVALID_SOCKET) continue;
        if(!connect(sock,p->ai_addr,(int)p->ai_addrlen)) break;
        closesocket(sock);
        sock=INVALID_SOCKET;
    }
    FreeAddrInfoW(list);
    if(sock==INVALID_SOCKET){fputs("nc: connection failed\n",stderr);return 1;}
    HANDLE thread=CreateThread(NULL,0,upload,(void *)sock,0,NULL);
    if(!thread) return 1;
    char data[8192];
    int n;
    while((n=recv(sock,data,sizeof data,0))>0){
        for(DWORD pos=0;pos<(DWORD)n;){
            DWORD wrote=0;
            if(!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),data+pos,(DWORD)n-pos,&wrote,NULL) || !wrote) return 1;
            pos+=wrote;
        }
    }
    shutdown(sock,SD_BOTH);
    CancelSynchronousIo(thread);
    DWORD result=0;
    if(WaitForSingleObject(thread,100)==WAIT_OBJECT_0) GetExitCodeThread(thread,&result);
    CloseHandle(thread);
    closesocket(sock);
    return n<0 || result!=0;
}
