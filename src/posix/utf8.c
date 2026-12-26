/* Scalar UTF-8 in the single-threaded Native ABI. No host wchar_t strings
   cross the UTF-16 Windows boundary. */
#include <errno.h>
#include <locale.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wctype.h>

_Static_assert(sizeof(wchar_t)==4,"Nixspan wide character ABI");
static unsigned utf8;
static char basic[]="C",unicode[]="C.UTF-8";

char *setlocale(int cat,const char *name)
{
    if(cat<LC_ALL || cat>LC_TIME){errno=EINVAL;return NULL;}
    int ctype=cat==LC_ALL || cat==LC_CTYPE;
    if(name){
        if(!*name){
            name=getenv("LC_ALL");
            if((!name || !*name) && ctype) name=getenv("LC_CTYPE");
            if(!name || !*name) name=getenv("LANG");
            if(!name || !*name) name=basic;
        }
        int use=!strcasecmp(name,"C.UTF-8") || !strcasecmp(name,"C.utf8");
        if(!use && strcmp(name,"C") && strcmp(name,"POSIX")){errno=ENOENT;return NULL;}
        if(ctype) utf8=use;
    }
    return ctype && utf8?unicode:basic;
}
int nx_mb_cur_max(void){return utf8?4:1;}

int mbsinit(const mbstate_t *ps){return !ps || !ps->left;}

static size_t invalid(mbstate_t *ps)
{
    if(ps) *ps=(mbstate_t){0};
    errno=EILSEQ;
    return (size_t)-1;
}

size_t mbrtowc(wchar_t *out,const char *src,size_t n,mbstate_t *ps)
{
    static mbstate_t state;
    if(!ps) ps=&state;
    if(!src){src="";n=1;out=NULL;}
    if(!n) return (size_t)-2;
    size_t i=0;
    if(!ps->left){
        unsigned lead=(unsigned char)src[i++];
        if(lead<128){
            if(out) *out=(wchar_t)lead;
            return lead?1:0;
        }
        if(!utf8 || lead<0xc2 || lead>0xf4) return invalid(ps);
        ps->length=lead<0xe0?2:lead<0xf0?3:4;
        ps->code=lead & (0x7fu >> ps->length);
        ps->left=ps->length-1;
    }else if(!utf8 || ps->length<2 || ps->length>4 || ps->left>=ps->length)
        return invalid(ps);
    while(ps->left){
        if(i==n) return (size_t)-2;
        unsigned next=(unsigned char)src[i++];
        if((next&0xc0)!=0x80) return invalid(ps);
        if(ps->left==ps->length-1){
            if(ps->length==3 && ((!ps->code && next<0xa0) || (ps->code==13 && next>=0xa0)))
                return invalid(ps);
            if(ps->length==4 && ((!ps->code && next<0x90) || (ps->code==4 && next>=0x90)))
                return invalid(ps);
        }
        ps->code=(ps->code<<6)|(next&63);
        --ps->left;
    }
    if(ps->code>0x10ffff || (ps->code>=0xd800 && ps->code<=0xdfff)) return invalid(ps);
    if(out) *out=(wchar_t)ps->code;
    *ps=(mbstate_t){0};
    return i;
}

size_t mbrlen(const char *src,size_t n,mbstate_t *ps)
{
    static mbstate_t state;
    return mbrtowc(NULL,src,n,ps?ps:&state);
}

size_t wcrtomb(char *dst,wchar_t wc,mbstate_t *ps)
{
    if(!dst){if(ps) *ps=(mbstate_t){0};return 1;}
    unsigned c=(unsigned)wc;
    if(ps && ps->left) return invalid(ps);
    if(c<128){*dst=(char)c;return 1;}
    if(!utf8 || c>0x10ffff || (c>=0xd800 && c<=0xdfff)) return invalid(ps);
    unsigned len=c<0x800?2:c<0x10000?3:4;
    for(unsigned i=len-1;i;i--){
        dst[i]=(char)(0x80|(c&63));
        c>>=6;
    }
    dst[0]=(char)((len==2?0xc0:len==3?0xe0:0xf0)|c);
    return len;
}

