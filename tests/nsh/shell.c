#include "terminal.h"
#include "internal.h"
#include "jobs.h"

const char *const names[COMMANDS]={"./empty.exe","./true.exe","./send.exe","./recv.exe"};
static char line[LINE];
static int last;
static int space(char c){return c==' ' || c=='\t';}
static char *trim(char *s)
{
    while(space(*s)) ++s;
    char *end=s;
    while(*end) ++end;
    while(end>s && space(end[-1])) *--end=0;
    return s;
}
static int eq(const char *a,const char *b)
{
    while(*a && *a==*b){++a;++b;}
    return *a==*b;
}
static int show(int f,const char *s)
{
    size_t n=0;
    while(s[n]) ++n;
    return write(f,s,n)==(ssize_t)n && write(f,"\n",1)==1?0:1;
}
static char *decimal(unsigned x)
{
    static char buf[16];
    char *p=buf+15;
    do{*--p=(char)('0'+x%10);x/=10;}while(x);
    return p;
}
static void number(unsigned x){show(1,decimal(x));}

enum { BACKGROUND=2 };
static struct {pid_t pid; char name[256];} jobs[BACKGROUND];
static pid_t latest;

static void reap(void)
{
    for(int i=0;i<BACKGROUND;i++){
        pid_t id=jobs[i].pid;
        if(id && waitpid(id,NULL,WNOHANG)==id) jobs[i].pid=0;
    }
}

static int start_job(char *s)
{
    char *args[ARG_LIMIT+1];
    if(nsh_arguments(s,args)<1 || !args[0][0]) return NSH_SYNTAX;
    size_t n=0;
    for(;args[0][n];n++){
        unsigned char c=(unsigned char)args[0][n];
        if(n>=sizeof jobs[0].name-1 || c<32 || c==127) return NSH_SYNTAX;
    }
    for(int i=0;i<BACKGROUND;i++){
        if(jobs[i].pid) continue;
        pid_t id=rt_spawnvp(args[0],args,NULL);
        if(id<0) return errno==ENOENT?127:126;
        for(size_t j=0;j<=n;j++) jobs[i].name[j]=args[0][j];
        latest=jobs[i].pid=id;
        number((unsigned)id);
        return 0;
    }
    show(2,"nsh: background job limit reached");
    return 1;
}

static int process_row(pid_t id,const char *name)
{
    const char *p=decimal((unsigned)id);
    size_t n=0;
    while(p[n]) ++n;
    if(write(1,p,n)!=(ssize_t)n || write(1,"\t",1)!=1) return 1;
    return show(1,name);
}

static int list_jobs(void)
{
    if(show(1,"PID\tCOMMAND") || process_row(getpid(),"nsh")) return 1;
    for(int i=0;i<BACKGROUND;i++)
        if(jobs[i].pid && process_row(jobs[i].pid,jobs[i].name)) return 1;
    return 0;
}

static int stop_job(char *s)
{
    char *args[ARG_LIMIT+1];
    int n=nsh_arguments(s,args),sig=15;
    if(n!=2 && n!=3) return NSH_SYNTAX;
    if(n==3){
        if(eq(args[1],"-0")) sig=0;
        else if(eq(args[1],"-9") || eq(args[1],"-KILL")) sig=9;
        else if(!eq(args[1],"-15") && !eq(args[1],"-TERM")) return NSH_SYNTAX;
    }
    char *p=args[n-1];
    pid_t target=0;
    if(eq(p,"$!")) target=latest;
    else for(;*p;p++){
        if(*p<'0' || *p>'9' || target>(MAXLONG-(*p-'0'))/10) return NSH_SYNTAX;
        target=target*10+(*p-'0');
    }
    for(int i=0;i<BACKGROUND;i++){
        if(!target || jobs[i].pid!=target) continue;
        if(rt_stop_child(target,sig)) break;
        if(sig){
            if(waitpid(target,NULL,0)!=target) return 125;
            jobs[i].pid=0;
        }
        return 0;
    }
    show(2,"kill: no such background job");
    return 1;
}
static int image(char *s)
{
    for(int i=0;i<COMMANDS;++i) if(eq(s,names[i])) return i;
    return -1;
}
static int collect(int id)
{
    static int st;
    if(id<1 || waitpid(id,&st,0)!=id || !WIFEXITED(st)) return 125;
    return WEXITSTATUS(st);
}
static int launch(int which,int endpoint,int unused)
{
    if(!term->clone) return start_image(which,endpoint);
    pid_t pid=fork();
    if(pid!=0) return pid;
    if(unused>=0) close(unused);
    int target=start_image(which,endpoint);
    if(endpoint>=0) close(endpoint);
    _exit(collect(target));
}
static int pipeline(char *a,char *b)
{
    static int f[2];
    int left=image(trim(a)),right=image(trim(b));
    if(left<0 || right<0 || left==RECV || right==SEND) return NSH_SYNTAX;
    if(pipe(f)) return 125;
    int x=launch(left,f[1],f[0]);
    close(f[1]);
    int y=x>0?launch(right,f[0],-1):-1;
    close(f[0]);
    int l=collect(x),r=collect(y);
    return r?r:l;
}
static int tty_command(char *s)
{
    char *args[ARG_LIMIT+1];
    if(nsh_arguments(s,args)<1 || !args[0][0]) return 2;
    if(!term->tty.section) return 126;
    pid_t pid=rt_spawnvp(args[0],args,&term->tty);
    return pid<0?(errno==ENOENT?127:126):collect(pid);
}

