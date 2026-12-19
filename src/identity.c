#include <unistd.h>
#include <pwd.h>
#include <grp.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>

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
struct passwd *getpwuid(uid_t id){return id==getuid()?&user:NULL;}
struct group *getgrgid(gid_t id){return id==getgid()?&group:NULL;}
struct passwd *getpwnam(const char *s){return s && !strcmp(s,name)?&user:NULL;}
struct group *getgrnam(const char *s){return s && !strcmp(s,name)?&group:NULL;}

mode_t umask(mode_t mask)
{
    /* Creation inherits Windows ACLs. Do not promise a Unix mask. */
    (void)mask;
    errno=ENOTSUP;
    return (mode_t)-1;
}
