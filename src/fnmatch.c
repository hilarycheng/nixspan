#include <errno.h>
#include <fnmatch.h>
#include "pattern.h"

/* find uses flags=0. Only the last star needs a retry position.
 * No recursion or allocation, including on runs of stars. */
int fnmatch(const char *pattern,const char *name,int flags)
{
    if(!pattern || !name || (flags&~FNM_PERIOD)){errno=EINVAL;return -1;}
    if((flags&FNM_PERIOD) && *name=='.' && *pattern!='.' &&
       !(pattern[0]=='\\' && pattern[1]=='.')) return FNM_NOMATCH;
    const char *retry=NULL,*cursor=NULL;
    while(*name){
        if(*pattern=='*'){
            do ++pattern;while(*pattern=='*');
            if(!*pattern) return 0;
            retry=pattern;
            cursor=name;
            continue;
        }
        const char *next=name;
        int c=symbol(&next),match;
        if(*pattern=='?'){++pattern;match=1;}
        else if(*pattern=='['){
            ++pattern;
            match=bracket(&pattern,c,1,0);
            if(match<0) match=c=='[';
        }else{
            if(*pattern=='\\' && *++pattern==0) return FNM_NOMATCH;
            match=symbol(&pattern)==c;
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
