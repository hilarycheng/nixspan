#include <regex.h>
#include <stdlib.h>
#include "pattern.h"

/* Thompson machine. Relative branches keep repeated fragments relocatable.
 * Compilation limits bound stack depth, offsets and both execution queues. */
enum { MAX_CODE=2048, MAX_PATTERN=4096, MAX_DEPTH=32, MAX_REPEAT=255, MAX_GROUPS=32 };
enum { CHAR_OP, ANY, SET, BOL, EOL, LEFT, RIGHT, BOUNDARY, SPLIT, JUMP, LOOP, OPEN, CLOSE, OPTIONAL_END, ACCEPT };
typedef struct { int op,arg; } Inst;
typedef struct {
    const char *start,*p;
    int extended,n,error,groups,nosub;
    Inst *code;
} Parser;

typedef struct {
    unsigned short *ids;
    unsigned char *seen;
    int count;
} List;

/* Each active path saves a branch target or the previous capture value.
 * The iterative closure visits each instruction at most once per character. */
typedef struct {
    int pc,tag;
    regmatch_t previous;
} Frame;
struct nx_regex {
    char *pattern;
    Inst *code;
    int fold,newline;
    List lists[2];
    int length,groups;
    size_t width;
    Frame *stack;
    regmatch_t *rows;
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
        /* A trailing optional copy must not erase an existing capture
         * by matching an additional zero bytes. Its split can skip it. */
        if(i>=low && low && body[0].op==OPEN && body[width-1].op==CLOSE)
            s->code[s->n+width-1].op=OPTIONAL_END;
        s->n+=width;
    }
    return high>=0 || emit(s,low?JUMP:LOOP,-width-1);
}

static int expression(Parser *,int);

