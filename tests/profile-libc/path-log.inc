
/* Counted names may be unterminated prefixes of a longer path. */
void nx_path(const void *object,long status,unsigned access,unsigned how,
             unsigned options,const char *fn,unsigned line)
{
    NxTick elapsed=nx_now()-current->start;
    const OBJECT_ATTRIBUTES *oa=object;
    const UNICODE_STRING *u=oa?oa->ObjectName:NULL;
    if(!u || u->Length%2 || u->Length>sizeof report.event[0].path ||
       report.events>=256){report.errors++;return;}
    unsigned i=report.events++;
    report.event[i].elapsed=elapsed;
    report.event[i].root=(ULONG_PTR)oa->RootDirectory;
    report.event[i].nt=current->id;
    NxSpan *p=current->parent;
    while(p && p->parent) p=p->parent;
    report.event[i].caller=p?p->id:NX_COUNT;
    report.event[i].status=(ULONG)status;
    report.event[i].access=access;
    report.event[i].how=how;
    report.event[i].options=options;
    report.event[i].line=line;
    report.event[i].length=u->Length;
    for(unsigned j=0;j<u->Length/2;j++) report.event[i].path[j]=u->Buffer[j];
    for(unsigned j=0;fn[j];j++){
        if(j>=47){report.errors++;return;}
        report.event[i].function[j]=fn[j];
    }
}
