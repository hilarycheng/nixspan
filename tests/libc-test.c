#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <time.h>
#include <stdint.h>
#include <ctype.h>
#ifdef NATIVE
#include <fnmatch.h>
#include <regex.h>
#include <strings.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#endif
#include <unistd.h>
#include <sys/mman.h>
#include "metrics.h"
#define CHECK(x) do{if(!(x)) return __LINE__;}while(0)
static Samples samples;
static char source[256],dest[256];
static volatile size_t sink;

#ifdef NATIVE
static int exit_stage;
static void last_exit(void){if(exit_stage!=1) _exit(121);}
static void first_exit(void){exit_stage=1;}
#endif

static int strings(void)
{
#ifdef NATIVE
    errno=EIO;
    CHECK(!strcmp(strerror(ENOENT),"No such file or directory") && errno==EIO);
    CHECK(!strcmp(strerror(-1),"Unknown error"));
    struct timespec now;
    CHECK(!clock_gettime(CLOCK_REALTIME,&now) && now.tv_sec>0 &&
          now.tv_nsec>=0 && now.tv_nsec<1000000000);
    struct timespec first_tick,last_tick;
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&first_tick) && first_tick.tv_sec>=0 &&
          first_tick.tv_nsec>=0 && first_tick.tv_nsec<1000000000);
    CHECK(!clock_gettime(CLOCK_MONOTONIC,&last_tick) && last_tick.tv_nsec>=0 && last_tick.tv_nsec<1000000000);
    CHECK(last_tick.tv_sec>first_tick.tv_sec || (last_tick.tv_sec==first_tick.tv_sec && last_tick.tv_nsec>=first_tick.tv_nsec));
    CHECK(clock_gettime(CLOCK_MONOTONIC,NULL)<0 && errno==EFAULT);
    CHECK(clock_settime(CLOCK_MONOTONIC,&last_tick)<0 && errno==EINVAL);
    CHECK(clock_gettime(-1,&now)<0 && errno==EINVAL);
    CHECK(clock_settime(CLOCK_REALTIME,&now)<0 && errno==ENOTSUP);
    now.tv_nsec=-1;
    CHECK(clock_settime(CLOCK_REALTIME,&now)<0 && errno==EINVAL);
    char host[12]="!";
    CHECK(!setenv("COMPUTERNAME","host.local",1));
    CHECK(gethostname(host,10)<0 && errno==ENAMETOOLONG && host[0]=='!');
    CHECK(!gethostname(host,11) && !strcmp(host,"host.local"));
    CHECK(sethostname("other",5)<0 && errno==ENOTSUP);
    CHECK(!gethostname(host,11) && !strcmp(host,"host.local"));
    CHECK(sysconf(_SC_ARG_MAX)==32766 && sysconf(-1)<0 && errno==EINVAL);
    CHECK(sysconf(_SC_LOGIN_NAME_MAX)==256 && getuid()==65534 && getgid()==65534);
    CHECK(geteuid()==getuid() && getegid()==getgid());
    CHECK(!getpwuid(0) && !getgrgid(0) && !getpwnam("root") && !getgrnam("root"));
    CHECK(getpwuid(getuid()) && getpwuid(getuid())==getpwnam("nixspan"));
    CHECK(getgrgid(getgid()) && getgrgid(getgid())==getgrnam("nixspan"));
    CHECK(umask(0)==0077 && umask(01777)==0 && umask(0077)==0777);
    volatile size_t excessive=SIZE_MAX/2+1;
    char *held=malloc(1);
    CHECK(held);
    held[0]='a';
    CHECK(!reallocarray(held,excessive,2) && errno==ENOMEM && held[0]=='a');
    free(held);
    CHECK(!fnmatch("**/?.[a-z]","d/\u9999.c",0));
    CHECK(!fnmatch("[!0-9][[:digit:]]\\*","a5*",0));
    CHECK(!fnmatch("[]a]x","]x",0) && !fnmatch("abc[","abc[",0));
    CHECK(fnmatch("?", "\u9999\u6e2f",0)==FNM_NOMATCH);
    CHECK(fnmatch("*a*a*a*a*b","aaaaaaaaaaaaaaaa",0)==FNM_NOMATCH);
    CHECK(!fnmatch("x","x",FNM_PATHNAME));
    CHECK(!fnmatch("*","a/b",0) && fnmatch("*","a/b",FNM_PATHNAME)==FNM_NOMATCH);
    CHECK(!fnmatch("a/*","a/b",FNM_PATHNAME));
    CHECK(fnmatch("a?b","a/b",FNM_PATHNAME)==FNM_NOMATCH);
    CHECK(fnmatch("a[/]b","a/b",FNM_PATHNAME)==FNM_NOMATCH);
    CHECK(fnmatch("a/*","a/.b",FNM_PATHNAME|FNM_PERIOD)==FNM_NOMATCH);
    CHECK(!fnmatch("a/.*","a/.b",FNM_PATHNAME|FNM_PERIOD));
    CHECK(fnmatch("\\*","*",FNM_NOESCAPE)==FNM_NOMATCH);
    CHECK(!fnmatch("X","x",FNM_CASEFOLD));
    errno=0;
    CHECK(fnmatch("x","x",0x40000000)<0 && errno==EINVAL);
    CHECK(!atexit(last_exit) && !atexit(first_exit));
    CHECK(abs(-42)==42 && !*strchrnul("abc",'d') && *strchrnul("abc",'b')=='b');
    flockfile(stdout);
    flockfile(stdout);
    funlockfile(stdout);
    funlockfile(stdout);
    time_t instant=1710054000;
    struct tm wall,utc;
    CHECK(!unsetenv("TZ") && localtime_r(&instant,&wall) && gmtime_r(&instant,&utc));
    CHECK(mktime(&wall)==instant && utc.tm_hour==7);
    __declspec(dllimport) long __stdcall RtlSystemTimeToLocalTime(const long long *,long long *);
    long long now_ticks=(time(NULL)+11644473600LL)*10000000LL,local_ticks;
    time_t now_seconds=now_ticks/10000000LL-11644473600LL;
    CHECK(!RtlSystemTimeToLocalTime(&now_ticks,&local_ticks));
    CHECK(localtime_r(&now_seconds,&wall) && wall.tm_gmtoff==(local_ticks-now_ticks)/10000000LL);
    CHECK(!setenv("TZ","IST-5:30",1) && localtime_r(&instant,&wall));
    char zone[32];
    CHECK(strftime(zone,sizeof zone,"%Z %z %s",&wall)==20 && !strcmp(zone,"IST +0530 1710054000"));
    CHECK(!setenv("TZ","EST5EDT,M3.2.0,M11.1.0",1));
    CHECK(localtime_r(&instant,&wall) && wall.tm_isdst && wall.tm_hour==3 && mktime(&wall)==instant);
    --instant;
    CHECK(localtime_r(&instant,&wall) && !wall.tm_isdst && wall.tm_hour==1 && mktime(&wall)==instant);
    CHECK(!setenv("TZ","UTC0",1));
    struct tm date={0};
    CHECK(strptime("202402291234.56","%Y%m%d%H%M.%S",&date));
    CHECK(mktime(&date)==1709210096 && date.tm_yday==59 && date.tm_wday==4);
    CHECK(!strptime("20230229","%Y%m%d",&date));
    time_t epoch=0;
    struct tm *start=localtime(&epoch);
    CHECK(start && start->tm_year==70 && start->tm_mon==0 && start->tm_mday==1);
    char stamp[20];
    CHECK(strftime(stamp,sizeof stamp,"%b %d %H:%M",start)==12 && !strcmp(stamp,"Jan 01 00:00"));
    stamp[12]='!';
    CHECK(!strftime(stamp,12,"%b %d %H:%M",start) && !stamp[0] && stamp[12]=='!');
    CHECK(strftime(stamp,20,"%F %T",start)==19 && !strcmp(stamp,"1970-01-01 00:00:00"));
    CHECK(strftime(stamp,20,"%a %e %s %z",start)==14 && !strcmp(stamp,"Thu  1 0 +0000"));
    CHECK(strftime(stamp,20,"%A %B",start)==16 && !strcmp(stamp,"Thursday January"));
    CHECK(strftime(stamp,20,"%h",start)==3 && !strcmp(stamp,"Jan"));
    stamp[8]='!';
    CHECK(!strftime(stamp,8,"%A",start) && !stamp[0] && stamp[8]=='!');
    struct tm invalid=*start;
    invalid.tm_wday=7;
    invalid.tm_mon=-1;
    CHECK(!strftime(stamp,20,"%A",&invalid) && !strftime(stamp,20,"%B",&invalid));
    CHECK(!strftime(stamp,10,"%F",start) && !stamp[0]);
    CHECK(!strftime(stamp,20,"%Q",start) && !stamp[0]);
