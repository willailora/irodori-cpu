// Added in 2026 by willailora for the Windows (MSVC) build: the GCC builtins the upstream sources use, force-included
// by CMake for MSVC alone so that those sources stay as upstream wrote them.
#pragma once
#if defined(_MSC_VER) && !defined(__clang__) && defined(__cplusplus)
#include <intrin.h>
inline int __builtin_clz(unsigned int x) {
    unsigned long i;
    _BitScanReverse(&i, x);
    return 31 - (int) i;
}
inline int __builtin_ctz(unsigned int x) {
    unsigned long i;
    _BitScanForward(&i, x);
    return (int) i;
}
#endif
