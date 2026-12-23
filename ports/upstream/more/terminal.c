/* VT capabilities shared with the procps terminal backend. */
#include <term.h>
#include <sys/ioctl.h>
#include <string.h>
#include <stdio.h>
#include <vt.inc>

char PC;

int tigetnum(const char *key)
{
    if(!strcmp(key,"lines")) return lines;
    if(!strcmp(key,"cols")) return columns;
    if(!strcmp(key,"colors")) return max_colors;
    return -1;
}

int tigetflag(const char *key)
{
    return !strcmp(key,"am") || !strcmp(key,"xenl");
}

char *tigetstr(const char *key)
{
    static const struct {const char *name;char *seq;} strings[]={
        {"clear",clear_screen},{"home",cursor_home},{"ed",clr_eos},{"el",clr_eol},
        {"smso",enter_reverse_mode},{"rmso",exit_attribute_mode},
        {"smul","\033[4m"},{"rmul","\033[24m"},{"cud1","\n"}
    };
    for(size_t i=0;i<sizeof strings/sizeof *strings;i++)
        if(!strcmp(strings[i].name,key)) return strings[i].seq;
    return NULL;
}

int tputs(const char *str,int affected,int (*emit)(int))
{
    (void)affected;
    if(!str) return -1;
    while(*str) if(emit((unsigned char)*str++)==EOF) return -1;
    return 0;
}
