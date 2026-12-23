#include <errno.h>
#include <dirent.h>
/* The port forces FTS_NOCHDIR. Fail closed if that ever changes. */
int fchdir(int fd){(void)fd;errno=ENOTSUP;return -1;}
int dirfd(DIR *d){(void)d;errno=ENOTSUP;return -1;}
