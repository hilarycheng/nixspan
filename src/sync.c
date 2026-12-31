/* Native synchronization for libraries using the opt-in pthread header.
   SRW locks and condition variables do not own kernel handles. */
#include "internal.h"
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <sync/pthread.h>

NTSYSAPI VOID NTAPI RtlAcquireSRWLockExclusive(PSRWLOCK);
NTSYSAPI VOID NTAPI RtlReleaseSRWLockExclusive(PSRWLOCK);
NTSYSAPI BOOLEAN NTAPI RtlTryAcquireSRWLockExclusive(PSRWLOCK);
NTSYSAPI VOID NTAPI RtlWakeConditionVariable(PCONDITION_VARIABLE);
NTSYSAPI VOID NTAPI RtlWakeAllConditionVariable(PCONDITION_VARIABLE);
API RtlSleepConditionVariableSRW(PCONDITION_VARIABLE,PSRWLOCK,PLARGE_INTEGER,ULONG);
API RtlRunOnceExecuteOnce(PRTL_RUN_ONCE,ULONG (NTAPI *)(PRTL_RUN_ONCE,PVOID,PVOID *),PVOID,PVOID *);
API RtlFlsAlloc(PFLS_CALLBACK_FUNCTION,PULONG);
API RtlFlsGetValue(ULONG,PVOID *);
API RtlFlsSetValue(ULONG,PVOID);
API RtlFlsFree(ULONG);

_Static_assert(sizeof(SRWLOCK)==sizeof(void *),"SRW lock size");
_Static_assert(sizeof(CONDITION_VARIABLE)==sizeof(((pthread_cond_t *)0)->state),"condition size");
_Static_assert(sizeof(RTL_RUN_ONCE)==sizeof(pthread_once_t),"initialization state size");

API RtlCreateUserThread(HANDLE,PSECURITY_DESCRIPTOR,BOOLEAN,ULONG,SIZE_T,SIZE_T,
                        NTSTATUS (NTAPI *)(void *),PVOID,PHANDLE,PVOID);
NTSYSAPI __declspec(noreturn) VOID NTAPI RtlExitUserThread(NTSTATUS);
API NtYieldExecution(void);
API NtQueryPerformanceCounter(PLARGE_INTEGER,PLARGE_INTEGER);

/* The creator, join handle and thread each own a reference. The creator
   may still be waiting when a child detaches itself and exits. */
typedef struct {
    HANDLE handle;
    void *(*start)(void *);
    void *arg,*result;
    LONG refs;
    int error,ready;
} Thread;
static LONG threads;
static LONG thread_slot=-1;
static SRWLOCK start_lock;
static CONDITION_VARIABLE started;

static Thread *current_thread(void)
{
    PVOID p=NULL;
    LONG index=InterlockedCompareExchange(&thread_slot,0,0);
    return index>=0 && RtlFlsGetValue((ULONG)index,&p)>=0?p:NULL;
}
int *rt_thread_errno(void)
{
    Thread *t=current_thread();
    return t?&t->error:NULL;
}
int rt_has_threads(void){return InterlockedCompareExchange(&threads,0,0)!=0;}
pthread_t pthread_self(void)
{
    Thread *t=current_thread();
    return t?(void *)t:NtCurrentTeb();
}
static void release_thread(Thread *t)
{
    if(!InterlockedDecrement(&t->refs)){
        free(t);
        InterlockedDecrement(&threads);
    }
}
static void NTAPI finish_thread(void *p){if(p) release_thread(p);}
static NTSTATUS NTAPI run_thread(void *p)
{
    Thread *t=p;
    int ok=RtlFlsSetValue((ULONG)thread_slot,t)>=0;
    RtlAcquireSRWLockExclusive(&start_lock);
    t->ready=ok?1:-1;
    RtlWakeAllConditionVariable(&started);
    RtlReleaseSRWLockExclusive(&start_lock);
    if(ok) t->result=t->start(t->arg);
    else release_thread(t);
    RtlExitUserThread(0);
}
int pthread_attr_init(pthread_attr_t *a){a->stack=0;return 0;}
int pthread_attr_destroy(pthread_attr_t *a){a->stack=0;return 0;}
int pthread_attr_setstacksize(pthread_attr_t *a,size_t bytes)
{
    if(bytes<PTHREAD_STACK_MIN || bytes>PTRDIFF_MAX) return EINVAL;
    a->stack=bytes;
    return 0;
}
int pthread_create(pthread_t *out,const pthread_attr_t *a,void *(*start)(void *),void *arg)
{
    if(!out || !start) return EINVAL;
    RtlAcquireSRWLockExclusive(&start_lock);
    if(thread_slot<0){
        ULONG index;
        if(RtlFlsAlloc(finish_thread,&index)<0) goto failed;
        InterlockedExchange(&thread_slot,(LONG)index);
    }
    Thread *t=calloc(1,sizeof *t);
    if(!t) goto failed;
    t->start=start;
    t->arg=arg;
    t->refs=3;
    InterlockedIncrement(&threads);
    if(RtlCreateUserThread((HANDLE)(LONG_PTR)-1,NULL,FALSE,0,a?a->stack:0,0,
                           run_thread,t,&t->handle,NULL)<0){
        InterlockedDecrement(&threads);
        free(t);
        goto failed;
    }
    *out=t;
    while(!t->ready) RtlSleepConditionVariableSRW(&started,&start_lock,NULL,0);
    if(t->ready<0){
        NtClose(t->handle);
        release_thread(t);
        release_thread(t);
        *out=NULL;
        goto failed;
    }
    release_thread(t);
    RtlReleaseSRWLockExclusive(&start_lock);
    return 0;
failed:
    RtlReleaseSRWLockExclusive(&start_lock);
    return EAGAIN;
}
int pthread_join(pthread_t id,void **result)
{
    Thread *t=id;
    if(!t) return EINVAL;
    if(id==pthread_self()) return EDEADLK;
    if(NtWaitForSingleObject(t->handle,FALSE,NULL)) return EINVAL;
    if(result) *result=t->result;
    return pthread_detach(id);
}
int pthread_detach(pthread_t id)
{
    Thread *t=id;
    if(!t || NtClose(t->handle)<0) return EINVAL;
    release_thread(t);
    return 0;
}
int sched_yield(void){NtYieldExecution();return 0;}

