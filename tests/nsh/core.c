#include "terminal.h"
#include "internal.h"
#include "session.h"
API NtSetEvent(HANDLE,PLONG);
Terminal *term;
static DWORD cursor;

static ssize_t terminal_read(void *buf,size_t count)
{
    size_t n=term->len;
    if(n>=LINE || cursor>=n) return 0;
    n=min(n-cursor,count);
    for(size_t i=0;i<n;++i) ((volatile char *)buf)[i]=term->line[cursor++];
    return (ssize_t)n;
}

static ssize_t terminal_write(int f,const void *buf,size_t count)
{
    DWORD used=term->used[f-1];
    if(used>=CAP || count>=CAP-used) return fail(EIO);
    for(size_t i=0;i<count;++i) term->out[f-1][used+i]=((volatile const char *)buf)[i];
    term->used[f-1]=used+(DWORD)count;
    return (ssize_t)count;
}

int main(int argc,char **argv)
{
    (void)argc;
    (void)argv;
    term=open_session(L"NSH_SESSION",sizeof(Terminal));
    if(unsetenv("NSH_SESSION") || unsetenv("PATH")) return 124;
    if(setenv("LANG","C.UTF-8",1)) return 124;
    if(term->search[LINE-1] || (term->search[0] && setenv("PATH",term->search,1))) return 124;
    rt_set_io(terminal_read,terminal_write);
    if(term->signature!=SIGNATURE || term->owner!=(DWORD)getppid() ||
       term->worker!=(DWORD)getpid()) _exit(124);
    HANDLE request=term->request,reply=term->reply;
    if(NtSetEvent(reply,NULL)<0) _exit(125);
    for(;;){
        if(NtWaitForSingleObject(request,FALSE,NULL)!=0 || term->len>=LINE) _exit(126);
        cursor=0;
        serve();
        TtyPort tty=term->tty;
        if(tty.section && (NtClose(tty.section)<0 || NtClose(tty.request)<0 ||
           NtClose(tty.reply)<0 || NtClose(tty.guard)<0 || NtClose(tty.groups)<0)) _exit(118);
        int done=term->exit_now, status=term->status;
        if(NtSetEvent(reply,NULL)<0) _exit(125);
        if(done) _exit(status);
    }
}
