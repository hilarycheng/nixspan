#include <errno.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* Enumerate the same display-only entry as getgrgid(). */
static int group_done;
void setgrent(void){group_done=0;}
void endgrent(void){group_done=0;}
struct group *getgrent(void)
{
    if(group_done) return NULL;
    group_done=1;
    return getgrgid(getgid());
}

int setuid(uid_t uid){(void)uid;errno=EPERM;return -1;}
int setgid(gid_t gid){(void)gid;errno=EPERM;return -1;}
int setgroups(size_t n,const gid_t *v){(void)n;(void)v;errno=EPERM;return -1;}
int chroot(const char *path){(void)path;errno=EPERM;return -1;}
int fchmod(int fd,mode_t mode){(void)fd;(void)mode;errno=ENOTSUP;return -1;}
char *ttyname(int fd){static char tty[]="/dev/tty";return isatty(fd)?tty:NULL;}
char *ctermid(char *out)
{
    static char tty[L_ctermid]="/dev/tty";
    return out?memcpy(out,tty,sizeof tty):tty;
}
_Noreturn void _Exit(int status){_exit(status);}

/* No asynchronous timer or name-only temporary file guarantee. */
unsigned alarm(unsigned seconds){if(seconds) errno=ENOTSUP;return 0;}
char *mktemp(char *s){if(s) *s=0;errno=ENOTSUP;return NULL;}
void setlinebuf(FILE *s){(void)setvbuf(s,NULL,_IOLBF,0);}

/* ANSI C sequence for non-security uses. Never use rand to authorize access. */
static unsigned state=1;
void srand(unsigned seed){state=seed;}
int rand(void){state=state*1103515245u+12345u;return (int)((state>>16)&RAND_MAX);}

pid_t wait(int *status){return waitpid(-1,status,0);}
