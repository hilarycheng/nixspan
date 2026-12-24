#include <errno.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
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
int fchmod(int fd,mode_t mode){(void)fd;(void)mode;errno=ENOTSUP;return -1;}
char *ttyname(int fd){static char tty[]="/dev/tty";return isatty(fd)?tty:NULL;}

/* No asynchronous timer or name-only temporary file guarantee. */
unsigned alarm(unsigned seconds){if(seconds) errno=ENOTSUP;return 0;}
char *mktemp(char *s){if(s) *s=0;errno=ENOTSUP;return NULL;}
/* Output writes already go straight to the descriptor. Input buffers
   borrowed by setbuf must always be at least BUFSIZ bytes. */
int setvbuf(FILE *s,char *buf,int mode,size_t n)
{
    if(!s || (mode!=_IONBF && mode!=_IOFBF && mode!=_IOLBF)){errno=EINVAL;return -1;}
    if(mode!=_IONBF && buf && n<BUFSIZ){errno=ENOTSUP;return -1;}
    if(!buf && mode!=_IONBF) return 0;
    int saved=errno;
    errno=0;
    setbuf(s,mode==_IONBF?NULL:buf);
    if(errno) return -1;
    errno=saved;
    return 0;
}
void setlinebuf(FILE *s){(void)setvbuf(s,NULL,_IOLBF,0);}

/* ANSI C sequence for non-security uses. Never use rand to authorize access. */
static unsigned state=1;
void srand(unsigned seed){state=seed;}
int rand(void){state=state*1103515245u+12345u;return (int)((state>>16)&RAND_MAX);}

pid_t wait(int *status){return waitpid(-1,status,0);}
