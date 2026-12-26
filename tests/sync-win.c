/* A Win32 host harness can supply threads without exposing thread creation
   to the single-threaded Native SDK. Link the exact SDK synchronization object. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include "../include/sync/pthread.h"

#define CHECK(x) do { if(!(x)){fprintf(stderr,"sync test failed at line %d\n",__LINE__);ExitProcess(1);} } while(0)

enum { THREADS=4 };
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond=PTHREAD_COND_INITIALIZER;
static pthread_once_t once=PTHREAD_ONCE_INIT;
static pthread_key_t key;
static LONG ready,initialized,cleaned;
static HANDLE all_ready;
static int start,total;

static void initialize(void){InterlockedIncrement(&initialized);}
static void cleanup(void *value)
{
    CHECK(value==pthread_self());
    InterlockedIncrement(&cleaned);
}

static DWORD WINAPI thread_main(void *unused)
{
    (void)unused;
    CHECK(!pthread_once(&once,initialize));
    CHECK(!pthread_getspecific(key) && !pthread_setspecific(key,pthread_self()));
    CHECK(!pthread_mutex_lock(&lock));
    if(++ready==THREADS) CHECK(SetEvent(all_ready));
    while(!start) CHECK(!pthread_cond_wait(&cond,&lock));
    CHECK(!pthread_mutex_unlock(&lock));
    for(int i=0;i<2000;i++){
        CHECK(!pthread_mutex_lock(&lock));
        ++total;
        CHECK(!pthread_mutex_unlock(&lock));
        CHECK(pthread_getspecific(key)==pthread_self());
    }
    return 0;
}

int main(void)
{
    CHECK(!pthread_key_create(&key,cleanup));
    all_ready=CreateEventW(NULL,TRUE,FALSE,NULL);
    CHECK(all_ready);
    HANDLE workers[THREADS];
    for(int i=0;i<THREADS;i++){
        workers[i]=CreateThread(NULL,0,thread_main,NULL,0,NULL);
        CHECK(workers[i]);
    }
    CHECK(WaitForSingleObject(all_ready,5000)==WAIT_OBJECT_0);
    CHECK(!pthread_mutex_lock(&lock));
    start=1;
    CHECK(!pthread_cond_broadcast(&cond) && !pthread_mutex_unlock(&lock));
    CHECK(WaitForMultipleObjects(THREADS,workers,TRUE,10000)==WAIT_OBJECT_0);
    for(int i=0;i<THREADS;i++) CHECK(CloseHandle(workers[i]));
    CHECK(CloseHandle(all_ready));
    CHECK(!pthread_getspecific(key) && !pthread_key_delete(key));
    CHECK(initialized==1 && total==2000*THREADS && cleaned==THREADS);
    CHECK(!pthread_cond_destroy(&cond) && !pthread_mutex_destroy(&lock));
    puts("PASS mutex contention, wakeups, once and thread-local destructors");
    return 0;
}
