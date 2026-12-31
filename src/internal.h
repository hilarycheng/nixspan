#pragma once
#include "core/nt-process.h"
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
int rt_available(void);
int rt_open_regular(const char *,int,HANDLE *);
int rt_attach(HANDLE h,int flags);
struct stat;
int rt_attach_fifo(HANDLE,int,const BYTE *,const struct stat *);
int rt_fifo_info(HANDLE,int,BYTE *,struct stat *);
int rt_fifo_stat(int,struct stat *);
int rt_attach_null(int flags);
int rt_open_tty(int flags);
int rt_separate_session(void);
int rt_own_terminal(const char *);
int rt_attach_random(void);
int rt_is_random(int);
int rt_is_null(int fd);
HANDLE rt_file(int fd);
void rt_tty_fork(pid_t,pid_t);
void rt_tty_reap(pid_t);
void rt_tty_detach(void);
void rt_drop_terminal(void);
void rt_drop_control(void);
int rt_use_interrupt(HANDLE);
int rt_use_reader(HANDLE,BOOLEAN);
extern HANDLE rt_read_ready;
extern HANDLE rt_interrupt_event;
extern int rt_nested_controller;
pid_t rt_stage_group(pid_t);
void rt_job_set_group(pid_t,pid_t);
int rt_job_claim(void);
void rt_job_reclaim(void);
int rt_interrupt_jobs(pid_t,int);
int rt_tty_interrupt(void);
int rt_tty_readable(void);
int rt_stream_readable(void);
ssize_t rt_stream_read(void *,size_t);
ssize_t rt_stream_write(int,const void *,size_t);
int rt_import_tty(const TtyPort *);
int rt_receive_tty(const TtyPort *);
void rt_tty_inherit(const TtyPort *,BOOLEAN);
const TtyPort *rt_tty_port(void);
int rt_clean_handles(void);
extern int rt_native_waiter;
int rt_bind_cwd(const WCHAR *);
enum { RT_PATH_UNITS=4096, RT_FDS=32 };
extern const UNICODE_STRING *rt_shell_image;
int rt_script_kind(const char *);
struct stat;
int rt_bin_script(const char *,struct stat *);
int rt_console_image(const char *,WCHAR *,struct stat *);
const WCHAR *rt_shell_command(const char *);
int rt_lock_image(const char *,UNICODE_STRING *,UNICODE_STRING *,UNICODE_STRING *,int *);
void rt_unlock_image(void);
int rt_begin_transfer(UNICODE_STRING *,int,const char *);
void rt_continue_shell(UNICODE_STRING *);
void rt_end_transfer(void);
void rt_drop_fds(void);
int rt_inherit_fds(BOOLEAN enable);
void rt_after_fork_io(void);
void rt_lock_cwd(void);
void rt_unlock_cwd(int);
int rt_vacancy(void);
int rt_fork_child(pid_t);
pid_t rt_record(int slot,NativeProcessInfo *v);
pid_t rt_spawnvp(const char *,char *const [],const TtyPort *);
int rt_stop_child(pid_t,int);
int rt_poll_signals(void);
int rt_child_watch(void);
char *rt_realpath(const char *,char *,size_t);
int rt_mkdtemp(char *);
int rt_tool_lookup(void);
pid_t rt_run_tool(const char *,char *const []);
typedef struct {
    LARGE_INTEGER allocation,EndOfFile;
    ULONG links;
    BOOLEAN deleting,Directory;
} FILE_STANDARD_INFORMATION;
#define FilePositionInformation ((FILE_INFORMATION_CLASS)14)
#define FileStandardInformation ((FILE_INFORMATION_CLASS)5)
