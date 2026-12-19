#pragma once
#include "nt-process.h"
#include "posix.h"
#include "tty.h"
#define API NTSYSAPI NTSTATUS NTAPI
static inline int fail(int e){errno=e;return -1;}
typedef ssize_t (*rt_input_fn)(void *,size_t);
typedef ssize_t (*rt_output_fn)(int,const void *,size_t);
void rt_set_io(rt_input_fn in,rt_output_fn out);
int rt_receive_pipe(HANDLE h,int flags);
HANDLE rt_pipe_handle(int fd);
int rt_inherit(HANDLE h,BOOLEAN enable);
extern HANDLE rt_root;
int rt_available(void);
int rt_attach(HANDLE h,int flags);
HANDLE rt_file(int fd);
void rt_tty_fork(pid_t,pid_t);
void rt_tty_reap(pid_t);
int rt_tty_readable(void);
int rt_import_tty(const TtyPort *);
void rt_tty_inherit(const TtyPort *,BOOLEAN);
const TtyPort *rt_tty_port(void);
int rt_clean_handles(void);
int rt_begin_transfer(UNICODE_STRING *);
void rt_end_transfer(void);
void rt_drop_fds(void);
int rt_inherit_fds(BOOLEAN enable);
int rt_vacancy(void);
pid_t rt_record(int slot,NativeProcessInfo *v);
pid_t rt_spawnvp(const char *,char *const [],const TtyPort *);
int rt_stop_child(pid_t,int);
