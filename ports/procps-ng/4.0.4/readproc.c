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

/* pkill calls kill only after libproc has closed its enumeration.
   Keep the matching image names until that short-lived tool exits. */
static struct nx_process *selected;
static int selected_count;

int nx_procps_kill(pid_t pid,int sig)
{
    for(int i=0;i<selected_count;i++){
        if(selected[i].pid!=pid) continue;
        if(nx_process_signal(pid,selected[i].name,sig)) return 0;
        errno=EPERM;
        return -1;
    }
    errno=ESRCH;
    return -1;
}

void closeproc(PROCTAB *pt)
{
    struct table *t=(struct table *)pt;
    if(!strcmp(nx_applet,"pkill")){
        free(selected);
        selected=t->rows;
        selected_count=t->count;
    }else free(t->rows);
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

enum { CPUs=64, FIELDS=32 };
struct stat_info {
    struct stat_result value;
    struct stat_reaped all;
    struct stat_reap cpus,numa;
    struct stat_stack *index[CPUs+1],stack[CPUs+1];
    struct stat_result cells[CPUs+1][FIELDS];
    struct nx_ticks previous[CPUs+1];
};
struct meminfo_info {
    time_t sampled;
    unsigned long long total,available;
    struct meminfo_result value,values[FIELDS];
    struct meminfo_stack stack;
};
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
static struct meminfo_result mem_value(enum meminfo_item item,unsigned long long total,
                                       unsigned long long available)
{
    unsigned long long bytes=0;
    switch(item){
    case MEMINFO_MEM_TOTAL:bytes=total;break;
    case MEMINFO_MEM_FREE:case MEMINFO_MEM_AVAILABLE:bytes=available;break;
    case MEMINFO_MEM_USED:bytes=total-available;break;
    default:break;
    }
    return (struct meminfo_result){.item=item,.result.ul_int=(unsigned long)(bytes/1024)};
}

struct meminfo_result *procps_meminfo_get(struct meminfo_info *info,enum meminfo_item item)
{
    /* Match libproc2's one-second cache for individual field requests. */
    if(!info){errno=EINVAL;return NULL;}
    time_t now=time(NULL);
    if(!info->total || info->sampled!=now){
        if(nx_memory(&info->total,&info->available)) return NULL;
        info->sampled=now;
    }
    info->value=mem_value(item,info->total,info->available);
    return &info->value;
}

char *nl_langinfo(int item){return item==1?"UTF-8":"";}
char *nx_ctime(const time_t *value)
{
    static char text[32];
    struct tm tm;
    return localtime_r(value,&tm) && strftime(text,sizeof text,"%a %b %e %T %Y\n",&tm)?text:NULL;
}

struct stat_reaped *procps_stat_reap(struct stat_info *s,enum stat_reap_type which,
                                     enum stat_item *items,int n)
{
    (void)which;
    struct nx_ticks current[CPUs+1]={0};
    int count=nx_cpu_times(current,CPUs);
    if(count<1 || n<1 || n>FIELDS) return NULL;
    s->cpus.total=count;
    s->cpus.stacks=s->index;
    s->all=(struct stat_reaped){s->stack+count,&s->cpus,&s->numa};
    for(int i=0;i<=count;i++){
        struct nx_ticks cur=current[i],prev=s->previous[i];
        if(i<count){
            current[count].user+=cur.user;
            current[count].system+=cur.system;
            current[count].idle+=cur.idle;
            s->index[i]=s->stack+i;
        }
        s->previous[i]=cur;
        s->stack[i].head=s->cells[i];
        unsigned long long u=cur.user-prev.user,k=cur.system-prev.system,idle=cur.idle-prev.idle;
        for(int j=0;j<n;j++){
            struct stat_result *r=&s->cells[i][j];
            *r=(struct stat_result){.item=items[j]};
            switch(items[j]){
            case STAT_TIC_ID:r->result.s_int=i==count?STAT_SUMMARY_ID:i;break;
            case STAT_TIC_NUMA_NODE:r->result.s_int=STAT_NODE_INVALID;break;
            case STAT_TIC_DELTA_USER:case STAT_TIC_SUM_DELTA_USER:r->result.sl_int=(long)u;break;
            case STAT_TIC_DELTA_SYSTEM:case STAT_TIC_SUM_DELTA_SYSTEM:r->result.sl_int=(long)k;break;
            case STAT_TIC_DELTA_IDLE:r->result.sl_int=(long)idle;break;
            case STAT_TIC_SUM_DELTA_TOTAL:r->result.sl_int=(long)(u+k+idle);break;
            default:break;
            }
        }
    }
    return &s->all;
}

struct meminfo_stack *procps_meminfo_select(struct meminfo_info *m,enum meminfo_item *items,int n)
{
    unsigned long long total,avail;
    if(n<1 || n>FIELDS || nx_memory(&total,&avail)) return NULL;
    m->stack.head=m->values;
    for(int i=0;i<n;i++) m->values[i]=mem_value(items[i],total,avail);
    return &m->stack;
}

int procps_linux_version(void){return 0;}
const char *procps_ns_get_name(int id){(void)id;return "-";}
char *procps_uptime_sprint(void)
{
    static char text[96];
    double seconds;
    if(procps_uptime(&seconds,NULL)) return "?";
    time_t now=time(NULL);
    struct tm tm;
    if(!localtime_r(&now,&tm)) return "?";
    unsigned t=(unsigned)seconds;
    snprintf(text,sizeof text,"%02d:%02d:%02d up %u days, %02u:%02u",
             tm.tm_hour,tm.tm_min,tm.tm_sec,t/86400,t/3600%24,t/60%60);
    return text;
}
