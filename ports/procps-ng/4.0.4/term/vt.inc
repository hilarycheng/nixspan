int columns=80,lines=24,max_colors=8;
int setupterm(const char *name,int fd,int *error)
{
    struct winsize ws;
    if(!ioctl(fd,TIOCGWINSZ,&ws)){
        columns=ws.ws_col;
        lines=ws.ws_row;
    }
    if(name && !strcmp(name,"dumb")) max_colors=0;
    if(error) *error=1;
    return 0;
}

char *tgoto(const char *cap,int x,int y)
{
    static char buf[48];
    if(strcmp(cap,cursor_address)) return NULL;
    snprintf(buf,sizeof buf,cursor_address,y+1,x+1);
    return buf;
}

char *tparm(const char *cap,int color,...)
{
    static char buf[24];
    if(strcmp(cap,set_a_foreground)) return NULL;
    snprintf(buf,sizeof buf,set_a_foreground,color&7);
    return buf;
}

int putp(const char *text){return fputs(text,stdout);}
