#pragma once
enum { NSH_SYNTAX=-2, JOB_LIMIT=3, ARG_LIMIT=32, REDIRECT_LIMIT=8 };
typedef struct { int dest,source,append; const char *path; } Redirect;
typedef struct { char *args[ARG_LIMIT+1]; Redirect redirs[REDIRECT_LIMIT]; int count; } Job;
int nsh_line(const char *,int);
int nsh_arguments(const char *,char **);
int run_jobs(Job *,int);