#endif
    char a[]="abcdef";
    CHECK(memmove(a+1,a,5)==a+1 && !strcmp(a,"aabcde"));
    CHECK(memmove(a,a+1,5)==a && !strcmp(a,"abcdee"));
    CHECK(memcmp("\xff","a",1)>0 && !strncmp("a","b",0));
    CHECK(strchr(a,0)==a+6 && strrchr(a,'e')==a+5 && strstr(a,"cd")==a+2);
    CHECK(!strstr(a,"longer") && !memchr(a,0,6));
    char *copy=strdup(a);
    CHECK(copy && !strcmp(copy,a));
    free(copy);
    char *p=mmap(NULL,131072,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    CHECK(p!=MAP_FAILED && !mprotect(p+65536,65536,PROT_NONE));
    char *edge=p+65536-17;
    memset(edge,'a',17);
    CHECK(strnlen(edge,17)==17 && !memchr(edge,0,17));
    copy=strndup(edge,17);
    CHECK(copy && strlen(copy)==17 && !memcmp(copy,edge,17));
    free(copy);
    edge[16]=0;
#ifdef NATIVE
    edge[15]='\xe2';
    CHECK(!fnmatch("?",edge+15,0));
    edge[15]='[';
    CHECK(!fnmatch(edge+15,"[",0));
    regex_t re;
    CHECK(regcomp(&re,edge+15,REG_EXTENDED)==REG_BADPAT);
    CHECK(regcomp(&re,"(abc)\\1",REG_EXTENDED)==REG_ESUBREG);
    CHECK(regcomp(&re,"(a{255}){255}",REG_EXTENDED)==REG_ESPACE);
    CHECK(regcomp(&re,"(((((((((((((((((((((((((((((((((",REG_EXTENDED)==REG_ESPACE);
    CHECK(!regcomp(&re,"^\\(a\\|b\\)\\{2,4\\}$",REG_ICASE|REG_NOSUB));
    CHECK(!regexec(&re,"aBba",0,NULL,0) && regexec(&re,"aaaaa",0,NULL,0)==REG_NOMATCH);
    regfree(&re);
    CHECK(!regcomp(&re,"^(a*|b?)*$",REG_EXTENDED));
    CHECK(regexec(&re,edge,0,NULL,0)==REG_NOMATCH);
    edge[15]='a';
    CHECK(!regexec(&re,edge,0,NULL,0) && !regexec(&re,"",0,NULL,0));
    regfree(&re);
    regmatch_t match[5];
    CHECK(!regcomp(&re,"(a|ab)(c)?",REG_EXTENDED) && re.re_nsub==2);
    CHECK(!regexec(&re,"\u9999\u6e2fab",5,match,0));
    CHECK(match[0].rm_so==6 && match[0].rm_eo==8 && match[1].rm_so==6 && match[1].rm_eo==8);
    CHECK(match[2].rm_so==-1 && match[2].rm_eo==-1 && match[4].rm_so==-1);
    CHECK(!regexec(&re,"abc",0,NULL,0) && !regexec(&re,"abc",3,match,0));
    CHECK(match[0].rm_so==0 && match[0].rm_eo==3 && match[2].rm_so==2 && match[2].rm_eo==3);
    match[1].rm_so=77;
    CHECK(!regexec(&re,"xab",1,match,0) && match[0].rm_so==1 && match[0].rm_eo==3 && match[1].rm_so==77);
    regfree(&re);
    CHECK(!regcomp(&re,"^\\(a*\\)\\(a*\\)$",0) && re.re_nsub==2);
    CHECK(!regexec(&re,"aaa",3,match,0) && match[1].rm_eo==3 && match[2].rm_so==3);
    CHECK(regexec(&re,"aaa",1,match,REG_NOTBOL)==REG_NOMATCH);
    CHECK(regexec(&re,"aaa",1,match,REG_NOTEOL)==REG_NOMATCH);
    regfree(&re);
    CHECK(!regcomp(&re,"(a?)*",REG_EXTENDED));
    CHECK(!regexec(&re,"",2,match,0) && match[1].rm_so==0 && match[1].rm_eo==0);
    regfree(&re);
    CHECK(!regcomp(&re,"(a?){1,2}",REG_EXTENDED));
    CHECK(!regexec(&re,"a",2,match,0) && match[1].rm_so==0 && match[1].rm_eo==1);
    regfree(&re);
    CHECK(!regcomp(&re,"(a*|b?)*z",REG_EXTENDED));
    char many[802];
    memset(many,'a',800);
    many[800]='z';many[801]=0;
    CHECK(!regexec(&re,many,2,match,0) && match[0].rm_so==0 && match[0].rm_eo==801);
    regfree(&re);
    CHECK(!strncasecmp(edge,"AAAAAAAAAAAAAAAA",16));
    char error[4]={'!','!','!','!'};
    CHECK(regerror(REG_BADPAT,NULL,error,3)>3 && !error[2] && error[3]=='!');
    FILE *view=fmemopen(edge,16,"r");
    char *record=NULL;
    size_t cap=0;
    CHECK(view && fileno(view)<0 && getline(&record,&cap,view)==16);
    CHECK(!strcmp(record,edge) && feof(view) && ftell(view)==16);
    CHECK(fseek(view,1,SEEK_END)<0 && !fseek(view,-1,SEEK_END) && getc(view)=='a');
    CHECK(fgetc(view)==EOF && feof(view));
    CHECK(ungetc(EOF,view)==EOF && feof(view));
    CHECK(ungetc('Z',view)=='Z' && !feof(view) && ftell(view)==15);
    CHECK(ungetc('Y',view)==EOF && getline(&record,&cap,view)==1 && !strcmp(record,"Z"));
    CHECK(ftell(view)==16 && edge[15]=='a' && !fseek(view,2,SEEK_SET));
    CHECK(ungetc('X',view)=='X' && !fseek(view,0,SEEK_CUR) && ftell(view)==1);
    CHECK(ungetc('Y',view)=='Y' && fread(record,1,3,view)==3 && !memcmp(record,"Yaa",3));
    CHECK(ftell(view)==3 && ungetc('X',view)=='X' && !fpurge(view));
    CHECK(ftell(view)==3 && !fclose(view) && !fmemopen(edge,SIZE_MAX,"r"));
    free(record);
#endif
    CHECK(strspn(edge,"ba")==16 && strcspn(edge,"b")==16 && !strpbrk(edge,"b"));
    CHECK(strpbrk(edge,"a")==edge && !strspn(edge,"") && strcspn(edge,"")==16);
    CHECK(strlen(edge)==16 && !munmap(p,131072));
    memset(source,'x',sizeof source-1);
    return 0;
}