int pthread_equal(pthread_t a,pthread_t b){return a==b;}

int pthread_mutexattr_init(pthread_mutexattr_t *attr)
{
    *attr=PTHREAD_MUTEX_ERRORCHECK;
    return 0;
}
int pthread_mutexattr_settype(pthread_mutexattr_t *attr,int type)
{
    if(type!=PTHREAD_MUTEX_ERRORCHECK && type!=PTHREAD_MUTEX_NORMAL) return EINVAL;
    *attr=type;
    return 0;
}
int pthread_mutexattr_destroy(pthread_mutexattr_t *attr){*attr=0;return 0;}

int pthread_mutex_init(pthread_mutex_t *m,const pthread_mutexattr_t *attr)
{
    if(attr && *attr!=PTHREAD_MUTEX_ERRORCHECK && *attr!=PTHREAD_MUTEX_NORMAL) return EINVAL;
    *m=(pthread_mutex_t)PTHREAD_MUTEX_INITIALIZER;
    return 0;
}

static PSRWLOCK lock_of(pthread_mutex_t *m){return (PSRWLOCK)&m->state;}
static int owns(pthread_mutex_t *m)
{
    return InterlockedCompareExchangePointer(&m->owner,NULL,NULL)==pthread_self();
}

int pthread_mutex_destroy(pthread_mutex_t *m)
{
    if(!RtlTryAcquireSRWLockExclusive(lock_of(m))) return EBUSY;
    RtlReleaseSRWLockExclusive(lock_of(m));
    return 0;
}

int pthread_mutex_lock(pthread_mutex_t *m)
{
    if(owns(m)) return EDEADLK;
    RtlAcquireSRWLockExclusive(lock_of(m));
    InterlockedExchangePointer(&m->owner,pthread_self());
    return 0;
}

int pthread_mutex_trylock(pthread_mutex_t *m)
{
    if(!RtlTryAcquireSRWLockExclusive(lock_of(m))) return EBUSY;
    InterlockedExchangePointer(&m->owner,pthread_self());
    return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *m)
{
    if(!owns(m)) return EPERM;
    InterlockedExchangePointer(&m->owner,NULL);
    RtlReleaseSRWLockExclusive(lock_of(m));
    return 0;
}

