#include <errno.h>
static int unsupported(void){errno=ENOTSUP;return -1;}
char *getpass(const char *s){unsupported();return NULL;}
