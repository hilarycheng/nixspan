"""I: remove redundant work within a single H metadata lookup."""
def lookup(text):
    def swap(a,b):
        nonlocal text
        assert text.count(a)==1,a
        text=text.replace(a,b)

    # A missing ancestor can still be a Nixspan link. Reuse the existing
    # resolver and depth budget, without a second failed open of the leaf.
    swap('static int by_name(', 'enum { LOOKUP_PREFIX=2 };\nstatic int by_name(')
    swap('    if(s || io.Information!=sizeof *d || (d->attrs&', '''    if((ULONG)s==0xc000003a) return LOOKUP_PREFIX;
    if(s || io.Information!=sizeof *d || (d->attrs&''')
    swap('            if(fast<0) return -1;', '''            if(fast==LOOKUP_PREFIX){
                int retry=follow_prefix(&u);
                if(retry<0) return -1;
                if(retry) continue;
                return fail(ENOENT);
            }
            if(fast<0) return -1;''')

    # Only stat has already tried the original path. For it, try the
    # suffixed candidate first. Recheck the unsuffixed name on a hit to
    # preserve shadowing even when another process just created that file.
    marker='/* Only the mounted SDK has a supervising Windows console host. */'
    swap(marker,'''static int missing_exact(OBJECT_ATTRIBUTES *oa)
{
    HANDLE exact;
    IO_STATUS_BLOCK io;
    NTSTATUS s=NtOpenFile(&exact,FILE_READ_ATTRIBUTES,oa,&io,
                          FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0);
    if(!s) NtClose(exact);
    return (ULONG)s==0xc0000034;
}

'''+marker)
    swap('''    if(!ns_exe_suffix(target,(ULONG)n)){
        if(n+4>=ARRAYSIZE(target)) return 0;
        NTSTATUS status=NtOpenFile(&h,FILE_READ_ATTRIBUTES,&oa,&io,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,0);
        if(!status){NtClose(h);return 0;}
        if((ULONG)status!=0xc0000034) return 0;''','''    int append=!ns_exe_suffix(target,(ULONG)n);
    if(append){
        if(n+4>=ARRAYSIZE(target) || (!st && !missing_exact(&oa))) return 0;''')
    swap('    int ok=!check_image(h,IMAGE_SUBSYSTEM_WINDOWS_CUI);','''    if(append && st){
        u.Length-=8;
        if(!missing_exact(&oa)){NtClose(h);return 0;}
    }
    int ok=!check_image(h,IMAGE_SUBSYSTEM_WINDOWS_CUI);''')
    return text


def probe_missing(text):
    """J uses by-name results only for missing objects, never to grant access."""
    marker='static int follow_prefix(UNICODE_STRING *u)'
    assert text.count(marker)==1
    text=text.replace(marker,'''/* No handle or metadata survives a probe. Treat any uncertain result as
   a request for the original open, including access and reparse failures. */
static ULONG absent_status(OBJECT_ATTRIBUTES *oa)
{
    IO_STATUS_BLOCK io;
    LONGLONG data[12];
    NTSTATUS s=NtQueryInformationByName(oa,&io,data,sizeof data,(FILE_INFORMATION_CLASS)70);
    return (ULONG)s==0xc0000034 || (ULONG)s==0xc000003a?(ULONG)s:0;
}

'''+marker)
    marker='        NTSTATUS s=NtOpenFile(&h,FILE_READ_ATTRIBUTES,&oa,&io,7,0);'
    assert text.count(marker)==1
    text=text.replace(marker,'''        ULONG absent=absent_status(&oa);
        if(absent==0xc000003a) continue;
        if(absent) return fail(ENOENT);
'''+marker)
    marker='    if(NtOpenFile(&h,FILE_READ_ATTRIBUTES|FILE_READ_DATA|FILE_EXECUTE|SYNCHRONIZE,&oa,&io,'
    assert text.count(marker)==1
    return text.replace(marker,'''    if(st && append && absent_status(&oa)) return 0;
'''+marker)