size_t mbsrtowcs(wchar_t *dst,const char **from,size_t cap,mbstate_t *ps)
{
    static mbstate_t state;
    if(!ps) ps=&state;
    mbstate_t copy=*ps;
    if(!dst) ps=&copy;
    const char *p=*from;
    size_t count=0;
    while(!dst || count<cap){
        wchar_t c;
        size_t n=mbrtowc(&c,p,4,ps);
        if(n>4){if(dst) *from=p;return invalid(ps);}
        if(dst) dst[count]=c;
        if(!n){if(dst) *from=NULL;return count;}
        p+=n;
        count++;
    }
    *from=p;
    return count;
}

size_t wcsrtombs(char *dst,const wchar_t **from,size_t cap,mbstate_t *ps)
{
    const wchar_t *p=*from;
    size_t count=0;
    while(!dst || count<cap){
        char buf[4];
        size_t n=wcrtomb(buf,*p,ps);
        if(n>4){if(dst) *from=p;return (size_t)-1;}
        if(dst){
            if(n>cap-count) break;
            memcpy(dst+count,buf,n);
        }
        if(!*p){if(dst) *from=NULL;return count;}
        count+=n;
        ++p;
    }
    *from=p;
    return count;
}

int mbtowc(wchar_t *wc,const char *s,size_t size)
{
    if(!s) return 0;
    mbstate_t state={0};
    size_t n=mbrtowc(wc,s,size,&state);
    return n>4?-1:(int)n;
}
int mblen(const char *s,size_t n){return mbtowc(NULL,s,n);}
int wctomb(char *s,wchar_t wc){return s?(int)wcrtomb(s,wc,NULL):0;}
size_t mbstowcs(wchar_t *out,const char *s,size_t len)
{
    mbstate_t state={0};
    return mbsrtowcs(out,&s,len,&state);
}
size_t wcstombs(char *out,const wchar_t *s,size_t len){return wcsrtombs(out,&s,len,NULL);}
size_t wcslen(const wchar_t *p){size_t n=0;while(p[n]) ++n;return n;}
int wcscmp(const wchar_t *a,const wchar_t *b)
{
    while(*a && *a==*b){a++;b++;}
    return (*a>*b)-(*a<*b);
}
wchar_t *wcschr(const wchar_t *a,wchar_t wc)
{
    while(*a && *a!=wc) a++;
    return *a==wc?(wchar_t *)a:NULL;
}
wchar_t *wcsrchr(const wchar_t *s,wchar_t c)
{
    const wchar_t *last=NULL;
    do{
        if(*s==c) last=s;
    }while(*s++);
    return (wchar_t *)last;
}

wchar_t *wcstok(wchar_t *restrict s,const wchar_t *restrict delim,wchar_t **restrict state)
{
    if(!s) s=*state;
    if(!s) return NULL;
    while(*s && wcschr(delim,*s)) s++;
    if(!*s){*state=NULL;return NULL;}
    wchar_t *start=s;
    while(*s && !wcschr(delim,*s)) s++;
    if(*s){
        *s++=0;
        *state=s;
    }else *state=NULL;
    return start;
}

static unsigned digit_value(wchar_t c)
{
    if(c>='0' && c<='9') return c-'0';
    if(c>='A' && c<='Z') return c-'A'+10;
    if(c>='a' && c<='z') return c-'a'+10;
    return 36;
}

long wcstol(const wchar_t *restrict text,wchar_t **restrict end,int base)
{
    if(end) *end=(wchar_t *)text;
    if(base && (base<2 || base>36)){errno=EINVAL;return 0;}
    const wchar_t *s=text;
    while(iswspace(*s)) s++;
    int minus=*s=='-';
    if(minus || *s=='+') s++;
    if((!base || base==16) && s[0]=='0' && (s[1]=='x' || s[1]=='X') && digit_value(s[2])<16){
        base=16;
        s+=2;
    }else if(!base) base=*s=='0'?8:10;
    const wchar_t *first=s;
    unsigned long value=0,limit=(unsigned long)LONG_MAX+minus;
    unsigned radix=(unsigned)base;
    int overflow=0;
    for(unsigned d;(d=digit_value(*s))<radix;s++){
        if(value>(limit-d)/radix) overflow=1;
        else if(!overflow) value=value*radix+d;
    }
    if(s==first) return 0;
    if(end) *end=(wchar_t *)s;
    if(overflow){errno=ERANGE;return minus?LONG_MIN:LONG_MAX;}
    if(minus && value==limit) return LONG_MIN;
    return minus?-(long)value:(long)value;
}

