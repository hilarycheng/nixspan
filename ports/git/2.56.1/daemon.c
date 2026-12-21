#define USE_THE_REPOSITORY_VARIABLE
#include "git-compat-util.h"
#include "common-init.h"
#include "repository.h"
#include "refs.h"
#include "remote.h"
#include "read-cache-ll.h"
#include "hash.h"
#include "object-name.h"
#include "strbuf.h"
#include "config.h"
#include "wt-status.h"
#include "../../../src/core/git-protocol.h"

extern size_t rt_heap_live(void);

struct tags {
    Status *out;
    struct object_id head;
};

static int tag_name(const struct reference *ref,void *arg)
{
    struct tags *t=arg;
    struct object_id peeled;
    const struct object_id *id=ref->oid;
    if(!reference_get_peeled_oid(the_repository,ref,&peeled)) id=&peeled;
    if(!oideq(&t->head,id)) return 0;
    if(*t->out->tag || !safe_text(ref->name,sizeof t->out->tag,0)) return 1;
    memcpy(t->out->tag,ref->name,strlen(ref->name)+1);
    return 0;
}

static int snapshot(Response *res)
{
    Status *out=&res->status;
    struct repository *r=the_repository;
    if(!getcwd(out->root,sizeof out->root) || !safe_text(out->root,sizeof out->root,1)) return -1;
    struct stat st;
    if(lstat(".git",&st) || !S_ISDIR(st.st_mode)) return -1;
    if(repo_init(r,".git",out->root)) return -1;
    r->fetch_if_missing=0;
    struct strbuf sym=STRBUF_INIT;
    struct ref_store *refs=get_main_ref_store(r);
    struct tags tags={.out=out};
    struct object_id stash;
    int rc=-1;
    if(refs_read_symbolic_ref(refs,"HEAD",&sym) || !starts_with(sym.buf,"refs/heads/") ||
       sym.len<=11 || !safe_text(sym.buf+11,sizeof out->branch,0)) goto done;
    memcpy(out->branch,sym.buf+11,sym.len-11+1);
    memcpy(out->gitdir,".git",5);
    if(repo_get_oid(r,"HEAD",&tags.head) || repo_read_index(r)<0) goto done;
    if(res->header.op==NX_FULL){
        char *name=NULL;
        if(!repo_config_get_string(r,"init.defaultbranch",&name)){
            int valid=name && safe_text(name,sizeof res->default_branch,0);
            if(valid) memcpy(res->default_branch,name,strlen(name)+1);
            free(name);
            if(!valid) goto done;
        }
        int enabled;
        res->show_dirty=repo_config_get_bool(r,"bash.showdirtystate",&enabled)?-1:!!enabled;
        if(res->show_dirty){
            refresh_index(r->index,REFRESH_QUIET|REFRESH_UNMERGED,NULL,NULL,NULL);
            res->dirty=has_unstaged_changes(r,0);
        }
    }
    out->staged=!!repo_index_has_changes(r,NULL,NULL);
    out->stashed=refs_read_ref(refs,"refs/stash",&stash)==0;
    if(refs_for_each_tag_ref(refs,tag_name,&tags)) goto done;
    int ours=0,theirs=0;
    if(stat_tracking_info(branch_get(out->branch),&ours,&theirs,NULL,0,AHEAD_BEHIND_FULL)<0)
        ours=theirs=-1;
    out->ahead=ours;
    out->behind=theirs;
    rc=0;
done:
    strbuf_release(&sym);
    repo_clear(r);
    return rc;
}

int main(int argc,const char **argv)
{
    if(argc!=1 || strcmp(argv[0],"nxgitd")) return 110;
    init_git(argv);
    repo_clear(the_repository);
    for(uint32_t seq=1;seq<=NX_LIMIT;seq++){
        Request q;
        ssize_t got=read(0,&q,sizeof q);
        if(!got) return 0;
        if(got!=(ssize_t)sizeof q || q.magic!=NX_STATUS || q.version!=NX_VERSION ||
           (q.op!=NX_SNAPSHOT && q.op!=NX_FULL) || q.sequence!=seq) return 111;
        Response res={.header=q};
        if(snapshot(&res)) return 112;
        res.live=rt_heap_live();
        if(write(1,&res,sizeof res)!=(ssize_t)sizeof res) return 113;
    }
    return 0;
}
