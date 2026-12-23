#pragma once
#include_next <config.h>
#undef PACKAGE_NAME
#undef PACKAGE
#undef PACKAGE_BUGREPORT
#undef PACKAGE_URL
#undef VERSION
#define PACKAGE_NAME "GNU findutils"
#define PACKAGE "findutils"
#define PACKAGE_BUGREPORT "bug-findutils@gnu.org"
#define PACKAGE_URL "https://www.gnu.org/software/findutils/"
#define VERSION "4.11.0"
#define PACKAGE_VERSION VERSION
#define PACKAGE_BUGREPORT_URL "https://savannah.gnu.org/bugs/?group=findutils"
#define ALREADY_INCLUDED_CONFIG_H 1
#define FTS_MOUNT FTS_XDEV
#define S_IFBLK 0060000
#define mbsstr strstr
#define _POSIX_OPEN_MAX 20
#define ctime nx_ctime
typedef unsigned short security_class_t;
char *nx_ctime(const time_t *);
double atof(const char *);
double modf(double,double *);
