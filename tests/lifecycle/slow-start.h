/* Only the isolated shell transport test gets this artificial image-load delay. */
#include <windows.h>
#define CreateProcessW(...) (Sleep(5200), CreateProcessW(__VA_ARGS__))
