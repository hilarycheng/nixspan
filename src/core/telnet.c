#define CLIENT_USAGE "usage: telnet host [port]\n"
#define OPTIONAL_PORT 1
#include "client-tcp.h"
#include <string.h>
#include "../../include/posix/arpa/telnet.h"

// One session per process. Serialize keyboard data and negotiation replies.
static SRWLOCK lock=SRWLOCK_INIT;
static int terminal, closed;
static volatile LONG quitting, remote_echo;

static int transmit(SOCKET sock, const unsigned char *data, int size)
{
    AcquireSRWLockExclusive(&lock);
    while(!closed && size){
        int n=send(sock,(const char *)data,size,0);
        if(n<=0) break;
        data+=n;
        size-=n;
    }
    int ok=closed || !size;
    ReleaseSRWLockExclusive(&lock);
    return ok;
}

static DWORD WINAPI keyboard(void *context)
{
    SOCKET sock=(SOCKET)context;
    HANDLE in=GetStdHandle(STD_INPUT_HANDLE);
    unsigned char buf[4096], wire[8192];
    char command[8];
    int length=-1, previous_cr=0;
    while(!stopping){
        DWORD count;
        if(!ReadFile(in,buf,sizeof buf,&count,NULL)){
            if(GetLastError()==ERROR_BROKEN_PIPE || GetLastError()==ERROR_OPERATION_ABORTED) break;
            goto failed;
        }
        if(!count) break;
        int used=0;
        for(DWORD i=0;i<count;i++){
            unsigned char ch=buf[i];
            if(terminal && ch==29){
                length=0;
                if(!output("\r\ntelnet> ",10)) goto failed;
                continue;
            }
            if(length>=0){
                if(ch=='e' && !length) goto failed;
                if(ch=='\r' || ch=='\n'){
                    command[length]=0;
                    if(!_stricmp(command,"quit") || !_stricmp(command,"q")){
                        InterlockedExchange(&quitting,1);
                        shutdown(sock,SD_BOTH);
                        return 0;
                    }
                    length=*command ? 0 : -1;
                    if(length==0 && !output("\r\ntelnet> ",10)) goto failed;
                }else if(ch==8 || ch==127){
                    if(length) length--;
                }else if(length<7) command[length++]=(char)ch;
                continue;
            }
            if(ch=='\n' && previous_cr){previous_cr=0;continue;}
            previous_cr=ch=='\r';
            int start=used;
            if(ch=='\n' || ch=='\r'){
                wire[used++]='\r';
                wire[used++]='\n';
            }else{
                wire[used++]=ch;
                if(ch==IAC) wire[used++]=ch;
            }
            if(terminal && !remote_echo && !output((char *)wire+start,(DWORD)(used-start))) goto failed;
        }
        if(!transmit(sock,wire,used)) goto failed;
    }
    AcquireSRWLockExclusive(&lock);
    closed=1;
    shutdown(sock,SD_SEND);
    ReleaseSRWLockExclusive(&lock);
    return 0;
failed:
    shutdown(sock,SD_BOTH);
    return 1;
}

static int receive_data(SOCKET sock)
{
    enum { DATA, CONTROL, OPTION, SUB, SUB_CONTROL } state=DATA;
    unsigned char verb=0, enabled[256]={0};
    unsigned char buf[8192];
    for(;;){
        int n=recv(sock,(char *)buf,sizeof buf,0);
        if(n<=0){
            static const char end[]="EOF on read from foreign host\r\n";
            return quitting ? 0 : n<0 || !output(end,sizeof end-1);
        }
        DWORD used=0;
        for(int i=0;i<n;i++){
            unsigned char ch=buf[i];
            switch(state){
            case DATA:
                if(ch==IAC) state=CONTROL;
                else buf[used++]=ch;
                break;
            case CONTROL:
                if(ch==IAC) buf[used++]=ch;
                verb=ch;
                state=ch==SB ? SUB : ch>=WILL && ch<=DONT ? OPTION : DATA;
                break;
            case SUB: if(ch==IAC) state=SUB_CONTROL; break;
            case SUB_CONTROL: state=ch==SE ? DATA : SUB; break;
            case OPTION:
                state=DATA;
                if(verb==WONT){
                    enabled[ch]=0;
                    if(ch==TELOPT_ECHO) InterlockedExchange(&remote_echo,0);
                }else if(verb==DO || (verb==WILL && !enabled[ch])){
                    unsigned char reply[]={IAC,WONT,ch};
                    if(verb==WILL){
                        enabled[ch]=(ch==TELOPT_ECHO || ch==TELOPT_SGA);
                        if(ch==TELOPT_ECHO) InterlockedExchange(&remote_echo,1);
                        reply[1]=enabled[ch] ? DO : DONT;
                    }
                    if(!transmit(sock,reply,3)) return 1;
                }
                break;
            }
        }
        if(!output((char *)buf,used)) return 1;
    }
}

static int transfer(SOCKET sock, const WCHAR *host)
{
    HANDLE in=GetStdHandle(STD_INPUT_HANDLE), out=GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode=0, display=0;
    terminal=GetConsoleMode(in,&mode);
    if(terminal && !SetConsoleMode(in,mode & ~(ENABLE_LINE_INPUT|ENABLE_ECHO_INPUT|ENABLE_PROCESSED_INPUT))) return 1;
    int vt=GetConsoleMode(out,&display) && SetConsoleMode(out,display|ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    int result=1;
    char banner[1024];
    int size=snprintf(banner,sizeof banner,"Connected to %ls\r\n",host);
    if(size>0 && size<(int)sizeof banner && output(banner,(DWORD)size)){
        HANDLE thread=CreateThread(NULL,0,keyboard,(void *)sock,0,NULL);
        if(thread){
            result=receive_data(sock);
            if(stop_upload(sock,thread)) result=1;
        }
    }
    if(vt) SetConsoleMode(out,display);
    if(terminal) SetConsoleMode(in,mode);
    return result;
}
