#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <unistd.h>

_Static_assert(sizeof(posix_spawnattr_t)==16,"spawn attributes ABI");
_Static_assert(sizeof(posix_spawn_file_actions_t)==516,"spawn actions ABI");

pid_t rt_spawn_tool(const char *,char *const [],char *const [],const int *,int);

int posix_spawnattr_init(posix_spawnattr_t *attr)
{
    *attr=(posix_spawnattr_t){0};
    return 0;
}
int posix_spawnattr_destroy(posix_spawnattr_t *attr){return posix_spawnattr_init(attr);}
int posix_spawnattr_setflags(posix_spawnattr_t *attr,short flags)
{
    if(flags&~(POSIX_SPAWN_SETPGROUP|POSIX_SPAWN_SETSIGDEF|POSIX_SPAWN_SETSIGMASK)) return EINVAL;
    attr->flags=flags;
    return 0;
}
int posix_spawnattr_setpgroup(posix_spawnattr_t *attr,pid_t group)
{
    if(group<0) return EINVAL;
    attr->group=group;
    return 0;
}
int posix_spawnattr_setsigdefault(posix_spawnattr_t *attr,const sigset_t *set)
{
    attr->defaults=*set;
    return 0;
}
int posix_spawnattr_setsigmask(posix_spawnattr_t *attr,const sigset_t *set)
{
    attr->mask=*set;
    return 0;
}

int posix_spawn_file_actions_init(posix_spawn_file_actions_t *list)
{
    *list=(posix_spawn_file_actions_t){0};
    return 0;
}
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *list)
{
    list->count=0;
    return 0;
}
static int append(posix_spawn_file_actions_t *list,int fd,int target)
{
    if(fd<0 || fd>=FD_SETSIZE || target>=FD_SETSIZE) return EBADF;
    if(list->count>=sizeof list->actions/sizeof list->actions[0]) return ENOMEM;
    list->actions[list->count].source=fd;
    list->actions[list->count++].target=target;
    return 0;
}
int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *list,int fd)
{
    return append(list,fd,-1);
}
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *list,int fd,int target)
{
    return target<0?EBADF:append(list,fd,target);
}

int posix_spawn(pid_t *pid,const char *path,const posix_spawn_file_actions_t *list,
                const posix_spawnattr_t *attr,char *const argv[],char *const envp[])
{
    if(!path || !argv || !argv[0]) return EINVAL;
    int flags=attr?attr->flags:0;
    unsigned count=list?list->count:0;
    if(count>sizeof list->actions/sizeof list->actions[0]) return EINVAL;
    /* -2 keeps the original descriptor and its close-on-exec bit.
       -1 closes it. Other entries name an original, open descriptor. */
    int sources[FD_SETSIZE];
    for(int fd=0;fd<FD_SETSIZE;fd++) sources[fd]=-2;
    for(unsigned i=0;i<count;i++){
        int fd=list->actions[i].source,target=list->actions[i].target;
        if(fd<0 || fd>=FD_SETSIZE || target < -1 || target>=FD_SETSIZE) return EBADF;
        if(target<0) sources[fd]=-1;
        else{
            int src=sources[fd]==-2?fd:sources[fd];
            if(src<0 || fcntl(src,F_GETFD)<0) return EBADF;
            sources[target]=src;
        }
    }

    /* Fresh workers already start with default dispositions and an empty
       mask. Keep job-control setup and other image types on the exec path. */
    if(!(flags&POSIX_SPAWN_SETPGROUP) && (flags&POSIX_SPAWN_SETSIGMASK) && !attr->mask){
        pid_t id=rt_spawn_tool(path,argv,envp,sources,FD_SETSIZE);
        if(id>=0){
            if(pid) *pid=id;
            return 0;
        }
        if(errno!=ENOTSUP) return errno;
    }

    pid_t id=nx_fork_exec();
    if(id<0) return errno;
    if(id==0){
        if((flags&POSIX_SPAWN_SETPGROUP) && setpgid(0,attr->group)) _exit(127);
        if(flags&POSIX_SPAWN_SETSIGDEF){
            for(int i=1;i<NSIG;i++)
                if((attr->defaults&(1u<<i)) && i!=SIGKILL && i!=SIGSTOP)
                    signal(i,SIG_DFL);
        }
        if((flags&POSIX_SPAWN_SETSIGMASK) && sigprocmask(SIG_SETMASK,&attr->mask,NULL)) _exit(127);
        for(unsigned i=0;i<count;i++){
            int fd=list->actions[i].source,target=list->actions[i].target;
            if(target<0) close(fd);
            else if(target==fd){
                if(fcntl(fd,F_SETFD,0)<0) _exit(127);
            }else if(dup2(fd,target)<0) _exit(127);
        }
        execve(path,argv,envp);
        _exit(errno==ENOENT?127:126);
    }
    if(pid) *pid=id;
    return 0;
}