def access_missing(text,probe_exe=False):
    """K: check for missing names only on read or existence probes."""
    def swap(old,new,count=1):
        nonlocal text
        assert text.count(old)==count,old
        text=text.replace(old,new)

    # Pass the policy through the existing resolver. Don't resolve twice,
    # cache a negative result, or weaken rights on a successful open.
    swap('ULONG,ULONG,ULONG,int,Lookup *);','ULONG,ULONG,ULONG,int,Lookup *,int);')
    swap('int follow,Lookup *lookup)\n{','int follow,Lookup *lookup,int test_missing)\n{',2)
    swap('timed_acquire(name,h,rights,how,options,follow,lookup);',
         'timed_acquire(name,h,rights,how,options,follow,lookup,test_missing);')
    swap('acquire_path(name,h,rights,how,options,follow,NULL);',
         'acquire_path(name,h,rights,how,options,follow,NULL,0);')
    for follow in (0,1):
        call=f'acquire_path(name,&h,FILE_READ_ATTRIBUTES,FILE_OPEN,0,{follow},&lookup'
        swap(call+')',call+',0)')
    swap('    if(acquire(name,&h,rights,FILE_OPEN,0)){',
         '''    if(acquire_path(name,&h,rights,FILE_OPEN,0,1,NULL,mode==R_OK || mode==F_OK)){''')
    marker='        NTSTATUS s=NtCreateFile(h,rights|probe|SYNCHRONIZE'
    swap(marker,'''        if(test_missing && !(options&FILE_DIRECTORY_FILE)){
            ULONG absent=absent_status(&oa);
            if(absent==0xc0000034) return fail(ENOENT);
            if(absent==0xc000003a){
                int retry=follow_prefix(&u);
                if(retry<0) return -1;
                if(retry) continue;
                return fail(ENOENT);
            }
        }
'''+marker)
    # Don't charge common PE hits for a second metadata query.
    if not probe_exe:
        swap('if(test_missing && !(options&FILE_DIRECTORY_FILE)){',
             'if(test_missing && !(options&FILE_DIRECTORY_FILE) && !ns_exe_suffix(u.Buffer,u.Length/2)){')
    return text


def effective(text):
    """L: only metadata-only existence checks may succeed without an open."""
    def swap(old,new):
        nonlocal text
        assert text.count(old)==1,old
        text=text.replace(old,new)

    swap('1,NULL,mode==R_OK || mode==F_OK)', '1,NULL,mode==F_OK?2:mode==R_OK)')
    swap('    int rc=0;\n    if((mode&X_OK) && rt_mounts.count){',
         '''    if(!h) return 0; /* F_OK with checked metadata and no owned handle. */
    int rc=0;
    if((mode&X_OK) && rt_mounts.count){''')
    swap('            ULONG absent=absent_status(&oa);', '''            ULONG absent;
            if(test_missing==2 && active>=0 && volumes[active].state>0 && u.Length){
                /* Use the same local volume, alias, reparse, SYSTEM and
                   FILE_READ_ATTRIBUTES|SYNCHRONIZE guards as H stat.
                   EffectiveAccess alone cannot prove data sharing rights. */
                Lookup meta;
                int fast=by_name(&oa,&meta,0);
                if(fast<0) return -1;
                if(fast==1 && !(meta.data.attrs&FILE_ATTRIBUTE_DIRECTORY)){
                    *h=NULL;
                    return 0;
                }
                absent=fast==LOOKUP_PREFIX?0xc000003a:0;
            }else absent=absent_status(&oa);''')
    return text


def direct(text):
    """M: predict whether a read check benefits from K's negative probe."""
    def swap(old,new):
        nonlocal text
        assert text.count(old)==1,old
        text=text.replace(old,new)

    swap('        if(test_missing && !(options&FILE_DIRECTORY_FILE)', '''        /* Per-process hints only. A collision or stale hit selects J's
           ordinary open. Never reuse a right, handle, name or file data. */
        static unsigned char hits[256];
        unsigned char *hint=NULL;
        if(test_missing==1 && active>=0 && volumes[active].state>0 &&
           u.Length && !(options&FILE_DIRECTORY_FILE) && !ns_exe_suffix(u.Buffer,u.Length/2)){
            unsigned hash=(unsigned)active;
            for(ULONG i=0;i<u.Length/2;i++) hash=hash*33u+u.Buffer[i];
            hint=&hits[hash%ARRAYSIZE(hits)];
        }
        if(test_missing && !(hint && __atomic_load_n(hint,__ATOMIC_RELAXED)) && !(options&FILE_DIRECTORY_FILE)''')
    swap('        if(probe && s<0 && (ULONG)s!=0xc0000034', '''        if(hint) __atomic_store_n(hint,s==0,__ATOMIC_RELAXED);
        if(probe && s<0 && (ULONG)s!=0xc0000034''')
    return text
