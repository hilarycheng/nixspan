#define stdc_leading_zeros_ull(x) __builtin_clzg((unsigned long long)(x),64)
#define stdc_bit_width(x) (sizeof(x)*8-__builtin_clzg((x),(int)sizeof(x)*8))
#define stdc_bit_ceil(x) __builtin_stdc_bit_ceil(x)
