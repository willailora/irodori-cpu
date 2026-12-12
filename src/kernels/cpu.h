#pragma once

#ifdef _MSC_VER
#include <intrin.h>
#elif defined(__x86_64__)
#include <cpuid.h>
#endif

namespace irodori {

struct Cpu {
    bool avx512 = false, bf16 = false, vnni = false;
    bool avx2 = false, avx_vnni = false;
};

inline Cpu cpu_features() {
    Cpu cpu;
#if defined(_M_X64)
    int r[4];
    __cpuid(r, 0);
    if (r[0] < 7) return cpu;
    __cpuid(r, 1);
    const int ecx = r[2];
    if (!(ecx & (1 << 27)) || !(ecx & (1 << 28))) return cpu;
    const auto state = _xgetbv(0);
    if ((state & 6) != 6) return cpu;
    __cpuidex(r, 7, 0);
    const int zmm = (1 << 16) | (1 << 30);
    cpu.avx512 = (state & 0xe6) == 0xe6 && (r[1] & zmm) == zmm && (r[1] & (1u << 31));
    cpu.vnni = (r[2] & (1 << 11)) != 0;
    cpu.avx2 = (ecx & (1 << 12)) && (ecx & (1 << 29)) && (r[1] & (1 << 5));
    if (r[0] >= 1) {
        __cpuidex(r, 7, 1);
        cpu.avx_vnni = (r[0] & (1 << 4)) != 0;
        cpu.bf16 = (r[0] & (1 << 5)) != 0;
    }
#elif defined(__x86_64__)
    __builtin_cpu_init();
    cpu.avx512 = __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512vl");
    cpu.bf16 = __builtin_cpu_supports("avx512bf16");
    cpu.vnni = __builtin_cpu_supports("avx512vnni");
    unsigned a, b, c, d;
    cpu.avx2 = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && __get_cpuid(1, &a, &b, &c, &d) && (c & (1u << 29));
    cpu.avx_vnni = cpu.avx2 && __get_cpuid_count(7, 1, &a, &b, &c, &d) && (a & (1u << 4));
#endif
    return cpu;
}

}  // namespace irodori
