#include <stdint.h>

#if defined(_WIN32)
#include <windows.h>

int32_t foundation_build_linked_value(void) {
    return GetCurrentProcessId() != 0 ? 1 : 0;
}
#else
#include <math.h>

int32_t foundation_build_linked_value(void) {
    volatile double input = 0.0;
    return cos(input) == 1.0 ? 1 : 0;
}
#endif
