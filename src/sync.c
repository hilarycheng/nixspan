/* Native synchronization for libraries using the opt-in pthread header.
   SRW locks and condition variables do not own kernel handles. */
#include "internal.h"
#include <stdlib.h>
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
_Static_assert(sizeof(CONDITION_VARIABLE)==sizeof(pthread_cond_t),"condition size");
_Static_assert(sizeof(RTL_RUN_ONCE)==sizeof(pthread_once_t),"initialization state size");

pthread_t pthread_self(void){return NtCurrentTeb();}
int pthread_equal(pthread_t a,pthread_t b){return a==b;}

int pthread_mutexattr_init(pthread_mutexattr_t *attr)
{
    *attr=PTHREAD_MUTEX_ERRORCHECK;
    return 0;
}
int pthread_mutexattr_settype(pthread_mutexattr_t *attr,int type)
{
    if(type!=PTHREAD_MUTEX_ERRORCHECK) return EINVAL;
    *attr=type;
    return 0;
}
int pthread_mutexattr_destroy(pthread_mutexattr_t *attr){*attr=0;return 0;}

int pthread_mutex_init(pthread_mutex_t *m,const pthread_mutexattr_t *attr)
{
    if(attr && *attr!=PTHREAD_MUTEX_ERRORCHECK) return EINVAL;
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
    if(attr) return EINVAL;
    *c=(pthread_cond_t)PTHREAD_COND_INITIALIZER;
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
int pthread_cond_wait(pthread_cond_t *c,pthread_mutex_t *m)
{
    if(!owns(m)) return EPERM;
    InterlockedExchangePointer(&m->owner,NULL);
    NTSTATUS status=RtlSleepConditionVariableSRW((PCONDITION_VARIABLE)c,lock_of(m),NULL,0);
    InterlockedExchangePointer(&m->owner,pthread_self());
    return status<0?EINVAL:0;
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
