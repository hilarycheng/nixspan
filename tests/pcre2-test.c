#define PCRE2_CODE_UNIT_WIDTH 32
#define PCRE2_STATIC
#include <pcre2.h>
#include <ctype.h>
#include <unistd.h>

#define CHECK(x) do { if(!(x)) return __LINE__; } while(0)

int main(void)
{
    CHECK(isalnum('9') && isalnum('a') && !isalnum('_'));
    CHECK(isgraph('!') && !isgraph(' ') && isprint(' ') && !isprint(127));
    CHECK(ispunct('_') && !ispunct('0') && !ispunct(-1) && !isprint(255));
    const uint32_t pattern[]={'^','\\','p','{','H','a','n','}','+','$',0};
    const uint32_t text[]={0x9999,0x6e2f,'A'};
    const uint32_t bad[]={'[',0};
    int error;
    PCRE2_SIZE at;
    CHECK(!pcre2_compile(bad,PCRE2_ZERO_TERMINATED,PCRE2_UTF,&error,&at,NULL));
    pcre2_code *code=pcre2_compile(pattern,PCRE2_ZERO_TERMINATED,PCRE2_UTF|PCRE2_UCP,&error,&at,NULL);
    CHECK(code);
    pcre2_match_data *data=pcre2_match_data_create_from_pattern(code,NULL);
    CHECK(data);
    CHECK(pcre2_match(code,text,2,0,0,data,NULL)==1);
    CHECK(pcre2_match(code,text,3,0,0,data,NULL)==PCRE2_ERROR_NOMATCH);
    const uint32_t invalid[]={0x110000};
    CHECK(pcre2_match(code,invalid,1,0,0,data,NULL)==PCRE2_ERROR_UTF32_ERR2);
    pcre2_match_data_free(data);
    pcre2_code_free(code);
    const char ok[]="Native PCRE2 UTF-32 OK\n";
    CHECK(write(1,ok,sizeof ok-1)==sizeof ok-1);
    return 0;
}
