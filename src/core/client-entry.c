/* Native /bin adapter. No Win32 image paths, PIDs or environment overrides
   cross this boundary. The server binds the actual adapter image to a tool. */
#include "internal.h"
#include "client-port.h"

#include "client-send.h"
int rt_pack(char *const [],char *const [],UNICODE_STRING *,WCHAR **);
#define STRINGIFY_(x) #x
#define STRINGIFY(x) STRINGIFY_(x)

int main(int argc,char **argv)
{
    static ClientRequest request;
    ClientKey key;
    if(!argc || rt_client_streams(&key,&request)) return 126;
    ULONG n=RtlGetCurrentDirectory_U(sizeof request.cwd,request.cwd);
    if(n<6 || (n&1) || n>=sizeof request.cwd) return 126;
    request.cwd[n/2]=0;
    UNICODE_STRING line;
    WCHAR *env;
    char *empty[]={NULL};
#ifdef NX_NAME
    argv[0]=NX_NAME;
#else
    argv[0]=STRINGIFY(NS_CLIENT);
#endif
    if(rt_pack(argv,empty,&line,&env) || line.Length>=sizeof request.line) return 126;
    for(unsigned i=0;i<=line.Length/2;i++) request.line[i]=line.Buffer[i];
    return rt_send_client(key,&request,offsetof(ClientRequest,line)+line.Length+sizeof(WCHAR));
}
