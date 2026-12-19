# Windows lacks Unix account databases and device nodes.
/^#ifndef major/,/^#endif/d
/^#include <grp.h>/d
/^#include <pwd.h>/d
/uid_t   uid;/d
/gid_t   gid;/d
/dev_t   rdev;/d
/ent->uid   =/d
/ent->gid   =/d
/ent->rdev  =/d
/static int nflag =/d
/nflag = 1;/d
/static int showdirs;/a #include "ls-nt.h"
/struct group \*gr;/,/struct tm \*tm;/d
/char \*fmt, buf/,/grname\[/c\
    char buf[BUFSIZ], mode[] = "----------";
/if (ent->mode \& S_IRUSR)/,/printf("%s ", buf);/c\
    print_details(ent,mode[0]);
# Keep inode and sort keys full width on LLP64.
s/%lu ", (unsigned long)ent->ino/%llu ", (unsigned long long)ent->ino/
s/cmp = b->size - a->size;/cmp = (b->size > a->size) - (b->size < a->size);/
s/b->t.tv_sec - a->t.tv_sec/(b->t.tv_sec > a->t.tv_sec) - (b->t.tv_sec < a->t.tv_sec)/
s/ent->tmode = ent->tino = 0;/ent->tmode = 0; ent->tino = 0;/
# No stat is needed for a plain listing. Initialize the unused mode fields.
s/ent->name = path;/ent->mode = ent->tmode = 0; ent->name = path;/
# Upstream -f sets aflag and Uflag directly.
/static int fflag =/d
/fflag = 1;/d
s/i < argc;/i < (size_t)argc;/
# The runtime confines the process to its initial directory.
/^#include <dirent.h>/a #include <errno.h>
/while ((d = readdir(dp))) {/a\
        struct stat parent;\
        if (aflag && !strcmp(d->d_name, "..") && lstat("..", \&parent) < 0 && errno == EACCES) continue;
