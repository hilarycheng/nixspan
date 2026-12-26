/* POSIX random() uses 31 words of additive feedback. Keep it independent
   of rand() and of the system random source used for security decisions. */
#include <stdlib.h>
#include <stdint.h>

static uint32_t words[31];
static unsigned next=31;

static long step(void)
{
    unsigned back=next>=3?next-3:next+28;
    uint32_t sum=words[next]+words[back];
    words[next]=sum;
    if(++next==31) next=0;
    return (long)(sum>>1);
}

void srandom(unsigned seed)
{
    words[0]=seed?seed:1;
    int64_t value=(int32_t)words[0];
    for(unsigned i=1;i<31;i++){
        value=value*16807%2147483647;
        if(value<0) value+=2147483647;
        words[i]=(uint32_t)value;
    }
    next=3;
    for(int i=0;i<310;i++) step();
}

long random(void)
{
    if(next==31) srandom(1);
    return step();
}
