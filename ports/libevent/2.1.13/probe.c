#include <event2/event.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) do { if(!(x)){fprintf(stderr,"FAIL %d errno %d\n",__LINE__,errno); return 1;} } while(0)

size_t rt_heap_live(void);
__declspec(dllimport) long __stdcall NtQueryInformationProcess(void *,int,void *,unsigned long,unsigned long *);
static int seen;
static pid_t child;
static void fired(int fd,short what,void *data)
{
    struct event_base *base=data;
    if(what&EV_SIGNAL){
        int status;
        if(waitpid(-1,&status,WNOHANG)==child && WIFEXITED(status) && WEXITSTATUS(status)==37)
            seen|=1;
    }
    if(what&EV_READ){
        char byte;
        if(read(fd,&byte,1)==1 && byte=='E') seen|=2;
    }
    if(what&EV_TIMEOUT) seen|=4;
    if(seen==7) event_base_loopbreak(base);
}

static int exercise(void)
{
    int pair[2];
    CHECK(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    struct event_base *base=event_base_new();
    CHECK(base && !strcmp(event_base_get_method(base),"poll"));
    CHECK(!evutil_make_socket_nonblocking(pair[0]));
    struct event *sig=evsignal_new(base,SIGCHLD,fired,base);
    struct event *input=event_new(base,pair[0],EV_READ,fired,base);
    struct event *timer=evtimer_new(base,fired,base);
    struct timeval soon={0,5000},limit={4,0};
    CHECK(sig && input && timer);
    CHECK(!event_add(sig,NULL) && !event_add(input,NULL) && !evtimer_add(timer,&soon));
    CHECK(!event_base_loopexit(base,&limit));
    seen=0;
    child=fork();
    CHECK(child>=0);
    if(!child) _exit(write(pair[1],"E",1)==1?37:38);
    CHECK(!close(pair[1]));
    CHECK(!event_base_dispatch(base) && seen==7);
    event_free(timer);
    event_free(input);
    event_free(sig);
    event_base_free(base);
    CHECK(!close(pair[0]));
    return 0;
}

int main(void)
{
    unsigned long before,after;
    CHECK(!NtQueryInformationProcess((void *)-1,20,&before,sizeof before,NULL));
    size_t live=rt_heap_live();
    for(int i=0;i<8;i++){
        CHECK(!exercise());
        CHECK(!NtQueryInformationProcess((void *)-1,20,&after,sizeof after,NULL));
        CHECK(before==after && live==rt_heap_live());
    }
    puts("PASS libevent poll, timer, socketpair, SIGCHLD and cleanup");
    return 0;
}