static int batch(int which)
{
    size_t (*volatile length)(const char *)=strlen;
    void *(*volatile move)(void *,const void *,size_t)=memcpy;
    for(int j=0;j<256;j++){
        if(which) move(dest,source,sizeof dest);
        else sink=length(source);
    }
    CHECK(which?!memcmp(dest,source,sizeof dest):sink==255);
    return 0;
}

static int compare_int(const void *a,const void *b)
{
    int x=*(const int *)a,y=*(const int *)b;
    return (x>y)-(x<y);
}

static int searches(void)
{
    int values[]={INT_MIN,-4,0,2,7,INT_MAX};
    size_t count=sizeof values/sizeof values[0];
    for(size_t i=0;i<count;i++){
        int key=values[i];
        CHECK(bsearch(&key,values,count,sizeof key,compare_int)==&values[i]);
    }
    int key=1;
    CHECK(!bsearch(&key,values,count,sizeof key,compare_int));
    CHECK(!bsearch(&key,values,0,sizeof key,compare_int));
    int items[]={INT_MAX,7,-4,0,2,INT_MIN,7};
    qsort(items,7,sizeof *items,compare_int);
    CHECK(!memcmp(items,values,5*sizeof *items) && items[5]==7 && items[6]==INT_MAX);
    qsort(items,0,sizeof *items,compare_int);
    CHECK(items[0]==INT_MIN);
#ifdef NATIVE
    errno=0;
    qsort(items,SIZE_MAX,sizeof *items,compare_int);
    CHECK(errno==EOVERFLOW && items[0]==INT_MIN);
    errno=0;
    CHECK(!bsearch(&key,values,SIZE_MAX,sizeof key,compare_int) && errno==EOVERFLOW);
#endif
    return 0;
}

