#include "stream.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <unistd.h>

static unsigned char ticket[16];
static int slave;
static int reject(int e){errno=e;return -1;}
static int release(int fd,int error){close(fd);return reject(error);}

int nx_pty_resize(int fd,const struct winsize *ws)
{
    return rt_tcp_control(fd,28,0,(void *)ws,sizeof *ws);
}


pid_t forkpty(int *master,char *name,struct termios *mode,struct winsize *size)
{
    if(!master) return reject(EFAULT);
    if(getdtablesize()!=NX_OPEN_MAX) return reject(ENOTSUP);
    struct winsize ws=size?*size:(struct winsize){24,80,0,0};
    if(!ws.ws_row || !ws.ws_col) return reject(EINVAL);
    unsigned char request[24];
    if(getrandom(request,16,0)!=16) return -1;
    memcpy(request+16,&ws,sizeof ws);
    int fd=socket(AF_UNIX,SOCK_STREAM,0);
    if(fd<0) return -1;
    if(rt_tcp_control(fd,25,0,request,sizeof request)) return release(fd,errno);
    struct terminal term={.role=NX_MASTER,.size=ws,
        .mode={.c_iflag=ICRNL,.c_cflag=CS8,.c_lflag=ICANON|ECHO,
               .c_cc={1,0,0,0,4,0,127,21,3,17,19}}};
    if(mode) term.mode=*mode;
    pid_t child=fork();
    if(child<0) return release(fd,errno);
    if(child){
        *master=fd;
        nx_terminals[fd]=term;
        if(name) snprintf(name,24,"/dev/pts/%d",child);
        return child;
    }
    /* Establish a new authenticated connection from this child. The host
       checks both the parent process and its exact job before launching. */
    memcpy(ticket,request,16);
    close(fd);
    fd=socket(AF_UNIX,SOCK_STREAM,0);
    if(fd<0) _exit(125);
    memset(nx_terminals,0,sizeof nx_terminals);
    term.role=NX_SLAVE;
    for(int i=0;i<3;i++){
        if(dup2(fd,i)<0) _exit(125);
        nx_terminals[i]=term;
    }
    if(fd>2) close(fd);
    slave=1;
    return 0;
}

static int field(unsigned char *packet,size_t *used,const char *s)
{
    if(!s) s="";
    size_t n=strlen(s)+1;
    if(n>4096-*used) return reject(E2BIG);
    memcpy(packet+*used,s,n);
    *used+=n;
    return 0;
}

static int append(char *command,size_t *at,const char *s)
{
    size_t n=strlen(s);
    if(n>=4096-*at) return reject(E2BIG);
    memcpy(command+*at,s,n+1);
    *at+=n;
    return 0;
}

/* Only the installed Bash and Fish launchers are broker targets. Other
   argv vectors go through Bash's normal Nixspan command lookup. */
int nx_service_execvp(const char *file,char *const args[])
{
    if(!slave) return execvp(file,args);
    if(!file || !*file || !args || !args[0]) return reject(EINVAL);
    int fish=!strcmp(file,"/bin/fish") || !strcmp(file,"fish") || !strcmp(file,"/usr/bin/fish");
    int shell=fish || !strcmp(file,"/bin/bash") || !strcmp(file,"/bin/sh") ||
        !strcmp(file,"bash") || !strcmp(file,"sh") || !strcmp(file,"/usr/bin/bash");
    char command[4096]={0},cwd[4096];
    if(!getcwd(cwd,sizeof cwd)) return -1;
    size_t at=0;
    if(shell && (!args[1] || (!args[2] && !strcmp(args[1],"-i")))){
        /* Interactive shell. */
    }else if(shell && !strcmp(args[1],"-c") && args[2] && !args[3]){
        if(append(command,&at,*args[2]?args[2]:":")) return -1;
    }else{
        fish=0;
        if(append(command,&at,"exec --")) return -1;
        for(size_t i=0;args[i];i++){
            if(append(command,&at," '")) return -1;
            for(const char *s=i?args[i]:file;*s;s++){
                char c[]={*s,0};
                if(append(command,&at,*s=='\''?"'\\''":c)) return -1;
            }
            if(append(command,&at,"'")) return -1;
        }
    }
    unsigned char packet[4096];
    memcpy(packet,ticket,16);
    packet[16]=(unsigned char)fish;
    size_t used=17;
    if(field(packet,&used,cwd) || field(packet,&used,getenv("TMUX")) ||
       field(packet,&used,getenv("TMUX_PANE")) || field(packet,&used,command)) return -1;
    if(rt_tcp_control(0,26,0,packet,used)) return -1;
    memset(packet,0,sizeof packet);
    for(;;){
        int status=rt_tcp_control(0,27,0,NULL,0);
        if(status>=0) _exit(status);
        if(errno!=EAGAIN) _exit(125);
        usleep(30000);
    }
}

int nx_service_execl(const char *file,const char *arg,...)
{
    char *args[128];
    args[0]=(char *)arg;
    va_list ap;
    va_start(ap,arg);
    size_t count=1;
    while(count<128 && (args[count]=va_arg(ap,char *))) count++;
    va_end(ap);
    if(count==128) return reject(E2BIG);
    return nx_service_execvp(file,args);
}
