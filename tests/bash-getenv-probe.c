#include <stdlib.h>
char *getenv(const char *name){return "42";}
int main(void){exit(!getenv("ABCDE"));}