static int conversions(void)
{
    char *end;
    const char *bad="  -x";
    CHECK(toupper('q')=='Q' && tolower('Y')=='y' && toupper(EOF)==EOF);
    CHECK(isxdigit('F') && !isxdigit('g') && iscntrl('\r') && !iscntrl(' '));
    CHECK(strtod(" -1.25e2k",&end)==-125 && *end=='k');
    CHECK(strtod(".125e+",&end)==0.125 && *end=='e');
    CHECK(!strtod(bad,&end) && end==bad);
    errno=0;
    CHECK(strtod("1e9999",&end)>0 && errno==ERANGE && !*end);
    errno=0;
    CHECK(strtod("-1e-9999",&end)==0 && errno==ERANGE && !*end);
    CHECK(!strtol(bad,&end,10) && end==bad);
    CHECK(strtol("  -0X2a!",&end,0)==-42 && *end=='!');
    CHECK(strtoul("0778",&end,0)==63 && *end=='8');
    CHECK(strtoul("-1",NULL,10)==ULONG_MAX && strtol("Z",NULL,36)==35);
    errno=0;
    CHECK(strtoll("-9223372036854775808",&end,10)==LLONG_MIN && !*end && !errno);
    CHECK(strtoll("9223372036854775807",NULL,10)==LLONG_MAX && !errno);
    CHECK(strtoull("18446744073709551615",NULL,10)==ULLONG_MAX && !errno);
    CHECK(strtoll("-92233720368547758090x",&end,10)==LLONG_MIN && errno==ERANGE && *end=='x');
    errno=0;
    CHECK(strtoull("18446744073709551616!",&end,10)==ULLONG_MAX && errno==ERANGE && *end=='!');
    errno=0;
    CHECK(strtol("999999999999999999999",NULL,10)==LONG_MAX && errno==ERANGE);
    CHECK(atoi("-123")==-123 && atoll("42")==42);
    return 0;
}

static int numbers(int which)
{
    for(int j=0;j<256;j++){
        if(which) sink=(size_t)strtoull("fedcba9876543210",NULL,16);
        else sink=(size_t)strtoll("1234567890123456",NULL,10);
    }
    CHECK(sink==(which?0xfedcba9876543210ULL:1234567890123456ULL));
    return 0;
}

static FILE *stream;
static unsigned char payload[4096],received[4096];

#ifdef NATIVE
static void at_exit_output(void){fputs("done",stdout);}

void rt_set_io(ssize_t (*)(void *,size_t),ssize_t (*)(int,const void *,size_t));
static char captured[16];
static size_t written;
static int attempts;
static ssize_t short_output(int fd,const void *data,size_t n)
{
    if(fd==1){
        attempts++;
        if(attempts==1){errno=EINTR;return -1;}
        if(attempts==3){errno=EIO;return -1;}
        if(n>2) n=2;
    }
    if(n>sizeof captured-written){errno=EIO;return -1;}
    memcpy(captured+written,data,n);
    written+=n;
    return (ssize_t)n;
}

