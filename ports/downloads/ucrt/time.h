#pragma once
/* UCRT declares __daylight() before exposing the daylight variable.
   Let gnulib's daylight alias apply only after the UCRT declarations. */
#pragma push_macro("__daylight")
#undef __daylight
#include_next <time.h>
#pragma pop_macro("__daylight")
