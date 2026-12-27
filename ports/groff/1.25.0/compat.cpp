#include <config.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lib.h"
#include "errarg.h"
#include "error.h"
#include "compat.h"

extern "C" int setenv(const char *name, const char *value, int overwrite)
{
    if (!name || !*name || strchr(name, '=') || !value) {
        errno = EINVAL;
        return -1;
    }
    if (!overwrite && getenv(name)) return 0;
    int error_code = _putenv_s(name, value);
    if (!error_code) return 0;
    errno = error_code;
    return -1;
}

void nx_fatal_size(const char *format, size_t n)
{
    char count[32];
    snprintf(count, sizeof count, "%llu", static_cast<unsigned long long>(n));
    fatal(format, count);
}

void nx_fatal_size(const char *format, size_t n, const char *detail)
{
    char count[32];
    snprintf(count, sizeof count, "%llu", static_cast<unsigned long long>(n));
    fatal(format, count, detail);
}

void nx_fatal_size(const char *format, size_t n, size_t limit)
{
    char text[32];
    snprintf(text, sizeof text, "%llu", static_cast<unsigned long long>(limit));
    nx_fatal_size(format, n, text);
}
