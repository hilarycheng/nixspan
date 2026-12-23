#pragma once
#include_next <config.h>
#include <locale.h>
#define HAVE_SETLOCALE 1
#undef PACKAGE_NAME
#undef PACKAGE
#undef PACKAGE_BUGREPORT
#undef PACKAGE_URL
#undef VERSION
#define PACKAGE_NAME "GNU grep"
#define PACKAGE "grep"
#define PACKAGE_BUGREPORT "bug-grep@gnu.org"
#define PACKAGE_URL "https://www.gnu.org/software/grep/"
#define VERSION "3.12"
#define PACKAGE_VERSION VERSION
