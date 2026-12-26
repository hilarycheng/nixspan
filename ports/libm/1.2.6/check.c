#include <math.h>
#include <stdio.h>
#define CHECK(x) do { if(!(x)) {fprintf(stderr,"math failure on line %d\n",__LINE__); return 1;} } while(0)

int main(void)
{
    volatile double x=2;
    CHECK(sqrt(x*x)==x && pow(x,10)==1024 && log2(1024)==10);
    CHECK(fabs(log(exp(x))-x)<1e-14 && fabs(sin(x)*sin(x)+cos(x)*cos(x)-1)<1e-14);
    CHECK(floor(-2.5)==-3 && ceil(2.5)==3 && round(-2.5)==-3);
    CHECK(fmod(-7,4)==-3 && fma(x,3,-1)==5 && hypot(3,4)==5);
    CHECK(isnan(sqrt(-x)) && isinf(log(0)) && signbit(copysign(0,-x)));
    CHECK(nearbyint(2.5)==2 && nearbyint(3.5)==4 && tgamma(5)==24);
    CHECK(fabsf(sqrtf(9)-3)<1e-5f && powl(2,3)==8);
    puts("PASS Native libm");
    return 0;
}
