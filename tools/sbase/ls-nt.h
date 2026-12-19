/* Windows has no Unix uid/gid or POSIX permission bits in this runtime. */
__declspec(dllimport) void __stdcall RtlTimeToTimeFields(const long long *,short *);

static void print_details(const struct entry *ent,char type)
{
    long long ticks=(ent->t.tv_sec+11644473600LL)*10000000LL;
    short date[8];
    RtlTimeToTimeFields(&ticks,date);
    printf("%c????????? %4u %-8s %-8s ",type,ent->nlink,"?","?");
    unsigned long long size=(unsigned long long)ent->size;
    if(hflag && size>=1024){
        const char *unit="KMGTPE";
        unsigned long long divisor=1024;
        while(size/divisor>=1024 && unit[1]){divisor*=1024;unit++;}
        unsigned long long tenths=(size%divisor*10+divisor/2)/divisor;
        printf("%7llu.%u%c ",size/divisor+tenths/10,(unsigned)(tenths%10),*unit);
    }else printf("%10llu ",size);
    printf("%04d-%02d-%02d %02d:%02dZ ",date[0],date[1],date[2],date[3],date[4]);
}