static int buffered_output(void)
{
    Resources before=resources();
    rt_set_io(NULL,short_output);
    CHECK(fputc('!',stderr)=='!' && written==1);
    FILE *partial=fdopen(dup(1),"w");
    CHECK(partial && !setvbuf(partial,NULL,_IOFBF,8));
    CHECK(!fputs("abcde",partial) && written==1);
    CHECK(fflush(partial)==EOF && errno==EIO && ferror(partial) && written==3);
    clearerr(partial);
    CHECK(!fflush(partial) && written==6 && !memcmp(captured,"!abcde",6));
    CHECK(!fclose(partial) && resources_match(before));
    rt_set_io(NULL,NULL);
    char buf[16],user[6]={42,0,0,0,0,43};
    FILE *f=fopen("out.dat","w+b");
    CHECK(f && setvbuf(f,NULL,-1,0) && errno==EINVAL);
    CHECK(!setvbuf(f,user+1,_IOFBF,4));
    int fd=fileno(f);
    CHECK(fputs("abc",f)==0 && !lseek(fd,0,SEEK_CUR) && ftell(f)==3);
    CHECK(fputc('d',f)=='d' && lseek(fd,0,SEEK_CUR)==4);
    CHECK(user[0]==42 && user[5]==43);
    CHECK(!fputs("bad",f) && !fpurge(f) && ftell(f)==4);
    CHECK(!fputs("e",f) && !fseek(f,-1,SEEK_CUR) && fgetc(f)=='e');
    CHECK(!fclose(f) && resources_match(before));

    f=fopen("out.dat","w+b");
    CHECK(f && !setvbuf(f,NULL,_IOLBF,8));
    fd=fileno(f);
    CHECK(fwrite("a\nb\nc",1,5,f)==5 && lseek(fd,0,SEEK_CUR)==4 && ftell(f)==5);
    CHECK(!fflush(NULL) && lseek(fd,0,SEEK_CUR)==5);
    CHECK(!fputs("d",f) && freopen("next.dat","wb",f)==f);
    setbuf(f,NULL);
    CHECK(fputc('x',f)=='x' && lseek(fileno(f),0,SEEK_CUR)==1 && !fclose(f));
    f=fopen("out.dat","rb");
    CHECK(f && !setvbuf(f,user+1,_IOFBF,2));
    CHECK(fread(buf,1,6,f)==6 && !memcmp(buf,"a\nb\ncd",6) && !fclose(f));
    CHECK(resources_match(before));

    /* An unbuffered input request drains pending lines, not full buffers. */
    FILE *in=fopen("out.dat","rb"),*lines=fopen("lines.dat","wb");
    f=fopen("next.dat","wb");
    CHECK(in && lines && f && !setvbuf(lines,NULL,_IOLBF,0));
    setbuf(in,NULL);
    CHECK(!fputs("prompt",lines) && !fputs("wait",f));
    CHECK(!lseek(fileno(lines),0,SEEK_CUR) && getc(in)=='a');
    CHECK(lseek(fileno(lines),0,SEEK_CUR)==6 && !lseek(fileno(f),0,SEEK_CUR));
    CHECK(!fflush(NULL) && lseek(fileno(f),0,SEEK_CUR)==4);
    CHECK(!fclose(in) && !fclose(lines) && !fclose(f) && resources_match(before));

    for(int i=0;i<128;i++){
        int ends[2];
        CHECK(!pipe(ends));
        f=fdopen(ends[1],"w");
        CHECK(f && !fputs("ok",f));
        if(i%2){
            CHECK(!close(ends[0]));
            CHECK(fflush(NULL)==EOF && errno==EPIPE && ferror(f));
            CHECK(fclose(f)==EOF && errno==EPIPE);
        }else{
            CHECK(!fclose(f) && read(ends[0],buf,sizeof buf)==2 && !memcmp(buf,"ok",2));
            CHECK(!close(ends[0]));
        }
        CHECK(resources_match(before));
    }

    /* No flush on _exit. Normal exit drains after the registered handler. */
    for(int normal=0;normal<2;normal++){
        int ends[2],status;
        CHECK(!pipe(ends));
        pid_t child=fork();
        CHECK(child>=0);
        if(!child){
            if(close(ends[0]) || dup2(ends[1],1)!=1 || close(ends[1]) ||
               atexit(at_exit_output) || fputs("data",stdout)) _exit(111);
            if(normal) exit(0);
            _exit(0);
        }
        CHECK(!close(ends[1]) && waitpid(child,&status,0)==child && !status);
        CHECK(read(ends[0],buf,sizeof buf)==(normal?8:0));
        CHECK(!normal || !memcmp(buf,"datadone",8));
        CHECK(!close(ends[0]) && resources_match(before));
    }
    return 0;
}

