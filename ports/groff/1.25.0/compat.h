#pragma once
#ifdef __cplusplus
extern "C" int setenv(const char *, const char *, int);

/* groff error formatting lacks a 64-bit size_t overload on LLP64.
   Constrain the overload to that exact type to preserve signed arguments. */
template<class T> struct nx_byte_count {};
template<> struct nx_byte_count<__SIZE_TYPE__> { using result = void; };
[[noreturn]] void nx_fatal_size(const char *, __SIZE_TYPE__);
template<class T> [[noreturn]] inline typename nx_byte_count<T>::result fatal(const char *format, T n)
{
    nx_fatal_size(format, n);
}
#else
int setenv(const char *, const char *, int);
#endif

#ifdef __cplusplus
[[noreturn]] void nx_fatal_size(const char *, __SIZE_TYPE__, const char *);
[[noreturn]] void nx_fatal_size(const char *, __SIZE_TYPE__, __SIZE_TYPE__);
template<class T, class U> [[noreturn]] inline typename nx_byte_count<T>::result fatal(const char *format, T n, U detail)
{
    nx_fatal_size(format, n, detail);
}
void nx_lex_size(const char *, __SIZE_TYPE__);
template<class T> inline typename nx_byte_count<T>::result lex_warning(const char *format, T n)
{
    nx_lex_size(format, n);
}
#endif
