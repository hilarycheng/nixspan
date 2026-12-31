#pragma once
/* Opt-in Native threads. Process state and descriptor table changes still
   require external serialization. Join workers before fork. */
#include <stddef.h>
struct timespec;
#define pthread_attr_t nx_pthread_attr_t
typedef struct { size_t stack; } pthread_attr_t;
#define PTHREAD_STACK_MIN 65536
int pthread_atfork(void (*)(void),void (*)(void),void (*)(void));
#define PTHREAD_MUTEX_NORMAL 0
#define pthread_attr_init nx_pthread_attr_init
#define pthread_attr_destroy nx_pthread_attr_destroy
#define pthread_attr_setstacksize nx_pthread_attr_setstacksize
#define pthread_create nx_pthread_create
#define pthread_join nx_pthread_join
#define pthread_detach nx_pthread_detach
#define pthread_condattr_init nx_pthread_condattr_init
#define pthread_condattr_destroy nx_pthread_condattr_destroy
#define pthread_condattr_setclock nx_pthread_condattr_setclock
#define pthread_cond_timedwait nx_pthread_cond_timedwait
#define pthread_t nx_pthread_t
#define pthread_mutex_t nx_pthread_mutex_t
#define pthread_cond_t nx_pthread_cond_t
#define pthread_once_t nx_pthread_once_t
#define pthread_key_t nx_pthread_key_t
#define pthread_mutexattr_t nx_pthread_mutexattr_t
#define pthread_condattr_t nx_pthread_condattr_t
typedef void *pthread_t;
typedef struct { void *state; void *owner; } pthread_mutex_t;
typedef struct { void *state; int clock; } pthread_cond_t;
typedef struct { void *state; } pthread_once_t;
typedef unsigned int pthread_key_t;
typedef int pthread_mutexattr_t;
typedef int pthread_condattr_t;
#define PTHREAD_MUTEX_INITIALIZER {0,0}
#define PTHREAD_COND_INITIALIZER {0,0}
#define PTHREAD_ONCE_INIT {0}
#define PTHREAD_MUTEX_ERRORCHECK 1

#define pthread_self nx_pthread_self
#define pthread_setname_np nx_pthread_setname_np
#define pthread_equal nx_pthread_equal
#define pthread_mutexattr_init nx_pthread_mutexattr_init
#define pthread_mutexattr_destroy nx_pthread_mutexattr_destroy
#define pthread_mutexattr_settype nx_pthread_mutexattr_settype
#define pthread_mutex_init nx_pthread_mutex_init
#define pthread_mutex_destroy nx_pthread_mutex_destroy
#define pthread_mutex_lock nx_pthread_mutex_lock
#define pthread_mutex_trylock nx_pthread_mutex_trylock
#define pthread_mutex_unlock nx_pthread_mutex_unlock
#define pthread_cond_init nx_pthread_cond_init
#define pthread_cond_destroy nx_pthread_cond_destroy
#define pthread_cond_wait nx_pthread_cond_wait
#define pthread_cond_signal nx_pthread_cond_signal
#define pthread_cond_broadcast nx_pthread_cond_broadcast
#define pthread_once nx_pthread_once
#define pthread_key_create nx_pthread_key_create
#define pthread_key_delete nx_pthread_key_delete
#define pthread_getspecific nx_pthread_getspecific
#define pthread_setspecific nx_pthread_setspecific

int pthread_attr_init(pthread_attr_t *);
int pthread_attr_destroy(pthread_attr_t *);
int pthread_attr_setstacksize(pthread_attr_t *,size_t);
int pthread_create(pthread_t *,const pthread_attr_t *,void *(*)(void *),void *);
int pthread_join(pthread_t,void **);
int pthread_detach(pthread_t);
int pthread_condattr_init(pthread_condattr_t *);
int pthread_condattr_destroy(pthread_condattr_t *);
int pthread_condattr_setclock(pthread_condattr_t *,int);
int pthread_cond_timedwait(pthread_cond_t *,pthread_mutex_t *,const struct timespec *);
int sched_yield(void);
pthread_t pthread_self(void);
int pthread_setname_np(pthread_t,const char *);
int pthread_equal(pthread_t,pthread_t);
int pthread_mutexattr_init(pthread_mutexattr_t *);
int pthread_mutexattr_destroy(pthread_mutexattr_t *);
int pthread_mutexattr_settype(pthread_mutexattr_t *,int);
int pthread_mutex_init(pthread_mutex_t *,const pthread_mutexattr_t *);
int pthread_mutex_destroy(pthread_mutex_t *);
int pthread_mutex_lock(pthread_mutex_t *);
int pthread_mutex_trylock(pthread_mutex_t *);
int pthread_mutex_unlock(pthread_mutex_t *);
int pthread_cond_init(pthread_cond_t *,const pthread_condattr_t *);
int pthread_cond_destroy(pthread_cond_t *);
int pthread_cond_wait(pthread_cond_t *,pthread_mutex_t *);
int pthread_cond_signal(pthread_cond_t *);
int pthread_cond_broadcast(pthread_cond_t *);
int pthread_once(pthread_once_t *,void (*)(void));
int pthread_key_create(pthread_key_t *,void (*)(void *));
int pthread_key_delete(pthread_key_t);
void *pthread_getspecific(pthread_key_t);
int pthread_setspecific(pthread_key_t,const void *);
