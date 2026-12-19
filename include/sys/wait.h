#pragma once
#include <sys/types.h>
#define WNOHANG 1
#define WUNTRACED 2
#define WIFSTOPPED(s) (((s)&255)==127)
#define WSTOPSIG(s) (((s)>>8)&255)
#define WIFEXITED(s) (((s)&127)==0)
#define WEXITSTATUS(s) (((s)>>8)&255)
#define WTERMSIG(s) ((s)&127)
#define WIFSIGNALED(s) ((unsigned)(WTERMSIG(s)-1)<126u)
pid_t waitpid(pid_t pid,int *status,int options);
