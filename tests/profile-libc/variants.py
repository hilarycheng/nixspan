"""Apply experimental changes only to the private benchmark copy of fs.c."""
def variant(text, mode):
    if mode=='A':
        return text
    if mode=='B':
        old='    return NtReadFile(h,NULL,NULL,NULL,&io,head,sizeof head,NULL,NULL)==0'
        assert text.count(old)==1
        return text.replace(old,'''    LARGE_INTEGER zero={0};
    if(NtReadFile(h,NULL,NULL,NULL,&io,head,3,&zero,NULL)!=0 ||
       io.Information<3 || head[0]!='#' || head[1]!='!') return 0;
    return NtReadFile(h,NULL,NULL,NULL,&io,head,sizeof head,&zero,NULL)==0''')
    assert mode=='C'
    # Remove both header reads and the request for read/execute access.
    # Keep rt_script_kind for actual execution. This is NOT POSIX-compatible stat.
    a=text.index('        if(lookup && rt_mounts.count')
    b=text.index('#endif',a)
    text=text[:a]+text[b:]
    a=text.index('    if(!S_ISREG',text.index('static void script_mode('))
    b=text.index('\n}',a)
    return text[:a]+'    (void)name; (void)st; (void)h; (void)lookup;'+text[b:]
