#pragma once

/* These are internal wait sources, independent of the signal number ABI. */
enum {
    RT_USER1=1, RT_USER2=2, RT_CHILD=4, RT_CHILD_STOP=8
};
void rt_watch_signals(unsigned,int (*)(unsigned));
int rt_wait_signal(unsigned,int);
extern unsigned rt_pending_signals;
_Noreturn void rt_exit_signal(int);
