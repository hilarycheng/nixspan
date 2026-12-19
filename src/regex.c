#include <regex.h>
#include <stdlib.h>
#include "pattern.h"

/* Boolean Thompson machine. Relative branches keep repeated fragments relocatable.
 * Compilation limits bound stack depth, offsets and both execution queues. */
enum { MAX_CODE=2048, MAX_PATTERN=4096, MAX_DEPTH=32, MAX_REPEAT=255 };
enum { CHAR_OP, ANY, SET, BOL, EOL, LEFT, RIGHT, BOUNDARY, SPLIT, JUMP, ACCEPT };
typedef struct { int op,arg; } Inst;
typedef struct {
    const char *start,*p;
    int extended,n,error;
    Inst *code;
} Parser;

typedef struct {
    unsigned short *ids;
    unsigned char *seen;
    int count;
} List;

struct nx_regex {
    char *pattern;
    Inst *code;
    int fold;
    List lists[2];
};

static int emit(Parser *s,int op,int arg)
{
    if(s->n>=MAX_CODE){s->error=REG_ESPACE;return 0;}
    s->code[s->n++]=(Inst){op,arg};
    return 1;
}

/* In BRE, grouping, alternatives, intervals, + and ? use escapes. */
static int at(const Parser *s,int op)
{
    if(s->extended || op=='*') return *s->p==op;
    return *s->p=='\\' && s->p[1]==op;
}

static int take(Parser *s,int op)
{
    if(!at(s,op)) return 0;
    s->p+=s->extended || op=='*'?1:2;
    return 1;
}

static int count(Parser *s)
{
    if(!isdigit(*s->p)) return -1;
    int n=0;
    do{
        n=n*10+(*s->p++-'0');
        if(n>MAX_REPEAT){s->error=REG_ESPACE;return -1;}
    }while(isdigit(*s->p));
    return n;
}

static int repeat(Parser *s,int start)
{
    int low=0,high=-1;
    if(take(s,'+')) low=1;
    else if(take(s,'?')) high=1;
    else if(take(s,'{')){
        low=count(s);
        if(low<0) return 0;
        high=low;
        if(*s->p==','){
            ++s->p;
            high=isdigit(*s->p)?count(s):-1;
            if(s->error || (high>=0 && high<low)) return 0;
        }
        if(!take(s,'}')) return 0;
    }else if(!take(s,'*')) return 1;
    int width=s->n-start;
    if(!width) return 1;
    /* Copy required repetitions first. Optional fragments start with a split.
     * An open interval adds one loop, even for a nullable subexpression. */
    int optional=high<0?1:high-low;
    int need=low*width+optional*(width+1)+(high<0);
    if(need>MAX_CODE-start){s->error=REG_ESPACE;return 0;}
    if(!low && optional)
        memmove(s->code+start+1,s->code+start,(size_t)width*sizeof(Inst));
    const Inst *body=s->code+start+(!low && optional);
    s->n=start;
    for(int i=0;i<low+optional;i++){
        if(i>=low && !emit(s,SPLIT,width+1+(high<0))) return 0;
        if(i) memcpy(s->code+s->n,body,(size_t)width*sizeof(Inst));
        s->n+=width;
    }
    return high>=0 || emit(s,JUMP,-width-1);
}

static int expression(Parser *,int);

static int atom(Parser *s,int depth,int first)
{
    if(take(s,'(')){
        if(depth>=MAX_DEPTH){s->error=REG_ESPACE;return 0;}
        return expression(s,depth+1) && take(s,')');
    }
    if(at(s,'*') || at(s,'+') || at(s,'?') || at(s,'{')) return 0;
    int c=symbol(&s->p);
    if(c=='['){
        int index=(int)(s->p-s->start);
        return bracket(&s->p,0,0,0)>=0 && emit(s,SET,index);
    }
    if(c=='.') return emit(s,ANY,0);
    if(c=='^' && (first || s->extended)) return emit(s,BOL,0);
    if(c=='$' && (s->extended || !*s->p || at(s,')') || at(s,'|'))) return emit(s,EOL,0);
    if(c=='\\'){
        c=symbol(&s->p);
        if(!c) return 0;
        if(isdigit(c)){s->error=REG_ESUBREG;return 0;}
        if(c=='<') return emit(s,LEFT,0);
        if(c=='>') return emit(s,RIGHT,0);
        if(c=='b') return emit(s,BOUNDARY,0);
        if(isalpha(c)) return 0;
    }
    return emit(s,CHAR_OP,c);
}

static int expression(Parser *s,int depth)
{
    int end=-1;
    for(;;){
        int branch=s->n;
        if(!emit(s,JUMP,1)) return 0;
        while(*s->p && !at(s,'|') && !at(s,')')){
            int start=s->n;
            if(!atom(s,depth,start==branch+1) || !repeat(s,start)) return 0;
        }
        if(!take(s,'|')) break;
        if(!emit(s,JUMP,end)) return 0;
        end=s->n-1;
        s->code[branch]=(Inst){SPLIT,s->n-branch};
    }
    while(end>=0){
        int prev=s->code[end].arg;
        s->code[end].arg=s->n-end;
        end=prev;
    }
    return 1;
}