static int buffered_input(void)
{
    size_t rt_heap_live(void);
    size_t baseline=rt_heap_live();
    static unsigned char src[2*BUFSIZ+7],dst[sizeof src+2];
    for(size_t i=0;i<sizeof src;i++) src[i]=(unsigned char)(1+i%251);
    src[0]=255;
    src[BUFSIZ-1]='A';
    src[BUFSIZ]='\n';
    FILE *f=fopen("read.dat","wb");
    CHECK(f && fwrite(src,1,sizeof src,f)==sizeof src && !fclose(f));
    f=fopen("read.dat","rb");
    CHECK(f && !fread(dst,0,SIZE_MAX,f) && !ftell(f) && rt_heap_live()==baseline);
    CHECK(getc(f)==255 && ftell(f)==1 && lseek(fileno(f),0,SEEK_CUR)==BUFSIZ);
    CHECK(rt_heap_live()==baseline+1);
    CHECK(ungetc('Z',f)=='Z' && ftell(f)==0 && fgetc(f)=='Z');
    CHECK(fread(dst,1,BUFSIZ-3,f)==BUFSIZ-3 && !memcmp(dst,src+1,BUFSIZ-3));
    char line[5];
    CHECK(fgets(line,sizeof line,f)==line && !memcmp(line,src+BUFSIZ-2,3) && !line[3]);
    CHECK(ftell(f)==BUFSIZ+1 && !fseek(f,-2,SEEK_CUR) && getc(f)=='A');
    char *record=NULL;
    size_t cap=0;
    CHECK(getline(&record,&cap,f)==1 && !strcmp(record,"\n"));
    free(record);
    CHECK(!fseek(f,-3,SEEK_END) && fread(dst,2,2,f)==1 && !memcmp(dst,src+sizeof src-3,3));
    CHECK(feof(f) && !ferror(f) && ungetc('Q',f)=='Q' && !feof(f));
    CHECK(fgetc(f)=='Q' && fgetc(f)==EOF && feof(f));
    rewind(f);
    CHECK(!feof(f) && getc(f)==255 && !fseek(f,0,SEEK_CUR) && ftell(f)==1);
    CHECK(getc(f)==src[1] && ungetc('X',f)=='X' && !fflush(f));
    CHECK(lseek(fileno(f),0,SEEK_CUR)==1 && getc(f)==src[1]);
    int alias=dup(fileno(f));
    CHECK(alias>=0 && !fclose(f) && read(alias,dst,1)==1 && dst[0]==src[2]);
    CHECK(!close(alias) && rt_heap_live()==baseline);
    f=fopen("read.dat","rb");
    CHECK(f);
    setbuf(f,NULL);
    CHECK(fread(dst,1,BUFSIZ-1,f)==BUFSIZ-1 && !memcmp(dst,src,BUFSIZ-1));
    CHECK(lseek(fileno(f),0,SEEK_CUR)==BUFSIZ-1 && rt_heap_live()==baseline);
    CHECK(ungetc('Z',f)=='Z' && fread(dst,1,3,f)==3 && !memcmp(dst,"ZA\n",3));
    CHECK(fread(dst,1,sizeof dst,f)==BUFSIZ+6 && !memcmp(dst,src+BUFSIZ+1,BUFSIZ+6));
    CHECK(feof(f) && !ferror(f) && !fclose(f) && rt_heap_live()==baseline);
    unsigned char *page=mmap(NULL,131072,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    CHECK(page!=MAP_FAILED && !mprotect(page+65536,65536,PROT_NONE));
    size_t mapped=rt_heap_live();
    unsigned char *edge=page+65536-BUFSIZ;
    f=fopen("read.dat","rb");
    CHECK(f && fread(edge,1,BUFSIZ,f)==BUFSIZ && !memcmp(edge,src,BUFSIZ));
    CHECK(rt_heap_live()==mapped && getc(f)=='\n');
    CHECK(fread(edge,1,BUFSIZ,f)==BUFSIZ && !memcmp(edge,src+BUFSIZ+1,BUFSIZ));
    CHECK(!fclose(f) && !munmap(page,131072));
    f=fopen("read.dat","r");
    CHECK(f && fgetc(f)==255);
    memset(dst,0xa5,sizeof dst);
    CHECK(fread(dst+1,1,sizeof src-1,f)==sizeof src-1 && !memcmp(dst+1,src+1,sizeof src-1));
    CHECK(dst[0]==0xa5 && dst[sizeof src]==0xa5 && !feof(f));
    CHECK(fgetc(f)==EOF && feof(f) && !ferror(f));
    rewind(f);
    CHECK(fread(dst,1,7,f)==7 && !memcmp(dst,src,7));
    volatile size_t huge=SIZE_MAX;
    CHECK(!fread(dst,huge,2,f) && ferror(f) && errno==EOVERFLOW && ftell(f)==7);
    clearerr(f);
    CHECK(!fseek(f,0,SEEK_SET) && getc(f)==255 && !fpurge(f) && ftell(f)==BUFSIZ);
    CHECK(getc(f)=='\n' && !fclose(f));
    f=fopen("read.dat","r+b");
    CHECK(f && fgetc(f)==255 && lseek(fileno(f),0,SEEK_CUR)==1);
    CHECK(!fseek(f,0,SEEK_CUR) && fputc('Z',f)=='Z' && !fseek(f,1,SEEK_SET));
    CHECK(fgetc(f)=='Z' && !fclose(f));
    int ends[2];
    CHECK(!pipe(ends) && write(ends[1],"ab",2)==2 && !close(ends[1]));
    f=fdopen(ends[0],"r");
    CHECK(f && getc(f)=='a' && ungetc('q',f)=='q' && !fflush(f));
    CHECK(getc(f)=='q' && getc(f)=='b' && getc(f)==EOF && feof(f) && !fclose(f));
    CHECK(!pipe(ends) && write(ends[1],"ab\nc\0d\nend",10)==10);
    f=fdopen(ends[0],"r");
    CHECK(f && fgets(line,1,f)==line && !line[0]);
    CHECK(fgets(line,3,f)==line && !strcmp(line,"ab"));
    CHECK(ungetc('x',f)=='x' && fgets(line,sizeof line,f)==line && !strcmp(line,"x\n"));
    CHECK(fgets(line,sizeof line,f)==line && !memcmp(line,"c\0d\n",5));
    CHECK(!close(ends[1]) && fgets(line,sizeof line,f)==line && !strcmp(line,"end"));
    CHECK(feof(f) && !fgets(line,sizeof line,f) && !ferror(f) && !fclose(f));
    CHECK(!pipe(ends) && write(ends[1],"a\nb",3)==3 && !close(ends[1]));
    f=fdopen(ends[0],"r");
    CHECK(f);
    setbuf(f,NULL);
    CHECK(fgets(line,sizeof line,f)==line && !strcmp(line,"a\n"));
    CHECK(read(ends[0],line,1)==1 && line[0]=='b' && !fclose(f));
    CHECK(rt_heap_live()==baseline);
    return 0;
}
#endif

static int streams(void)
{
    FILE *f=fopen("line.dat","w+b");
    CHECK(f);
    size_t zero=fwrite("x",0,10,f);
#if defined(__MSYS__) || defined(__CYGWIN__)
    if(zero) fprintf(stderr,"zero-size fwrite returned %zu\n",zero);
    CHECK(zero==0 || zero==10);
#else
    CHECK(!zero);
#endif
    CHECK(ftell(f)==0);
    CHECK(fputs("abc\n",f)>=0 && fputc(255,f)==255 && ftell(f)==5);
    rewind(f);
    char line[6];
    CHECK(fgets(line,sizeof line,f)==line && !strcmp(line,"abc\n"));
    CHECK(fgetc(f)==255 && fgetc(f)==EOF && feof(f) && !ferror(f));
    clearerr(f);
    CHECK(!feof(f) && !fseek(f,0,SEEK_SET));
    CHECK(fread(line,2,3,f)==2 && feof(f));
    CHECK(!fclose(f));
    f=fopen("line.dat","ab");
    CHECK(f && fputc('!',f)=='!' && !fclose(f));
    f=fopen("line.dat","rb");
#ifdef NATIVE
    char *record=NULL;
    size_t cap=0;
    CHECK(f && getline(&record,&cap,f)==4 && !strcmp(record,"abc\n"));
    CHECK(ftell(f)==4 && getc(f)==255 && fread(line,1,1,f)==1 && line[0]=='!');
    rewind(f);
    CHECK(getline(&record,&cap,f)==4 && !fseek(f,1,SEEK_CUR) && getc(f)=='!');
    rewind(f);
    CHECK(getline(&record,&cap,f)==4 && !fflush(f) && lseek(fileno(f),0,SEEK_CUR)==4);
    rewind(f);
    CHECK(getline(&record,&cap,f)==4 && ungetc('X',f)=='X' && !fpurge(f));
    CHECK(ftell(f)==6 && getc(f)==EOF && !fpurge(stdout));
    free(record);
#endif
    CHECK(f && !fseek(f,-1,SEEK_END) && fgetc(f)=='!');
    CHECK(fputc('x',f)==EOF && ferror(f));
    clearerr(f);
    CHECK(!ferror(f));
    CHECK(!fclose(f));
#ifdef NATIVE
    errno=0;
    CHECK(!fopen("line.dat","r++") && errno==EINVAL);
    f=fopen("line.dat","r+b");
    CHECK(f);
    volatile size_t huge=SIZE_MAX;
    CHECK(!fwrite(line,huge,2,f) && errno==EOVERFLOW && ferror(f));
    clearerr(f);
    CHECK(!fread(line,2,huge,f) && errno==EOVERFLOW && ferror(f) && ftell(f)==0);
    CHECK(!fclose(f));
#endif
    for(size_t i=0;i<sizeof payload;i++) payload[i]=(unsigned char)i;
    stream=fopen("bulk.dat","w+b");
    CHECK(stream && fwrite(payload,1,sizeof payload,stream)==sizeof payload && !fflush(stream));
    return 0;
}

static int bulk(int which)
{
    CHECK(!fseek(stream,0,SEEK_SET));
    if(which){
        CHECK(fwrite(payload,1,sizeof payload,stream)==sizeof payload && !fflush(stream));
    }else{
        CHECK(fread(received,1,sizeof received,stream)==sizeof received);
    }
    return 0;
}

static int formatting(void)
{
    char buf[128],guard[7];
    int (*volatile format)(char *restrict,size_t,const char *restrict,...)=snprintf;
    CHECK(format(NULL,0,"%s:%d","abc",42)==6);
    const char expected[]="[-00042] test 000000ff";
    for(size_t cap=0;cap<sizeof buf-1;cap++){
        memset(buf,'!',sizeof buf);
        CHECK(format(buf+1,cap,"[%+06d] %.4s %08x",-42,"testing",255u)==(int)sizeof expected-1);
        CHECK(buf[0]=='!' && buf[cap+1]=='!');
        if(cap){
            size_t n=cap<sizeof expected?cap-1:sizeof expected-1;
            CHECK(!memcmp(buf+1,expected,n) && !buf[n+1]);
        }
    }
    memset(guard,'!',sizeof guard);
    CHECK(format(guard+1,5,"%s","abcdef")==6 && !strcmp(guard+1,"abcd"));
    CHECK(guard[0]=='!' && guard[6]=='!');
    CHECK(format(guard+1,1,"x")==1 && guard[1]==0);
    CHECK(format(buf,sizeof buf,"%+06d %.3s %#x %zu",-42,"abcdef",42u,(size_t)8)==17);
    CHECK(!strcmp(buf,"-00042 abc 0x2a 8"));
    CHECK(format(buf,sizeof buf,"%lld %llu",LLONG_MIN,ULLONG_MAX)==41);
    CHECK(!strcmp(buf,"-9223372036854775808 18446744073709551615"));
    CHECK(format(buf,sizeof buf,"%*.*s|%#.0o|%.0u|%%",-5,2,"xyz",0u,0u)==10);
    CHECK(!strcmp(buf,"xy   |0||%"));
    CHECK(format(buf,sizeof buf,"%c%c",0,'!')==2 && !buf[0] && buf[1]=='!' && !buf[2]);
#ifdef NATIVE
    CHECK(format(buf,sizeof buf,"%Lu",18446744073709551615ULL)==20 &&
          !strcmp(buf,"18446744073709551615"));
    CHECK(format(buf,sizeof buf,"%Ld/%LX",-4294967296LL,0x100000000ULL)==21 &&
          !strcmp(buf,"-4294967296/100000000"));
    CHECK(format(buf,sizeof buf,"%Ls","invalid")<0 && errno==EINVAL);
#endif
#ifdef NATIVE
    int unchanged=27;
    CHECK(format(buf,sizeof buf,"%n",&unchanged)<0 && unchanged==27 && errno==EINVAL);
    CHECK(format(buf,sizeof buf,"%2147483648d",1)<0 && errno==EOVERFLOW);
    CHECK(format(NULL,0,"%*s!",INT_MAX,"x")<0 && errno==EOVERFLOW);
    CHECK(format(buf,sizeof buf,"%*s",INT_MIN,"x")<0 && errno==EOVERFLOW);
    CHECK(format(buf,sizeof buf,"%")<0 && !*buf);
    CHECK(format(buf,sizeof buf,"%q")<0 && errno==EINVAL);
#endif
    FILE *f=fopen("format.dat","w+b");
    CHECK(f && fprintf(f,"%0600d",42)==600 && ftell(f)==600);
    CHECK(!fseek(f,-3,SEEK_END) && fread(buf,1,3,f)==3 && !memcmp(buf,"042",3));
    CHECK(!fclose(f));
    int saved=dup(1);
    f=fopen("print.dat","w+b");
    CHECK(saved>=0 && f && dup2(fileno(f),1)==1);
    CHECK(printf("%s %d\n","value",42)==9 && !fflush(stdout));
    CHECK(dup2(saved,1)==1 && !close(saved));
    rewind(f);
    CHECK(fgets(buf,sizeof buf,f) && !strcmp(buf,"value 42\n"));
    CHECK(!fclose(f));
    return 0;
}

static int formatted(int which)
{
    char buf[64];
    int (*volatile format)(char *restrict,size_t,const char *restrict,...)=snprintf;
    if(which){
        for(unsigned i=0;i<256;i++) CHECK(format(buf,sizeof buf,"%s:%08x","id",i)==11);
        CHECK(!strcmp(buf,"id:000000ff"));
    }else{
        for(int i=0;i<256;i++) CHECK(format(buf,sizeof buf,"%d",100000+i)==6);
        CHECK(!strcmp(buf,"100255"));
    }
    return 0;
}

int main(int argc,char **argv)
{
    (void)argc;(void)argv;
    int rc=strings();
    if(!rc) rc=searches();
    if(!rc) rc=batch(0);
    if(!rc) rc=batch(1);
    if(!rc) rc=conversions();
    if(!rc) rc=numbers(0);
    if(!rc) rc=numbers(1);
    if(!rc) rc=streams();
#ifdef NATIVE
    if(!rc) rc=buffered_input();
    if(!rc) rc=buffered_output();
#endif
    if(!rc) rc=bulk(1);
    if(!rc) rc=bulk(0);
    if(rc) return rc;
    CHECK(!memcmp(received,payload,sizeof payload) && !fclose(stream));
    rc=formatting();
    if(rc) return rc;
    for(int i=-WARMUP;i<SAMPLES;i++){
        for(int k=0;k<CASES;k++){
            int which=(i+WARMUP+k)%CASES;
            uint64_t start=now_ns();
            rc=formatted(which);
            if(rc) return rc;
            uint64_t end=now_ns();
            CHECK(start && end>start);
            if(i>=0) samples.ns[which][i]=end-start;
        }
    }
    return publish(&samples);
}
