#pragma once
/* C ports compiled for the console subsystem with the Microsoft CRT.
   Force-include only in the single-threaded upstream translation units. */
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern char **nx_port_environ;
FILE *nx_port_fopen(const char *,const char *);
FILE *nx_port_freopen(const char *,const char *,FILE *);
char *nx_port_setlocale(int,const char *);
long nx_port_random(void);
void nx_port_srandom(unsigned long);
int nx_port_system(const char *);
FILE *nx_port_popen(const char *,const char *);
int nx_port_pclose(FILE *);

#undef environ
#undef popen
#undef pclose
#define environ nx_port_environ
#define main nx_port_main
#define fopen nx_port_fopen
#define freopen nx_port_freopen
#define setlocale nx_port_setlocale
#define random nx_port_random
#define srandom nx_port_srandom
#define system nx_port_system
#define popen nx_port_popen
#define pclose nx_port_pclose
