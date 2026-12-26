#include <pthread.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>

static int inits, passes;
static pthread_key_t key;
static void init(void){ inits++; }

static void destroy(void *address)
{
    if(address!=&inits || pthread_getspecific(key)) abort();
    if(++passes<2 && pthread_setspecific(key,address)) abort();
}

static void done(void)
{
    if(passes!=2 || pthread_getspecific(key)) abort();
    puts("PASS single-thread destructors");
}

int main(void)
{
    pthread_once_t once=PTHREAD_ONCE_INIT;
    if(pthread_once(&once,init) || pthread_once(&once,init) || inits!=1) return 1;
    if(atexit(done) || pthread_key_create(&key,destroy)) return 2;
    if(pthread_setspecific(key,&inits) || pthread_getspecific(key)!=&inits) return 3;
    pthread_key_t spare[127], extra;
    for(unsigned i=0;i<127;i++)
        if(pthread_key_create(&spare[i],destroy)) return 4;
    if(pthread_key_create(&extra,NULL)!=EAGAIN) return 5;
    if(pthread_setspecific(spare[1],&inits)) return 6;
    for(unsigned i=0;i<127;i++)
        if(pthread_key_delete(spare[i])) return 7;
    if(pthread_key_delete(spare[1])!=EINVAL || pthread_setspecific(spare[1],&inits)!=EINVAL) return 8;
    if(pthread_key_create(&extra,NULL) || pthread_getspecific(extra) || passes) return 9;
    return pthread_key_delete(extra);
}
