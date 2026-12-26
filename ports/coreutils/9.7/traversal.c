#include <config.h>
#include <fts.h>

/* A readable directory now opens successfully, but anchored descriptors
   still reject "..". Select gnulib's full-path walk up front so it never
   needs to reopen an ancestor after exhausting its directory ring. */
typedef int (*Compare)(const FTSENT **,const FTSENT **);
FTS *nx_gnulib_fts_open(char *const *,int,Compare);

FTS *fts_open(char *const *paths,int options,Compare compare)
{
    if((options&FTS_CWDFD) && !(options&FTS_NOCHDIR))
        options=(options&~FTS_CWDFD)|FTS_NOCHDIR;
    return nx_gnulib_fts_open(paths,options,compare);
}