static int atom(Parser *s,int depth,int first)
{
    if(take(s,'(')){
        if(depth>=MAX_DEPTH){s->error=REG_ESPACE;return 0;}
        int group=++s->groups;
        if(!s->nosub && group>MAX_GROUPS){s->error=REG_ESPACE;return 0;}
        if(!s->nosub && !emit(s,OPEN,group)) return 0;
        if(!expression(s,depth+1) || !take(s,')')) return 0;
        return s->nosub || emit(s,CLOSE,group);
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
    free(r->stack);
    free(r->rows);
    free(r->lists[0].ids);
    free(r->pattern);
    free(r->code);
    free(r);
    re->program=NULL;
    re->re_nsub=0;
}

int regcomp(regex_t *re,const char *pattern,int flags)
{
    if(!re || !pattern || (flags&~(REG_EXTENDED|REG_NOSUB|REG_ICASE|REG_NEWLINE))) return REG_BADPAT;
    re->program=NULL;
    re->re_nsub=0;
    if(strnlen(pattern,MAX_PATTERN+1)>MAX_PATTERN) return REG_ESPACE;
    Inst *code=malloc(MAX_CODE*sizeof(Inst));
    if(!code) return REG_ESPACE;
    Parser s={pattern,pattern,flags&REG_EXTENDED,0,0,0,flags&REG_NOSUB,code};
    if(!expression(&s,0) || *s.p || !emit(&s,ACCEPT,0)){
        free(code);
        return s.error?s.error:REG_BADPAT;
    }
    /* Prove every branch stays inside the program before allocating the
     * queues. All other instructions fall through to the next slot. */
    for(int i=0;i<s.n;i++){
        if(code[i].op!=SPLIT && code[i].op!=JUMP && code[i].op!=LOOP) continue;
        if(code[i].arg< -i || code[i].arg>=s.n-i){
            free(code);
            return REG_BADPAT;
        }
    }
    struct nx_regex *r=calloc(1,sizeof *r);
    if(!r){free(code);return REG_ESPACE;}
    re->program=r;
    r->fold=flags&REG_ICASE;
    r->newline=flags&REG_NEWLINE;
    r->length=s.n;
    r->groups=s.groups;
    re->re_nsub=(size_t)s.groups;
    size_t n=(size_t)s.n;
    r->code=realloc(code,n*sizeof(Inst));
    if(!r->code) r->code=code;
    r->pattern=strdup(pattern);
    unsigned short *ids=calloc(2*n,sizeof(*ids)+1);
    if(!r->pattern || !ids){free(ids);regfree(re);return REG_ESPACE;}
    unsigned char *seen=(unsigned char *)(ids+2*n);
    r->lists[0]=(List){ids,seen,0};
    r->lists[1]=(List){ids+n,seen+n,0};
    if(!s.nosub){
        /* One slot per consuming instruction plus the unanchored start.
         * All factors are bounded by MAX_CODE and MAX_GROUPS at compile time.
         * Never allocate on the hot path or lose a match to a late OOM. */
        size_t slots=1;
        for(int i=0;i<s.n;i++)
            if(r->code[i].op==CHAR_OP || r->code[i].op==ANY || r->code[i].op==SET) slots++;
        r->width=slots*(size_t)(s.groups+1);
        r->stack=malloc(n*sizeof *r->stack);
        r->rows=malloc(2*r->width*sizeof *r->rows);
        if(!r->stack || !r->rows){regfree(re);return REG_ESPACE;}
    }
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

static int consumes(const struct nx_regex *r,Inst inst,int c)
{
    if(!c) return 0;
    if(inst.op==ANY) return !r->newline || c!='\n';
    if(inst.op==CHAR_OP) return r->fold?tolower(c)==tolower(inst.arg):c==inst.arg;
    const char *set=r->pattern+inst.arg;
    if(r->newline && c=='\n' && *set=='^') return 0;
    return bracket(&set,c,0,r->fold)>0;
}

/* grep asks for REG_NOSUB. Keep its compact unordered queues and early exit. */
static int boolean_match(struct nx_regex *r,const char *text,int flags)
{
    List *active=r->lists,*next=active+1;
    int before=0;
    const char *p=text;
    for(;;){
        int bol=p==text?!(flags&REG_NOTBOL):r->newline && p[-1]=='\n';
        int c=symbol(&p);
        int word=isalpha(c) || isdigit(c) || c=='_';
        add(active,0);
        for(int i=0;i<active->count;i++){
            int pc=active->ids[i];
            Inst inst=r->code[pc];
            switch(inst.op){
            case ACCEPT:
                clear_list(active);
                clear_list(next);
                return 0;
            case JUMP: case LOOP: add(active,pc+inst.arg);continue;
            case SPLIT: add(active,pc+inst.arg);add(active,pc+1);continue;
            case OPEN: case CLOSE: case OPTIONAL_END: add(active,pc+1);continue;
            case BOL: if(bol) add(active,pc+1);continue;
            case EOL: if((!c && !(flags&REG_NOTEOL)) || (r->newline && c=='\n')) add(active,pc+1);continue;
            case LEFT: if(!before && word) add(active,pc+1);continue;
            case RIGHT: if(before && !word) add(active,pc+1);continue;
            case BOUNDARY: if(before!=word) add(active,pc+1);continue;
            case CHAR_OP: case ANY: case SET:
                if(consumes(r,inst,c)) add(next,pc+1);
                break;
            }
        }
        clear_list(active);
        if(!c) return REG_NOMATCH;
        List *tmp=active;active=next;next=tmp;
        before=word;
    }
}

/* Expand each seed in start-position order. The first path to a state wins
 * ties, with the left alternative and greedy repetition visited first.
 * An earlier start supersedes a later match, even if it finishes later.
 * Keep extending that start until no path can produce a longer match. */
static int capture_match(struct nx_regex *r,const char *text,size_t n,regmatch_t *out,int flags)
{
    const regmatch_t unset={-1,-1};
    regmatch_t tags[MAX_GROUPS+1],best[MAX_GROUPS+1];
    size_t used=(size_t)r->groups+1;
    if(used>n) used=n;
    size_t bytes=used*sizeof *tags;
    Frame *stack=r->stack;
    unsigned short *seeds=r->lists[0].ids,*next=r->lists[1].ids;
    unsigned char *seen=r->lists[0].seen,epoch=0;
    regmatch_t *rows=r->rows,*dest=r->rows+r->width;
    int count=0,before=0,found=0;
    const char *p=text;
    for(;;){
        regoff_t offset=p-text;
        int bol=!offset?!(flags&REG_NOTBOL):r->newline && p[-1]=='\n';
        int c=symbol(&p);
        int word=isalpha(c) || isdigit(c) || c=='_';
        if(epoch==255){
            memset(seen,0,(size_t)r->length);
            epoch=0;
        }
        ++epoch;
        int queued=0;
        if(!found){
            seeds[count]=0;
            regmatch_t *start=rows+(size_t)count*used;
            start[0]=(regmatch_t){offset,-1};
            for(size_t i=1;i<used;i++) start[i]=unset;
            ++count;
        }
        for(int i=0;i<count;i++){
            memcpy(tags,rows+(size_t)i*used,bytes);
            if(found && tags[0].rm_so>best[0].rm_so) break;
            int top=0,pc=seeds[i];
            for(;;){
                if(seen[pc]!=epoch){
                    seen[pc]=epoch;
                    Inst inst=r->code[pc];
                    int k=inst.arg;
                    switch(inst.op){
                    case ACCEPT:
                        if(!found || tags[0].rm_so<best[0].rm_so || offset>best[0].rm_eo){
                            memcpy(best,tags,bytes);
                            best[0].rm_eo=offset;
                            found=1;
                        }
                        break;
                    case SPLIT:
                        stack[top++]=(Frame){pc+k,0,{0,0}};
                        ++pc;
                        continue;
                    case JUMP: pc+=k;continue;
                    case LOOP:
                        /* A nullable star can participate once on empty input.
                         * Preserve its tags without following the zero-length cycle. */
                        pc=seen[pc+k]==epoch?pc+1:pc+k;
                        continue;
                    case OPEN: case CLOSE: case OPTIONAL_END:
                        if((size_t)k<used){
                            if(inst.op==OPTIONAL_END && tags[k].rm_so==offset) break;
                            stack[top++]=(Frame){-1,k,tags[k]};
                            if(inst.op==OPEN) tags[k]=(regmatch_t){offset,-1};
                            else tags[k].rm_eo=offset;
                        }
                        ++pc;
                        continue;
                    case BOL: if(bol){++pc;continue;}break;
                    case EOL: if((!c && !(flags&REG_NOTEOL)) || (r->newline && c=='\n')){++pc;continue;}break;
                    case LEFT: if(!before && word){++pc;continue;}break;
                    case RIGHT: if(before && !word){++pc;continue;}break;
                    case BOUNDARY: if(before!=word){++pc;continue;}break;
                    case CHAR_OP: case ANY: case SET:
                        if(consumes(r,inst,c)){
                            next[queued]=(unsigned short)(pc+1);
                            memcpy(dest+(size_t)queued*used,tags,bytes);
                            ++queued;
                        }
                        break;
                    }
                }
                while(top && stack[top-1].pc<0){
                    --top;
                    tags[stack[top].tag]=stack[top].previous;
                }
                if(!top) break;
                pc=stack[--top].pc;
            }
        }
        if(!c || (found && !queued)) break;
        count=queued;
        unsigned short *tmp=seeds;seeds=next;next=tmp;
        regmatch_t *swap=rows;rows=dest;dest=swap;
        before=word;
    }
    /* Boolean and tagged execution share the queue storage between calls. */
    memset(seen,0,(size_t)r->length);
    if(!found) return REG_NOMATCH;
    memcpy(out,best,bytes);
    for(size_t i=used;i<n;i++) out[i]=unset;
    return 0;
}

int regexec(const regex_t *re,const char *text,size_t n,regmatch_t *matches,int flags)
{
    if(!re || !re->program || !text || (flags&~(REG_NOTBOL|REG_NOTEOL))) return REG_BADPAT;
    struct nx_regex *r=re->program;
    if(!n || !r->rows) return boolean_match(r,text,flags);
    if(!matches || n>(size_t)-1/sizeof *matches) return REG_BADPAT;
    return capture_match(r,text,n,matches,flags);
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
