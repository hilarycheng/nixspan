/* One-shot SIGEV_THREAD notifications for the terminal editor. Keep callbacks
   out of signal handlers and join the worker before releasing the timer. */
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <sync/pthread.h>
#include <time.h>

struct nx_timer {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    pthread_t worker;
    clockid_t clock;
    struct sigevent event;
    int stop;
    int64_t deadline;
};

static int fail(int code){errno=code;return -1;}
static const int64_t second=1000000000;

static int64_t nanoseconds(struct timespec ts)
{
    if(ts.tv_sec<0 || ts.tv_nsec<0 || ts.tv_nsec>=second) return fail(EINVAL);
    if(ts.tv_sec>(INT64_MAX-ts.tv_nsec)/second) return fail(EOVERFLOW);
    return ts.tv_sec*second+ts.tv_nsec;
}

static struct timespec stamp(int64_t ns)
{
    return (struct timespec){ns/second,(long)(ns%second)};
}

static void *notify(void *arg)
{
    timer_t t=arg;
    pthread_mutex_lock(&t->lock);
    while(!t->stop){
        int64_t deadline=t->deadline;
        if(!deadline){
            pthread_cond_wait(&t->changed,&t->lock);
            continue;
        }
        struct timespec end=stamp(deadline);
        int rc=pthread_cond_timedwait(&t->changed,&t->lock,&end);
        if(t->stop || deadline!=t->deadline || !rc) continue;
        t->deadline=0;
        if(rc!=ETIMEDOUT) continue;
        pthread_mutex_unlock(&t->lock);
        t->event.sigev_notify_function(t->event.sigev_value);
        pthread_mutex_lock(&t->lock);
    }
    pthread_mutex_unlock(&t->lock);
    return NULL;
}

int timer_create(clockid_t clock,const struct sigevent *event,timer_t *id)
{
    if(!id || (clock!=CLOCK_MONOTONIC && clock!=CLOCK_REALTIME)) return fail(EINVAL);
    if(!event || event->sigev_notify!=SIGEV_THREAD || event->sigev_notify_attributes)
        return fail(ENOTSUP);
    if(!event->sigev_notify_function) return fail(EINVAL);
    timer_t t=calloc(1,sizeof *t);
    if(!t) return -1;
    t->clock=clock;
    t->event=*event;
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr,clock);
    pthread_cond_init(&t->changed,&attr);
    pthread_condattr_destroy(&attr);
    pthread_mutex_init(&t->lock,NULL);
    int rc=pthread_create(&t->worker,NULL,notify,t);
    if(rc){
        pthread_cond_destroy(&t->changed);
        pthread_mutex_destroy(&t->lock);
        free(t);
        return fail(rc);
    }
    *id=t;
    return 0;
}

static int change(timer_t t,int flags,const struct itimerspec *value,struct itimerspec *old)
{
    if(!t || (flags & ~TIMER_ABSTIME)) return fail(EINVAL);
    int64_t next=0;
    if(value){
        next=nanoseconds(value->it_value);
        if(next<0 || nanoseconds(value->it_interval)<0) return -1;
        if(value->it_interval.tv_sec || value->it_interval.tv_nsec) return fail(ENOTSUP);
    }
    pthread_mutex_lock(&t->lock);
    struct timespec ts;
    int64_t now=clock_gettime(t->clock,&ts)?-1:nanoseconds(ts);
    if(now<0 || (!(flags & TIMER_ABSTIME) && next>INT64_MAX-now)){
        int saved=now<0?errno:EOVERFLOW;
        pthread_mutex_unlock(&t->lock);
        return fail(saved);
    }
    if(old) *old=(struct itimerspec){.it_value=stamp(t->deadline>now?t->deadline-now:0)};
    if(value){
        t->deadline=next && !(flags & TIMER_ABSTIME)?now+next:next;
        pthread_cond_signal(&t->changed);
    }
    pthread_mutex_unlock(&t->lock);
    return 0;
}

int timer_settime(timer_t t,int flags,const struct itimerspec *value,struct itimerspec *old)
{
    return value?change(t,flags,value,old):fail(EINVAL);
}

int timer_gettime(timer_t t,struct itimerspec *value)
{
    return value?change(t,0,NULL,value):fail(EINVAL);
}

int timer_delete(timer_t t)
{
    if(!t) return fail(EINVAL);
    if(pthread_equal(pthread_self(),t->worker)) return fail(ENOTSUP);
    pthread_mutex_lock(&t->lock);
    t->stop=1;
    pthread_cond_signal(&t->changed);
    pthread_mutex_unlock(&t->lock);
    int rc=pthread_join(t->worker,NULL);
    if(rc) return fail(rc);
    pthread_mutex_destroy(&t->lock);
    pthread_cond_destroy(&t->changed);
    free(t);
    return 0;
}
