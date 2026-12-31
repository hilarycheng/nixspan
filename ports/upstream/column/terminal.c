/* The Nixspan console exposes geometry and VT output, with no Linux VT reset. */
#include <ttyutils.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int dimension(const char *name)
{
    const char *s=getenv(name);
    if(!s || !*s) return 0;
    int size=0;
    for(;*s;s++){
        int digit=*s-'0';
        if(digit<0 || digit>9 || size>(INT_MAX-digit)/10) return 0;
        size=size*10+digit;
    }
    return size;
}

int get_terminal_dimension(int *cols,int *lines)
{
    struct winsize size={0};
    int valid=ioctl(STDOUT_FILENO,TIOCGWINSZ,&size)==0;
    if(cols) *cols=valid && size.ws_col?size.ws_col:dimension("COLUMNS");
    if(lines) *lines=valid && size.ws_row?size.ws_row:dimension("LINES");
    return 0;
}

int get_terminal_width(int fallback)
{
    int cols;
    get_terminal_dimension(&cols,NULL);
    return cols?cols:fallback;
}

void ul_fputs_hyperlink(const char *uri,const char *text,FILE *out)
{
    fprintf(out,"\033]8;;%s\033\\%s\033]8;;\033\\",uri,text);
}
