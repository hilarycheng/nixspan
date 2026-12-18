#include "terminal.h"
#include "posix.h"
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
static void number(unsigned x)
{
    static char buf[16];
    char *p=buf+15;
    do{*--p=(char)('0'+x%10);x/=10;}while(x);
    show(1,p);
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
    if(left<0 || right<0 || left==RECV || right==SEND) return 2;
    if(pipe(f)) return 125;
    int x=launch(left,f[1],f[0]);
    close(f[1]);
    int y=x>0?launch(right,f[0],-1):-1;
    close(f[0]);
    int l=collect(x),r=collect(y);
    return r?r:l;
}
static int command(char *s)
{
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
            if(*v<'0' || *v>'9') return 2;
            code=code*10+*v-'0';
            if(code>255) return 2;
        }
        term->exit_now=1;return code;
    }
    int i=image(s);
    if(i<0) return nsh_line(s,1);
    if(i==SEND || i==RECV) return 2;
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
    char *p=line;
    while(*p && !term->exit_now){
        char *s=p,quote=0;
        int complex=0;
        while(*p){
            char c=*p++;
            if(quote){if(c==quote) quote=0;}
            else if(c==39 || c==34){quote=c;complex=1;}
            else if(c==';'){p[-1]=0;break;}
            else if(c=='|' || c=='<' || c=='>' || c=='&') complex=1;
        }
        s=trim(s);
        if(!*s) continue;
        if(quote) last=2;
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
        if(last==2) show(2,"nsh: Command syntax error");
        if(last==125) show(2,"nsh: Failed to launch or wait");
    }
    if(once) term->exit_now=1;
    term->status=last;
}
