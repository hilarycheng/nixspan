#pragma once
#include <signal.h>
#include <sys/types.h>

/* Native spawn supports close and dup2 actions in insertion order. */
#define POSIX_SPAWN_SETPGROUP 2
#define POSIX_SPAWN_SETSIGDEF 4
#define POSIX_SPAWN_SETSIGMASK 8

typedef struct {
    short flags;
    pid_t group;
    sigset_t defaults,mask;
} posix_spawnattr_t;
typedef struct {
    unsigned count;
    struct { int source,target; } actions[64];
} posix_spawn_file_actions_t;

int posix_spawnattr_init(posix_spawnattr_t *);
int posix_spawnattr_destroy(posix_spawnattr_t *);
int posix_spawnattr_setflags(posix_spawnattr_t *,short);
int posix_spawnattr_setpgroup(posix_spawnattr_t *,pid_t);
int posix_spawnattr_setsigdefault(posix_spawnattr_t *,const sigset_t *);
int posix_spawnattr_setsigmask(posix_spawnattr_t *,const sigset_t *);
int posix_spawn_file_actions_init(posix_spawn_file_actions_t *);
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *);
int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *,int);
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *,int,int);
int posix_spawn(pid_t *,const char *,const posix_spawn_file_actions_t *,const posix_spawnattr_t *,
                char *const [],char *const []);
