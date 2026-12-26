#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <glob.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Expand one path component at a time. Even a deep pattern keeps at most
   one directory open. All lookups go through the usual mounted namespace. */
typedef struct { char **v; size_t count,capacity; } Paths;

static void discard(Paths *paths)
{
    for(size_t i=0;i<paths->count;i++) free(paths->v[i]);
    free(paths->v);
}

static int push(Paths *paths,const char *path)
{
    if(paths->count==paths->capacity){
        size_t n=paths->capacity?paths->capacity*2:8;
        char **v=reallocarray(paths->v,n,sizeof *v);
        if(!v) return GLOB_NOSPACE;
        paths->v=v;
        paths->capacity=n;
    }
    char *copy=strdup(path);
    if(!copy) return GLOB_NOSPACE;
    paths->v[paths->count++]=copy;
    return 0;
}

static int add(Paths *out,const char *base,const char *leaf,int last,int slash,int flags,int literal)
{
    char path[PATH_MAX];
    size_t n=strlen(base),len=strlen(leaf);
    int sep=n && base[n-1]!='/' && len;
    if(n+sep+len>=sizeof path){errno=ENAMETOOLONG;return GLOB_ABORTED;}
    memcpy(path,base,n);
    if(sep) path[n++]='/';
    memcpy(path+n,leaf,len+1);
    n+=len;
    if(!last && literal) return push(out,path);
    struct stat st;
    if(!last || slash){
        if(stat(path,&st) || !S_ISDIR(st.st_mode)) return 0;
    }else if(lstat(path,&st)) return 0;
    if(last && (flags&GLOB_MARK) && S_ISLNK(st.st_mode) && stat(path,&st))
        return push(out,path);
    if(last && (slash || ((flags&GLOB_MARK) && S_ISDIR(st.st_mode))) && n && path[n-1]!='/'){
        if(n+1>=sizeof path){errno=ENAMETOOLONG;return GLOB_ABORTED;}
        path[n++]='/';
        path[n]=0;
    }
    return push(out,path);
}

static int expand(Paths *out,const char *base,const char *part,int last,int slash,
                  int flags,int (*report)(const char *,int))
{
    char literal[PATH_MAX];
    const char *p=part;
    char *q=literal;
    for(;*p;p++){
        if(*p=='*' || *p=='?' || *p=='[') break;
        if(*p=='\\' && p[1] && !(flags&GLOB_NOESCAPE)) p++;
        *q++=*p;
    }
    if(!*p){
        *q=0;
        return add(out,base,literal,last,slash,flags,1);
    }
    const char *name=*base?base:".";
    DIR *dir=opendir(name);
    int rc=0;
    int match=FNM_PERIOD|((flags&GLOB_NOESCAPE)?FNM_NOESCAPE:0);
    if(dir){
        for(;;){
            errno=0;
            struct dirent *entry=readdir(dir);
            if(!entry) break;
            const char *leaf=entry->d_name;
            if(!strcmp(leaf,".") || !strcmp(leaf,"..") || fnmatch(part,leaf,match)) continue;
            rc=add(out,base,leaf,last,slash,flags,0);
            if(rc) break;
        }
        int saved=errno;
        if(closedir(dir) && !saved) saved=errno;
        if(rc || !saved) return rc;
        errno=saved;
    }
    int saved=errno;
    if(saved==ENOMEM) return GLOB_NOSPACE;
    int stop=report && report(name,saved);
    errno=saved;
    return stop || (flags&GLOB_ERR)?GLOB_ABORTED:0;
}

static int compare(const void *a,const void *b)
{
    return strcmp(*(char *const *)a,*(char *const *)b);
}

int glob(const char *pattern,int flags,int (*report)(const char *,int),glob_t *out)
{
    if(!out){errno=EINVAL;return GLOB_ABORTED;}
    if(!(flags&GLOB_APPEND)){
        size_t offs=(flags&GLOB_DOOFFS)?out->gl_offs:0;
        *out=(glob_t){.gl_offs=offs};
    }
    if(!pattern || (flags&~(GLOB_NOCHECK|GLOB_NOESCAPE|GLOB_APPEND|GLOB_DOOFFS|
                           GLOB_ERR|GLOB_MARK|GLOB_NOSORT))){errno=EINVAL;return GLOB_ABORTED;}
    if(strlen(pattern)>=PATH_MAX){errno=ENAMETOOLONG;return GLOB_ABORTED;}
    Paths current={0};
    const char *p=pattern;
    int rc=0;
    if(*p) rc=push(&current,*p=='/'?"/":"");
    while(!rc && current.count){
        while(*p=='/') p++;
        if(!*p) break;
        char part[PATH_MAX];
        const char *start=p;
        while(*p && *p!='/') p++;
        size_t len=(size_t)(p-start);
        memcpy(part,start,len);
        part[len]=0;
        int slash=*p=='/';
        while(*p=='/') p++;
        Paths next={0};
        for(size_t i=0;!rc && i<current.count;i++)
            rc=expand(&next,current.v[i],part,!*p,slash,flags,report);
        discard(&current);
        current=next;
    }
    if(!rc && !current.count) rc=(flags&GLOB_NOCHECK)?push(&current,pattern):GLOB_NOMATCH;
    if(rc){discard(&current);return rc;}
    if(current.count>1 && !(flags&GLOB_NOSORT))
        qsort(current.v,current.count,sizeof *current.v,compare);
    size_t limit=SIZE_MAX/sizeof(char *);
    if(out->gl_offs>=limit || out->gl_pathc>=limit-out->gl_offs ||
       current.count>=limit-out->gl_offs-out->gl_pathc){
        discard(&current);errno=ENOMEM;return GLOB_NOSPACE;
    }
    size_t at=out->gl_offs+out->gl_pathc;
    char **v=reallocarray(out->gl_pathv,at+current.count+1,sizeof *v);
    if(!v){discard(&current);return GLOB_NOSPACE;}
    if(!out->gl_pathc) memset(v,0,at*sizeof *v);
    memcpy(v+at,current.v,current.count*sizeof *v);
    v[at+current.count]=NULL;
    out->gl_pathv=v;
    out->gl_pathc+=current.count;
    free(current.v);
    return 0;
}

void globfree(glob_t *out)
{
    if(!out) return;
    for(size_t i=0;i<out->gl_pathc;i++) free(out->gl_pathv[out->gl_offs+i]);
    free(out->gl_pathv);
    *out=(glob_t){0};
}
