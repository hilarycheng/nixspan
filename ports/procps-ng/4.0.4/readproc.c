/* NT provider for the readproc ABI used by the upstream libproc2 pids engine. */
#include <config.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/nxproc.h>
#include "readproc.h"
#include "devname.h"
#include "wchan.h"
#include "stat.h"
#include "meminfo.h"

struct table {
    PROCTAB api;
    struct nx_process *rows;
    int count;
    unsigned long long boot;
};

int getpagesize(void){return 4096;}
long procps_hertz_get(void){return 100;}
unsigned procps_pid_length(void){return 10;}
int look_up_our_self(void){char name[65];return nx_process_name(getpid(),name);}
const char *lookup_wchan(int pid){(void)pid;return "-";}
unsigned dev_to_tty(char *out,unsigned size,dev_t dev,int pid,unsigned flags)
{
    (void)dev;(void)pid;(void)flags;
    return snprintf(out,size,"?");
}

int procps_uptime(double *up,double *idle)
{
    unsigned long long boot,now,total;
    if(idle || nx_system_times(&boot,&now,&total)) return -1;
    if(up) *up=(now-boot)/10000000.0;
    return 0;
}

PROCTAB *openproc(unsigned flags,...)
{
    struct table *t=calloc(1,sizeof *t);
    if(!t) return NULL;
    t->api.flags=flags;
    if(flags&(PROC_PID|PROC_UID)){
        va_list ap;
        va_start(ap,flags);
        int *ids=va_arg(ap,int *);
        if(flags&PROC_PID) t->api.pids=ids;
        else{t->api.uids=(uid_t *)ids;t->api.nuid=va_arg(ap,int);}
        va_end(ap);
    }
    unsigned long long now,total;
    if(nx_system_times(&t->boot,&now,&total) || (t->count=nx_processes(&t->rows))<0){
        free(t);
        return NULL;
    }
    return &t->api;
}

void closeproc(PROCTAB *pt)
{
    struct table *t=(struct table *)pt;
    free(t->rows);
    free(t);
}

char **vectorize_this_str(const char *s)
{
    size_t len=strlen(s)+1;
    char *text=calloc(1,len+2*sizeof(char *)+7);
    if(!text) return NULL;
    char **v=(char **)(text+((len+7)&~(size_t)7));
    v[0]=memcpy(text,s,len);
    return v;
}

static void release(proc_t *p)
{
    free(p->cmd);
    free(p->cmdline);
    free(p->exe);
    if(p->cmdline_v) free(*p->cmdline_v);
    memset(p,0,sizeof *p);
}

proc_t *readproc(PROCTAB *pt,proc_t *p)
{
    struct table *t=(struct table *)pt;
    if(!p){errno=EINVAL;return NULL;}
    release(p);
    while(pt->i<t->count){
        struct nx_process *r=&t->rows[pt->i++];
        if(pt->pids){
            pid_t *id=pt->pids;
            while(*id && *id!=r->pid) id++;
            if(!*id) continue;
        }
        if(pt->uids){
            int i=0;
            while(i<pt->nuid && pt->uids[i]!=getuid()) i++;
            if(i==pt->nuid) continue;
        }
        p->tid=p->tgid=r->pid;
        p->ppid=r->ppid;
        p->nlwp=r->threads;
        p->session=r->session;
        p->priority=r->priority;
        p->euid=p->ruid=p->suid=p->fuid=getuid();
        p->egid=p->rgid=p->sgid=p->fgid=getgid();
        p->euser=p->ruser=p->suser=p->fuser="nixspan";
        p->egroup=p->rgroup=p->sgroup=p->fgroup="nixspan";
        p->state=r->state;
        p->tpgid=-1;
        p->rss=p->resident=(unsigned long)(r->resident/4096);
        p->size=(unsigned long)(r->virtual_size/4096);
        p->vm_size=(unsigned long)(r->virtual_size/1024);
        p->vm_rss=(unsigned long)(r->resident/1024);
        p->vsize=r->virtual_size>ULONG_MAX?ULONG_MAX:(unsigned long)r->virtual_size;
        p->utime=r->user/100000;
        p->stime=r->kernel/100000;
        p->start_time=r->created>t->boot?(r->created-t->boot)/100000:0;
        const char *cmd=r->pid==getpid()?nx_applet:r->name;
        char path[80];
        snprintf(path,sizeof path,"/bin/%s.exe",r->name);
        p->cmd=strdup(cmd);
        p->cmdline=strdup(cmd);
        p->exe=strdup(path);
        p->cmdline_v=vectorize_this_str(cmd);
        if(!p->cmd || !p->cmdline || !p->exe || !p->cmdline_v){
            release(p);
            errno=ENOMEM;
            return NULL;
        }
        return p;
    }
    errno=0;
    return NULL;
}

proc_t *readeither(PROCTAB *pt,proc_t *p){return readproc(pt,p);}

struct stat_info {struct stat_result value;};
struct meminfo_info {struct meminfo_result value;};
int procps_stat_new(struct stat_info **out)
{
    *out=calloc(1,sizeof **out);
    return *out?0:-ENOMEM;
}
int procps_stat_unref(struct stat_info **out){free(*out);*out=NULL;return 0;}
int procps_meminfo_new(struct meminfo_info **out)
{
    *out=calloc(1,sizeof **out);
    return *out?0:-ENOMEM;
}
int procps_meminfo_unref(struct meminfo_info **out){free(*out);*out=NULL;return 0;}

struct stat_result *procps_stat_get(struct stat_info *info,enum stat_item item)
{
    unsigned long long boot,now,total;
    if(item!=STAT_SYS_TIME_OF_BOOT || nx_system_times(&boot,&now,&total)) return NULL;
    info->value.item=item;
    info->value.result.ul_int=(unsigned long)(boot/10000000-11644473600ULL);
    return &info->value;
}
struct meminfo_result *procps_meminfo_get(struct meminfo_info *info,enum meminfo_item item)
{
    unsigned long long boot,now,total;
    if(item!=MEMINFO_MEM_TOTAL || nx_system_times(&boot,&now,&total)) return NULL;
    info->value.item=item;
    info->value.result.ul_int=(unsigned long)(total/1024);
    return &info->value;
}

char *nl_langinfo(int item){return item==1?"UTF-8":"";}
char *nx_ctime(const time_t *value)
{
    static char text[32];
    struct tm tm;
    return localtime_r(value,&tm) && strftime(text,sizeof text,"%a %b %e %T %Y\n",&tm)?text:NULL;
}
