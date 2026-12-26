#include <langinfo.h>
#include <limits.h>
#include <locale.h>

/* C and C.UTF-8 differ only in their character encoding. */
char *nl_langinfo(nl_item item)
{
    static char *const days[]={
        "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday",
        "Sun","Mon","Tue","Wed","Thu","Fri","Sat"
    };
    static char *const months[]={
        "January","February","March","April","May","June","July","August",
        "September","October","November","December",
        "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"
    };
    if(item>=DAY_1 && item<=ABDAY_7) return days[item-DAY_1];
    if(item>=MON_1 && item<=ABMON_12) return months[item-MON_1];
    switch(item){
    case CODESET: return nx_mb_cur_max()>1?"UTF-8":"ANSI_X3.4-1968";
    case D_T_FMT: return "%a %b %e %H:%M:%S %Y";
    case D_FMT: return "%m/%d/%y";
    case T_FMT: return "%H:%M:%S";
    case T_FMT_AMPM: return "%I:%M:%S %p";
    case AM_STR: return "AM";
    case PM_STR: return "PM";
    case RADIXCHAR: return ".";
    case YESEXPR: return "^[yY]";
    case NOEXPR: return "^[nN]";
    case CRNCYSTR: return "-";
    default: return "";
    }
}

struct lconv *localeconv(void)
{
    static struct lconv result={
        ".","","","","","","","","","",
        CHAR_MAX,CHAR_MAX,CHAR_MAX,CHAR_MAX,CHAR_MAX,CHAR_MAX,CHAR_MAX,CHAR_MAX,
        CHAR_MAX,CHAR_MAX,CHAR_MAX,CHAR_MAX,CHAR_MAX,CHAR_MAX
    };
    return &result;
}