struct Range {
    unsigned start;
    unsigned short flags;
    signed char width;
    int lower,upper;
};
static const struct Range ranges[]={
#include "unicode.inc"
};

static const struct Range *lookup(wint_t c)
{
    if(c>0x10ffff || (!utf8 && c>=128)) return NULL;
    size_t lo=0,hi=sizeof ranges/sizeof ranges[0];
    while(hi-lo>1){
        size_t mid=lo+(hi-lo)/2;
        if(ranges[mid].start<=c) lo=mid;
        else hi=mid;
    }
    return ranges+lo;
}

#define CLASSES(X) X(alpha,0) X(lower,1) X(upper,2) X(digit,3) X(xdigit,4) X(alnum,5) \
                   X(space,6) X(blank,7) X(cntrl,8) X(print,9) X(graph,10) X(punct,11)

wctype_t wctype(const char *name)
{
#define MATCH(key,bit) if(!strcmp(name,#key)) return 1u<<(bit);
    CLASSES(MATCH)
#undef MATCH
    return 0;
}

int iswctype(wint_t c,wctype_t t)
{
    const struct Range *r=lookup(c);
    return r && (r->flags&t);
}
#define TEST(key,bit) int isw##key(wint_t c){return iswctype(c,1u<<(bit));}
CLASSES(TEST)
#undef TEST

wint_t towupper(wint_t c)
{
    const struct Range *r=lookup(c);
    return r?(wint_t)((int)c+r->upper):c;
}

wint_t towlower(wint_t c)
{
    const struct Range *r=lookup(c);
    return r?(wint_t)((int)c+r->lower):c;
}

int wcwidth(wchar_t c)
{
    if(!c) return 0;
    const struct Range *r=lookup((wint_t)c);
    return r?r->width:-1;
}

int wcswidth(const wchar_t *s,size_t n)
{
    int width=0;
    for(size_t i=0;i<n && s[i];i++){
        int w=wcwidth(s[i]);
        if(w<0) return -1;
        if(width>INT_MAX-w){errno=EOVERFLOW;return -1;}
        width+=w;
    }
    return width;
}

int wcsncmp(const wchar_t *a,const wchar_t *b,size_t n)
{
    while(n && *a && *a==*b){--n;++a;++b;}
    return n?(*a>*b)-(*a<*b):0;
}
int wcscoll(const wchar_t *a,const wchar_t *b){return wcscmp(a,b);}
wchar_t *wcsncpy(wchar_t *restrict out,const wchar_t *restrict src,size_t n)
{
    size_t i=0;
    for(;i<n && src[i];i++) out[i]=src[i];
    for(;i<n;i++) out[i]=0;
    return out;
}

int wmemcmp(const wchar_t *a,const wchar_t *b,size_t n)
{
    for(size_t i=0;i<n;i++) if(a[i]!=b[i]) return a[i]<b[i]?-1:1;
    return 0;
}

wchar_t *wmemmove(wchar_t *out,const wchar_t *src,size_t n)
{
    if(n>SIZE_MAX/sizeof *src) abort();
    return memmove(out,src,n*sizeof *src);
}

wchar_t *wmemset(wchar_t *out,wchar_t c,size_t n)
{
    for(size_t i=0;i<n;i++) out[i]=c;
    return out;
}

wchar_t *wmemcpy(wchar_t *restrict out,const wchar_t *restrict src,size_t n)
{
    if(n>SIZE_MAX/sizeof *src) abort();
    return memcpy(out,src,n*sizeof *src);
}

wchar_t *wmemchr(const wchar_t *s,wchar_t c,size_t n)
{
    for(size_t i=0;i<n;i++) if(s[i]==c) return (wchar_t *)(s+i);
    return NULL;
}
wint_t btowc(int byte){return (unsigned)byte<128?(wint_t)byte:WEOF;}
int wctob(wint_t c){return c<128?(int)c:-1;}
wchar_t *nx_wcscpy(wchar_t *out,size_t bytes,const wchar_t *src)
{
    size_t cap=bytes/sizeof *out,n=0;
    while(n<cap && src[n]) ++n;
    if(n==cap) abort();
    return memcpy(out,src,(n+1)*sizeof *out);
}
