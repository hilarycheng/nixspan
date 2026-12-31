/* TCP client only. No listener, command execution, or shell parsing. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static int output(const char *data, DWORD size)
{
    while(size){
        DWORD wrote;
        if(!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),data,size,&wrote,NULL) || !wrote) return 0;
        size-=wrote;
        data+=wrote;
    }
    return 1;
}

static volatile LONG stopping;

// Interrupt an outstanding console or pipe read, including a read that
// starts just after shutdown. Join before restoring modes or closing Winsock.
static int stop_upload(SOCKET sock, HANDLE thread)
{
    InterlockedExchange(&stopping,1);
    shutdown(sock,SD_BOTH);
    DWORD code=1;
    for(unsigned i=0;i<50;i++){
        CancelSynchronousIo(thread);
        if(WaitForSingleObject(thread,10)==WAIT_OBJECT_0){
            GetExitCodeThread(thread,&code);
            break;
        }
    }
    CloseHandle(thread);
    return code!=0;
}

static int transfer(SOCKET sock, const WCHAR *host);

int wmain(int argc,WCHAR **argv)
{
    if(argc<2 || argc>3 || !*argv[1] || *argv[1]=='-' || (argc==2 && !OPTIONAL_PORT)){
        fputs(CLIENT_USAGE,stderr);
        return 1;
    }
    const WCHAR *service=argc==3 ? argv[2] : L"23";
    WCHAR *end;
    unsigned long port=wcstoul(service,&end,10);
    if(*end || !port || port>65535 || wcsspn(service,L"0123456789")!=wcslen(service)) return 1;
    WSADATA startup;
    if(WSAStartup(MAKEWORD(2,2),&startup)) return 1;
    ADDRINFOW hints={.ai_flags=AI_NUMERICSERV,.ai_socktype=SOCK_STREAM,.ai_protocol=IPPROTO_TCP},*list;
    if(GetAddrInfoW(argv[1],service,&hints,&list)){
        fputs("client: address unavailable\n",stderr);
        WSACleanup();
        return 1;
    }
    SOCKET sock=INVALID_SOCKET;
    for(ADDRINFOW *p=list;p;p=p->ai_next){
        sock=socket(p->ai_family,p->ai_socktype,p->ai_protocol);
        if(sock==INVALID_SOCKET) continue;
        if(!connect(sock,p->ai_addr,(int)p->ai_addrlen)) break;
        closesocket(sock);
        sock=INVALID_SOCKET;
    }
    FreeAddrInfoW(list);
    if(sock==INVALID_SOCKET){
        fputs("client: connection failed\n",stderr);
        WSACleanup();
        return 1;
    }
    int result=transfer(sock,argv[1]);
    closesocket(sock);
    WSACleanup();
    return result;
}