int pthread_cond_init(pthread_cond_t *c,const pthread_condattr_t *attr)
{
    if(attr && *attr!=0 && *attr!=1) return EINVAL;
    *c=(pthread_cond_t)PTHREAD_COND_INITIALIZER;
    if(attr) c->clock=*attr;
    return 0;
}
int pthread_cond_destroy(pthread_cond_t *c){(void)c;return 0;}
int pthread_cond_signal(pthread_cond_t *c)
{
    RtlWakeConditionVariable((PCONDITION_VARIABLE)c);
    return 0;
}
int pthread_cond_broadcast(pthread_cond_t *c)
{
    RtlWakeAllConditionVariable((PCONDITION_VARIABLE)c);
    return 0;
}
static int wait_cond(pthread_cond_t *c,pthread_mutex_t *m,PLARGE_INTEGER timeout)
{
    if(!owns(m)) return EPERM;
    InterlockedExchangePointer(&m->owner,NULL);
    NTSTATUS status=RtlSleepConditionVariableSRW((PCONDITION_VARIABLE)c,lock_of(m),timeout,0);
    InterlockedExchangePointer(&m->owner,pthread_self());
    return status==0x102?ETIMEDOUT:status<0?EINVAL:0;
}
int pthread_condattr_init(pthread_condattr_t *a){*a=0;return 0;}
int pthread_condattr_destroy(pthread_condattr_t *a){*a=0;return 0;}
int pthread_condattr_setclock(pthread_condattr_t *a,int clock)
{
    if(clock!=0 && clock!=1) return EINVAL;
    *a=clock;
    return 0;
}
int pthread_cond_wait(pthread_cond_t *c,pthread_mutex_t *m){return wait_cond(c,m,NULL);}
int pthread_cond_timedwait(pthread_cond_t *c,pthread_mutex_t *m,const struct timespec *end)
{
    if(!end || end->tv_nsec<0 || end->tv_nsec>=1000000000) return EINVAL;
    LARGE_INTEGER timeout={0};
    if(end->tv_sec>=0){
        LONGLONG epoch=c->clock?0:11644473600LL;
        LONGLONG ticks=end->tv_sec>MAXLONGLONG/10000000-epoch-1?MAXLONGLONG:
            (end->tv_sec+epoch)*10000000+(end->tv_nsec+99)/100;
        if(c->clock){
            LARGE_INTEGER now,hz;
            if(NtQueryPerformanceCounter(&now,&hz)<0 || hz.QuadPart<=0) return EIO;
            LONGLONG elapsed=now.QuadPart/hz.QuadPart*10000000+
                now.QuadPart%hz.QuadPart*10000000/hz.QuadPart;
            timeout.QuadPart=ticks>elapsed?elapsed-ticks:0;
        }else timeout.QuadPart=ticks;
    }
    return wait_cond(c,m,&timeout);
}


static ULONG NTAPI init_once(PRTL_RUN_ONCE state,PVOID context,PVOID *result)
{
    (void)state;
    (void)result;
    void (**init)(void)=context;
    (*init)();
    return 1;
}
int pthread_once(pthread_once_t *state,void (*init)(void))
{
    if(!state || !init) return EINVAL;
    return RtlRunOnceExecuteOnce((PRTL_RUN_ONCE)state,init_once,&init,NULL)<0?EIO:0;
}

/* RtlFlsFree invokes the slot callback. POSIX key deletion must free
   the wrapper without calling the destructor on a caller-owned value. */
enum { MAX_KEYS=128 };
typedef struct { ULONG index; LONG active; void (*destroy)(void *); } LocalKey;
typedef struct { LocalKey *key; void *value; } LocalValue;
static LocalKey keys[MAX_KEYS];
static SRWLOCK key_lock;

static void NTAPI release_local(void *data)
{
    LocalValue *item=data;
    if(!item) return;
    void (*destroy)(void *)=item->key->destroy;
    void *value=item->value;
    int active=InterlockedCompareExchange(&item->key->active,0,0);
    free(item);
    if(active && destroy && value) destroy(value);
}

int pthread_key_create(pthread_key_t *out,void (*destroy)(void *))
{
    if(!out) return EINVAL;
    int rc=EAGAIN;
    RtlAcquireSRWLockExclusive(&key_lock);
    for(unsigned i=0;i<MAX_KEYS;i++){
        if(keys[i].active) continue;
        if(RtlFlsAlloc(release_local,&keys[i].index)<0) break;
        keys[i].destroy=destroy;
        InterlockedExchange(&keys[i].active,1);
        *out=i;
        rc=0;
        break;
    }
    RtlReleaseSRWLockExclusive(&key_lock);
    return rc;
}

int pthread_key_delete(pthread_key_t key)
{
    if(key>=MAX_KEYS) return EINVAL;
    RtlAcquireSRWLockExclusive(&key_lock);
    int rc=EINVAL;
    if(InterlockedExchange(&keys[key].active,0)){
        if(RtlFlsFree(keys[key].index)<0) InterlockedExchange(&keys[key].active,1);
        else {keys[key].destroy=NULL;rc=0;}
    }
    RtlReleaseSRWLockExclusive(&key_lock);
    return rc;
}

void *pthread_getspecific(pthread_key_t key)
{
    if(key>=MAX_KEYS || !keys[key].active) return NULL;
    PVOID data=NULL;
    if(RtlFlsGetValue(keys[key].index,&data)<0 || !data) return NULL;
    return ((LocalValue *)data)->value;
}

int pthread_setspecific(pthread_key_t key,const void *value)
{
    if(key>=MAX_KEYS || !keys[key].active) return EINVAL;
    PVOID data=NULL;
    ULONG index=keys[key].index;
    /* A new Native thread has no FLS block until its first assignment. */
    if(RtlFlsGetValue(index,&data)<0) data=NULL;
    LocalValue *current=data;
    if(!value){
        if(current && RtlFlsSetValue(index,NULL)<0) return EINVAL;
        free(current);
    }else if(current) current->value=(void *)value;
    else{
        LocalValue *item=malloc(sizeof *item);
        if(!item) return ENOMEM;
        *item=(LocalValue){keys+key,(void *)value};
        if(RtlFlsSetValue(index,item)<0){free(item);return EAGAIN;}
    }
    return 0;
}
