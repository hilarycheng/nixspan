#include <pthread.h>
#include <errno.h>
#include <stdlib.h>

enum { KEY_COUNT=128, DESTRUCTOR_PASSES=4 };
typedef struct { int used; void *data; void (*destroy)(void *); } Key;
static Key keys[KEY_COUNT];
static int registered;

static void finish(void)
{
    for(int i=0;i<DESTRUCTOR_PASSES;i++){
        int called=0;
        for(unsigned k=0;k<KEY_COUNT;k++){
            Key *entry=keys+k;
            if(!entry->used || !entry->destroy || !entry->data) continue;
            void *value=entry->data;
            entry->data=NULL;
            entry->destroy(value);
            called=1;
        }
        if(!called) break;
    }
}

int pthread_once(pthread_once_t *state,void (*init)(void))
{
    if(!state || !init) return EINVAL;
    if(*state==2) return 0;
    if(*state) return EBUSY;
    *state=1;
    init();
    *state=2;
    return 0;
}

int pthread_key_create(pthread_key_t *out,void (*dtor)(void *))
{
    if(!out) return EINVAL;
    for(unsigned k=0;k<KEY_COUNT;k++){
        if(keys[k].used) continue;
        if(dtor && !registered){
            if(atexit(finish)) return EAGAIN;
            registered=1;
        }
        keys[k]=(Key){1,NULL,dtor};
        *out=k;
        return 0;
    }
    return EAGAIN;
}

int pthread_key_delete(pthread_key_t key)
{
    if(key>=KEY_COUNT || !keys[key].used) return EINVAL;
    keys[key]=(Key){0};
    return 0;
}

void *pthread_getspecific(pthread_key_t key)
{
    return key<KEY_COUNT && keys[key].used?keys[key].data:NULL;
}

int pthread_setspecific(pthread_key_t key,const void *value)
{
    if(key>=KEY_COUNT || !keys[key].used) return EINVAL;
    keys[key].data=(void *)value;
    return 0;
}
