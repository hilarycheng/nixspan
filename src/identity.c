#include <unistd.h>
#include <pwd.h>
#include <grp.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/utsname.h>

#ifndef NIXSPAN_HOSTED_FILES
int rt_nt_version(unsigned *,unsigned *,unsigned *);

int gethostname(char *dst,size_t len)
{
    /* Same display-only source as uname. Never use this as an identity check. */
    if(!dst){errno=EFAULT;return -1;}
    const char *node=getenv("COMPUTERNAME");
    if(!node || !*node) node="unknown";
    size_t n=strnlen(node,HOST_NAME_MAX+1);
    if(n>HOST_NAME_MAX || n>=len){errno=ENAMETOOLONG;return -1;}
    memcpy(dst,node,n+1);
    return 0;
}

int sethostname(const char *name,size_t size)
{
    (void)name;
    (void)size;
    errno=ENOTSUP;
    return -1;
}

int uname(struct utsname *u)
{
    if(!u){errno=EFAULT;return -1;}
    unsigned major,minor,build;
    if(rt_nt_version(&major,&minor,&build)) return -1;
    if(gethostname(u->nodename,sizeof u->nodename)) return -1;
    memcpy(u->sysname,"Windows_NT",sizeof "Windows_NT");
    memcpy(u->machine,"x86_64",sizeof "x86_64");
    if(snprintf(u->release,sizeof u->release,"%u.%u",major,minor)<0 ||
       snprintf(u->version,sizeof u->version,"%u",build)<0) return -1;
    return 0;
}

#endif

/* Single synthetic display identity until SID mapping exists. Never use
 * these values to authorize access. NT performs checks using the real token. */
enum { PLACEHOLDER_ID=65534 };
static char name[]="nixspan",locked[]="!",empty[]="",description[]="Nixspan placeholder";
static char *members[]={name,NULL};
static struct passwd user={name,locked,PLACEHOLDER_ID,PLACEHOLDER_ID,description,empty,empty};
static struct group group={name,locked,PLACEHOLDER_ID,members};

uid_t getuid(void){return PLACEHOLDER_ID;}
uid_t geteuid(void){return PLACEHOLDER_ID;}
gid_t getgid(void){return PLACEHOLDER_ID;}
gid_t getegid(void){return PLACEHOLDER_ID;}
struct passwd *getpwuid(uid_t id)
{
    if(id!=getuid()) return NULL;
    char *home=getenv("HOME");
    user.pw_dir=home?home:empty;
    return &user;
}
struct group *getgrgid(gid_t id){return id==getgid()?&group:NULL;}
struct passwd *getpwnam(const char *s){return s && !strcmp(s,name)?getpwuid(getuid()):NULL;}
struct group *getgrnam(const char *s){return s && !strcmp(s,name)?&group:NULL;}

mode_t umask(mode_t mask)
{
    /* Creation inherits Windows ACLs. Do not promise a Unix mask. */
    (void)mask;
    errno=ENOTSUP;
    return (mode_t)-1;
}
