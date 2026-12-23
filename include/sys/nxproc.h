#pragma once
#include <sys/types.h>

/* Filtered to images in this installation's bin directory. Times use
   100 ns units. created is measured from the Windows epoch. */
struct nx_process {
    pid_t pid,ppid;
    unsigned threads,handles,session;
    int priority;
    unsigned long long resident,virtual_size,created,user,kernel;
    char state,name[65];
};
int nx_processes(struct nx_process **);
int nx_process_name(pid_t,char [65]);
int nx_process_signal(pid_t,const char *,int);
long long nx_process_clock(void);
int nx_system_times(unsigned long long *,unsigned long long *,unsigned long long *);

struct nx_ticks { unsigned long long user,system,idle; };
int nx_cpu_times(struct nx_ticks *,unsigned);
int nx_memory(unsigned long long *,unsigned long long *);