void regfree(regex_t *re)
{
    if(!re || !re->program) return;
    struct nx_regex *r=re->program;
    free(r->lists[0].ids);
    free(r->pattern);
    free(r->code);
    free(r);
    re->program=NULL;
}

int regcomp(regex_t *re,const char *pattern,int flags)
{
    if(!re || !pattern || (flags&~(REG_EXTENDED|REG_NOSUB|REG_ICASE))) return REG_BADPAT;
    re->program=NULL;
    if(strnlen(pattern,MAX_PATTERN+1)>MAX_PATTERN) return REG_ESPACE;
    Inst *code=malloc(MAX_CODE*sizeof(Inst));
    if(!code) return REG_ESPACE;
    Parser s={pattern,pattern,flags&REG_EXTENDED,0,0,code};
    if(!expression(&s,0) || *s.p || !emit(&s,ACCEPT,0)){
        free(code);
        return s.error?s.error:REG_BADPAT;
    }
    /* Prove every branch stays inside the program before allocating the
     * queues. All other instructions fall through to the next slot. */
    for(int i=0;i<s.n;i++){
        if(code[i].op!=SPLIT && code[i].op!=JUMP) continue;
        if(code[i].arg< -i || code[i].arg>=s.n-i){
            free(code);
            return REG_BADPAT;
        }
    }
    struct nx_regex *r=calloc(1,sizeof *r);
    if(!r){free(code);return REG_ESPACE;}
    re->program=r;
    r->fold=flags&REG_ICASE;
    size_t n=(size_t)s.n;
    r->code=realloc(code,n*sizeof(Inst));
    if(!r->code) r->code=code;
    r->pattern=strdup(pattern);
    unsigned short *ids=calloc(2*n,sizeof(*ids)+1);
    if(!r->pattern || !ids){free(ids);regfree(re);return REG_ESPACE;}
    unsigned char *seen=(unsigned char *)(ids+2*n);
    r->lists[0]=(List){ids,seen,0};
    r->lists[1]=(List){ids+n,seen+n,0};
    return 0;
}

/* A state enters each list at most once per character. Even cycles of
 * empty matches finish without backtracking or growing the call stack. */
static void add(List *list,int pc)
{
    if(list->seen[pc]) return;
    list->seen[pc]=1;
    list->ids[list->count++]=(unsigned short)pc;
}

static void clear_list(List *list)
{
    for(int i=0;i<list->count;i++) list->seen[list->ids[i]]=0;
    list->count=0;
}

int regexec(const regex_t *re,const char *text,size_t n,void *matches,int flags)
{
    if(!re || !re->program || !text || n || matches || flags) return REG_BADPAT;
    struct nx_regex *r=re->program;
    List *active=r->lists,*next=active+1;
    int before=0;
    const char *p=text;
    for(;;){
        int first=p==text,c=symbol(&p);
        int word=isalpha(c) || isdigit(c) || c=='_';
        add(active,0);
        for(int i=0;i<active->count;i++){
            int pc=active->ids[i];
            Inst inst=r->code[pc];
            int hit=0;
            switch(inst.op){
            case ACCEPT:
                clear_list(active);
                clear_list(next);
                return 0;
            case JUMP: add(active,pc+inst.arg);continue;
            case SPLIT: add(active,pc+inst.arg);add(active,pc+1);continue;
            case BOL: if(first) add(active,pc+1);continue;
            case EOL: if(!c) add(active,pc+1);continue;
            case LEFT: if(!before && word) add(active,pc+1);continue;
            case RIGHT: if(before && !word) add(active,pc+1);continue;
            case BOUNDARY: if(before!=word) add(active,pc+1);continue;
            case CHAR_OP: hit=r->fold?tolower(c)==tolower(inst.arg):c==inst.arg;break;
            case ANY: hit=1;break;
            case SET:{
                const char *set=r->pattern+inst.arg;
                hit=bracket(&set,c,0,r->fold)>0;
                break;
            }
            }
            if(c && hit) add(next,pc+1);
        }
        clear_list(active);
        if(!c) return REG_NOMATCH;
        List *tmp=active;active=next;next=tmp;
        before=word;
    }
}

size_t regerror(int code,const regex_t *re,char *buf,size_t size)
{
    (void)re;
    const char *message=code==REG_ESPACE?"pattern limit or allocation failure":
        code==REG_ESUBREG?"backreferences are unsupported":
        code==REG_NOMATCH?"no match":"invalid or unsupported pattern";
    size_t n=strlen(message);
    if(size && buf){
        size_t copy=n<size?n:size-1;
        memcpy(buf,message,copy);
        buf[copy]=0;
    }
    return n+1;
}