static int command(char *s)
{
    if(eq(s,"ps")) return list_jobs();
    if(eq(s,"kill") || (s[0]=='k' && s[1]=='i' && s[2]=='l' && s[3]=='l' && space(s[4])))
        return stop_job(s);
    if(eq(s,"true")) return 0;
    if(eq(s,"false")) return 1;
    if(eq(s,"pwd")) return show(1,term->cwd);
    if(eq(s,"pid")) {number((unsigned)getpid());return 0;}
    if(eq(s,"echo")) return show(1,"");
    if(s[0]=='e' && s[1]=='c' && s[2]=='h' && s[3]=='o' && space(s[4])){
        s=trim(s+5);
        if(eq(s,"$?")) {number((unsigned)last);return 0;}
        return show(1,s);
    }
    if(s[0]=='e' && s[1]=='x' && s[2]=='i' && s[3]=='t' && (!s[4] || space(s[4]))){
        char *v=trim(s+4);
        int code=*v?0:last;
        for(;*v;++v) {
            if(*v<'0' || *v>'9') return NSH_SYNTAX;
            code=code*10+*v-'0';
            if(code>255) return NSH_SYNTAX;
        }
        term->exit_now=1;return code;
    }
    int i=image(s);
    if(i<0) return nsh_line(s,1);
    if(i==SEND || i==RECV) return NSH_SYNTAX;
    return collect(launch(i,-1,-1));
}
void serve(void)
{
    if(term->check){term->status=api_test();term->exit_now=1;return;}
    int once=term->exit_now;
    term->exit_now=0;
    ssize_t n=read(0,line,LINE-1);
    if(n<0 || n>=LINE) _exit(120);
    line[n]=0;
    /* A terminal client owns the entire request. Never share a line with
       another client, a pipeline, a redirection or a background job. */
    char *p=trim(line);
    const char *prefix="tty-run";
    size_t k=0;
    while(prefix[k] && p[k]==prefix[k]) ++k;
    if(!prefix[k] && space(p[k])){
        reap();
        term->status=last=tty_command(p+k);
        term->exit_now=once;
        return;
    }
    while(*p && !term->exit_now){
        char *s=p,quote=0;
        int complex=0;
        char *amp=NULL;
        while(*p){
            char c=*p++;
            if(quote){if(c==quote) quote=0;}
            else if(c==39 || c==34){quote=c;complex=1;}
            else if(c==';'){p[-1]=0;break;}
            else if(c=='|' || c=='<' || c=='>' || c=='&'){
                complex=1;
                if(c=='&') amp=p-1;
            }
        }
        s=trim(s);
        if(!*s) continue;
        reap();
        if(quote) last=NSH_SYNTAX;
        else if(amp && !amp[1]){
            *amp=0;
            last=start_job(trim(s));
        }
        else if(!complex) last=command(s);
        else{
            static char legacy[LINE];
            char *right=NULL;
            size_t i=0;
            for(;s[i];i++){
                legacy[i]=s[i];
                if(s[i]=='|' && !right){legacy[i]=0;right=legacy+i+1;}
            }
            legacy[i]=0;
            if(right && image(trim(legacy))>=0 && image(trim(right))>=0)
                last=pipeline(legacy,right);
            else last=nsh_line(s,1);
        }
        if(term->exit_now) break;
        if(last==127) show(2,"nsh: Command not found");
        if(last==NSH_SYNTAX){last=2;show(2,"nsh: Command syntax error");}
        if(last==125) show(2,"nsh: Failed to launch or wait");
    }
    if(once) term->exit_now=1;
    term->status=last;
}
