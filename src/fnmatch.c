#include <errno.h>
#include <ctype.h>
#include <fnmatch.h>
#include "pattern.h"

/* find uses flags=0. Only the last star needs a retry position.
 * No recursion or allocation, including on runs of stars. */
int fnmatch(const char *pattern,const char *name,int flags)
{
    if(!pattern || !name || (flags&~(FNM_PERIOD|FNM_PATHNAME|FNM_NOESCAPE|FNM_CASEFOLD))){errno=EINVAL;return -1;}
    int fold=flags&FNM_CASEFOLD;
    const char *first=name;
    int escape=!(flags&FNM_NOESCAPE),pathname=flags&FNM_PATHNAME;
    const char *retry=NULL,*cursor=NULL;
    while(*name){
        if((flags&FNM_PERIOD) && *name=='.' && (name==first || (pathname && name[-1]=='/')) &&
           *pattern!='.' && !(escape && pattern[0]=='\\' && pattern[1]=='.')) return FNM_NOMATCH;
        if(*pattern=='*'){
            do ++pattern;while(*pattern=='*');
            if(!*pattern) return pathname && strchr(name,'/')?FNM_NOMATCH:0;
            retry=pattern;
            cursor=name;
            continue;
        }
        const char *next=name;
        int c=symbol(&next),match;
        if(pathname && c=='/'){
            if(escape && *pattern=='\\') ++pattern;
            if(*pattern!='/') return FNM_NOMATCH;
            ++pattern;
            retry=NULL;
            name=next;
            continue;
        }
        if(*pattern=='?'){++pattern;match=1;}
        else if(*pattern=='['){
            ++pattern;
            match=bracket(&pattern,c,escape?1:2,fold);
            if(match<0) match=c=='[';
        }else{
            if(escape && *pattern=='\\' && *++pattern==0) return FNM_NOMATCH;
            int literal=symbol(&pattern);
            match=literal==c || (fold && literal<128 && c<128 && tolower(literal)==tolower(c));
        }
        if(match) name=next;
        else if(retry){
            symbol(&cursor);
            name=cursor;
            pattern=retry;
        }else return FNM_NOMATCH;
    }
    while(*pattern=='*') ++pattern;
    return *pattern?FNM_NOMATCH:0;
}
