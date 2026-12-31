#pragma once
/* zip.h defines CR as a byte value. Windows SDK 26100 uses CR as a field. */
#pragma push_macro("CR")
#undef CR
#include_next <windows.h>
#pragma pop_macro("CR")
