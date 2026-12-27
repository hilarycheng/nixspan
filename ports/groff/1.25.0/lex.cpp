#include <config.h>
#include <stdio.h>
#include "errarg.h"
#include "compat.h"

void lex_warning(const char *, const errarg &, const errarg &, const errarg &);

void nx_lex_size(const char *format, size_t n)
{
    char count[32];
    snprintf(count, sizeof count, "%llu", static_cast<unsigned long long>(n));
    lex_warning(format, count, empty_errarg, empty_errarg);
}
